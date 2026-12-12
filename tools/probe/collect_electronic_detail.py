#!/usr/bin/env python3
"""Collect content-private electronic dictionary diagnostics for a manual GUI trial.

This tool never drives the GUI and never reads product data, user dictionaries,
the real home directory, or the raw journal into the repository.  It asks the
operator to perform a fixed sequence in a real desktop session, reads the
matching user journal window with ``journalctl``, and keeps only lines that
match a small allowlist of fixed metadata fields.

Safety properties:

* The raw journal text is never written to disk.  Only rebuilt, allowlisted
  ``key=value`` lines reach ``diagnostics.log`` and ``REPORT.md``.
* Recognised fields are validated as bounded integers, booleans, or members of
  explicit categorical allowlists.  An invalid value discards the whole line,
  so an arbitrary string on a known key cannot be smuggled through.
* Report directories are created with ``mkdir`` (unique UTC + random suffix),
  mode 0700, and files with ``O_EXCL`` mode 0600.  Existing reports are never
  overwritten.
* ``--commit`` stages and commits only the two report files created by this
  invocation via ``git commit --only -- <paths>``.  Pre-existing staged work is
  left staged and untouched.  Nothing is pushed.
"""

import argparse
from datetime import datetime, timezone
import os
import math
from pathlib import Path
import re
import secrets
import subprocess
import sys
import time

# ---------------------------------------------------------------------------
# Field policy: every emitted value comes from one of these tables.
# ---------------------------------------------------------------------------

ENGINE_EVENTS = frozenset({
    "detail_reply",
    "dictionary_query",
    "dictionary_availability",
    "display",
    "ensure",
    "fail_closed",
    "fetch_invalidated",
    "helper",
    "hide",
    "query",
    "retain",
    "stale_discard",
})
CURSOR_FRONTENDS = frozenset({"wayland", "wayland_v2", "dbus", "xim", "ibus", "other", "unknown"})
CURSOR_REASONS = frozenset({"end", "cursor_changed", "activate", "display"})
PLACEMENT_STATUSES = frozenset({"adjacent", "fixed"})
PLACEMENT_REASONS = frozenset({"lease", "no-lease", "no-fit", "multiple-screens"})
PLACEMENT_BACKENDS = frozenset({"offscreen", "xcb", "layer", "qt-toplevel", "layer-unavailable"})
VIEWER_EVENTS = frozenset({"startup", "show", "hidden", "display", "hide", "WindowActivate", "WindowDeactivate", "FocusIn", "FocusOut", "activeChanged"})
PLACEMENT_STEPS = """\
対象: Kate／Konsoleのnative Waylandのみ。XWaylandの横配置は範囲外です。
同じ版を導入し、遅延なし設定で「つ」→Spaceを1回（津、候補窓なし）→End。
位置を記録し5秒以上静止、Endでタブ移動、Enter／Escape／focus終了を確認。
別ケースとして候補窓を一度表示してから同じ操作を行い、入力位置と窓移動前後を比較。
GUI操作・設定変更は自動化しません。観察は固定選択のみです。
"""

DICTIONARY_QUERY_STATES = frozenset({
    "issued", "fallback", "stale", "reply", "error", "done",
    "reply_missing", "display",
})

ENGINE_REASONS = frozenset({
    "helper_started",
    "helper_unavailable",
    "feature_off",
    "key_press",
    "settings_changed",
    "lookup",
    "snapshot_hidden",
    "snapshot_unfocused",
    "commit",
    "reset",
    "deactivate",
    "destroy",
    "context_change",
    "worker_failure",
    "fetch_invalidated",
    "query_issued",
    "query_queue_failed",
    "reply_received",
    "displayable",
    "kind_empty",
    "invalid_ordinal",
    "snapshot_not_current",
    "no_reply",
    "stale_ticket",
    "stale_epoch",
    "duplicate_reply",
    "reply_session_mismatch",
    "reply_side_effect",
    "worker_error",
    "unexpected_reply",
    "ensure_issued",
    "ensure_complete",
    "hidden_heartbeat",
    "unknown",
})

SETTINGS_EVENTS = frozenset({
    "save_callback",
    "refresh",
    "probe_queued",
    "probe_done",
    "query_queued",
    "query_done",
    "gui_open",
    "gui_blocked",
    "client_failure",
})

SETTINGS_REASONS = frozenset({
    "ok",
    "none",
    "not_idle",
    "invalid_reply",
    "input_busy",
    "worker_failed",
    "save_failed",
    "focus_lost",
    "enqueue_failed",
    "worker_error",
    "unavailable",
    "not_ready",
    "reset_pending",
    "composition_active",
})

LIFECYCLE_NAMES = frozenset({"activate", "deactivate", "reset", "destroy"})

ADAPTER_REJECT_REASONS = frozenset({
    "layout",
    "selection",
    "copyright-text",
    "entry-text",
    "entry-flag",
    "entry-empty",
    "duplicate",
})

DICTIONARY_STAGES = frozenset({
    "guard",
    "title",
    "count",
    "prepare",
    "collect",
    "payload",
    "select",
    "restore",
    "state",
    "ensure",
    "body",
    "identity",
})

MAX_LINE = 8192
MAX_ELECTRONIC = 10

# ---------------------------------------------------------------------------
# Strict value validators.  Each returns the value or None (invalid).
# ---------------------------------------------------------------------------


def _int_value(minimum, maximum):
    pattern = re.compile(r"-?(?:0|[1-9][0-9]*)\Z")

    def validate(text):
        if not pattern.fullmatch(text):
            return None
        try: value = int(text)
        except (ValueError, OverflowError): return None
        return value if minimum <= value <= maximum else None

    return validate


def _bool_value(text):
    if text == "0":
        return 0
    if text == "1":
        return 1
    return None


def _enum_value(allowed):
    def validate(text):
        return text if text in allowed else None

    return validate


_uint32 = _int_value(0, 0xFFFFFFFF)
_uint64 = _int_value(0, 0xFFFFFFFFFFFFFFFF)
_slot = _int_value(0, MAX_ELECTRONIC - 1)
_kind = _int_value(-1, 2)
_selected = _int_value(-1, MAX_ELECTRONIC)
_count = _int_value(0, MAX_ELECTRONIC)
_emitted = _int_value(0, MAX_ELECTRONIC)
_bool = _bool_value
_event_code = _uint32
_queue = _int_value(0, 1000000)
_preedit = _int_value(0, 32768)
_coord = _int_value(-10000000, 10000000)
_positive_coord = _int_value(0, 10000000)
def _finite_float(minimum, maximum):
    def validate(text):
        try:
            value = float(text)
        except (ValueError, OverflowError):
            return None
        return value if math.isfinite(value) and minimum <= value <= maximum else None
    return validate
_scale = _finite_float(0.0000001, 16.0)
_geometry = _finite_float(-10000000.0, 10000000.0)
_nonnegative_geometry = _finite_float(0.0, 10000000.0)

_ENGINE_FIELDS = (
    ("event", _enum_value(ENGINE_EVENTS)),
    ("state", _enum_value(DICTIONARY_QUERY_STATES)),
    ("reason", _enum_value(ENGINE_REASONS)),
    ("kind", _kind),
    ("request", _uint32),
    ("session", _uint32),
    ("generation", _uint64),
    ("ordinal", _uint32),
    ("ticket", _uint64),
    ("snapshot_valid", _bool),
    ("snapshot_visible", _bool),
    ("snapshot_focused", _bool),
    ("context_generation", _uint64),
    ("displayed", _bool),
    ("entries", _count),
    ("reply", _bool),
    ("code", _uint32),
    ("current_valid", _bool),
    ("time_us", _uint64),
)

_SETTINGS_FIELDS = (
    ("event", _enum_value(SETTINGS_EVENTS)),
    ("reason", _enum_value(SETTINGS_REASONS)),
    ("session", _uint32),
    ("request", _uint32),
    ("generation", _uint64),
    ("epoch", _uint64),
    ("active", _bool),
    ("focus", _bool),
    ("busy", _bool),
    ("created", _bool),
    ("failed", _bool),
    ("reset_pending", _bool),
    ("composition_active", _bool),
    ("mode_pending", _bool),
    ("settings_pending", _bool),
    ("settings_attempted", _bool),
    ("detail_ready", _bool),
    ("helper_available", _bool),
    ("deferred_keys", _queue),
)

_LIFECYCLE_FIELDS = (
    ("name", _enum_value(LIFECYCLE_NAMES)),
    ("event", _event_code),
    ("session", _uint32),
    ("tracked", _bool),
    ("focus", _bool),
    ("active", _bool),
    ("busy", _bool),
    ("epoch", _uint64),
    ("resetPending", _bool),
    ("deferredKeys", _queue),
    ("clientUnfocusCommit", _bool),
    ("preeditBytes", _preedit),
    ("time_us", _uint64),
    ("frontend", _enum_value(CURSOR_FRONTENDS)),
)

_CURSOR_FIELDS = (
    ("event", _enum_value(frozenset({"sample"}))),
    ("reason", _enum_value(CURSOR_REASONS)),
    ("frontend", _enum_value(CURSOR_FRONTENDS)),
    ("coordinate_space", _enum_value(frozenset({"relative", "unspecified"}))),
    ("relative_rect", _bool),
    ("scale", _scale),
    ("rect_valid", _bool),
    ("rect_x", _coord),
    ("rect_y", _coord),
    ("rect_width", _positive_coord),
    ("rect_height", _positive_coord),
    ("session", _uint32),
    ("focus", _bool),
    ("displayed", _bool),
    ("snapshot_valid", _bool),
    ("snapshot_visible", _bool),
    ("time_us", _uint64),
)
_ANCHOR_FIELDS = (
    ("event", _enum_value(frozenset({"state"}))),
    ("frontend", _enum_value(CURSOR_FRONTENDS)),
    ("ui", _enum_value(frozenset({"classicui", "kimpanel", "other", "unknown"}))),
    ("eligible", _bool),
    ("connections", _int_value(0, 32)),
    ("mapped", _bool),
    ("panel_empty", _bool),
    ("time_us", _uint64),
)
_PLACEMENT_FIELDS = (
    ("event", _enum_value(frozenset({"placement"}))),
    ("status", _enum_value(PLACEMENT_STATUSES)),
    ("reason", _enum_value(PLACEMENT_REASONS)),
    ("backend", _enum_value(PLACEMENT_BACKENDS)),
    ("source", _enum_value(frozenset({"kwin"}))),
    ("window_id", _uint32),
) + tuple(
    (name, _geometry if name in {"candidate_x", "candidate_y", "work_x", "work_y"}
     else _nonnegative_geometry)
    for name in (
        "candidate_x", "candidate_y", "candidate_width", "candidate_height",
        "work_x", "work_y", "work_width", "work_height", "viewer_width",
        "viewer_height", "margin_x", "margin_y",
    )
)
_VIEWER_FIELD_VALIDATORS = {
    "event": _enum_value(VIEWER_EVENTS),
    "reason": _enum_value(PLACEMENT_REASONS | frozenset({"action", "displayable", "layer_unavailable"})),
    "backend": _enum_value(PLACEMENT_BACKENDS),
    "visible": _bool,
    "active": _bool,
    "self": _bool,
    "layer_protocol": _bool,
    "layer_shell": _bool,
    "session": _geometry,
    "context": _geometry,
    "generation": _geometry,
    "ordinal": _geometry,
    "shown": _bool,
}
_VIEWER_ORDERS = {
    "startup": ("event", "backend", "layer_protocol", "layer_shell"),
    "show": ("event", "backend", "visible", "active"),
    "hidden": ("event", "backend", "visible", "active"),
    "WindowActivate": ("event", "backend", "visible", "active"),
    "WindowDeactivate": ("event", "backend", "visible", "active"),
    "FocusIn": ("event", "backend", "visible", "active"),
    "FocusOut": ("event", "backend", "visible", "active"),
    "activeChanged": ("event", "active", "self", "backend"),
    "display": ("event", "reason", "backend", "session", "context", "generation", "ordinal", "visible", "shown"),
    "hide": ("event", "reason", "backend", "session", "context", "generation", "ordinal", "visible", "shown"),
}

_ADAPTER_SLOT_FIELDS = (
    ("slot", _slot),
    ("name_empty", _bool),
    ("path_empty", _bool),
    ("enabled", _bool),
    ("usable", _bool),
)

_ADAPTER_REJECT_FIELDS = (
    ("reason", _enum_value(ADAPTER_REJECT_REASONS)),
)

_DICTIONARY_OK_FIELDS = (
    ("count", _count),
    ("emitted", _emitted),
)

_DICTIONARY_ERROR_FIELDS = (
    ("stage", _enum_value(DICTIONARY_STAGES)),
    ("meta", _uint32),
    ("body", _uint32),
    ("selected", _selected),
    ("count", _count),
    ("emitted", _emitted),
)

_DICTIONARY_FAILED_FIELDS = (
    ("meta", _uint32),
    ("body", _uint32),
    ("selected", _selected),
    ("count", _count),
    ("emitted", _emitted),
)

_FIELD_TOKEN = re.compile(r"(?<!\S)([A-Za-z][A-Za-z0-9_]*)=(\S*)")

GUI_LAUNCH_EVENTS = frozenset({"refused", "x_error", "bridge_api"})
GUI_LAUNCH_TOOLS = frozenset({"unknown", "propertyaux", "dicut"})
GUI_LAUNCH_APIS = frozenset({
    "initialize", "create_handle", "create_context", "create_context_connect",
    "create_context_worker_create", "create_context_alias",
})
GUI_LAUNCH_REASONS = frozenset({
    "xauthority", "display", "endpoint", "owner", "private_home", "lock",
    "lock_active", "lock_open", "lock_permissions", "lock_hardlink",
    "layout", "installation", "dependencies", "root", "other",
    "cannot_open_display", "initialize", "create_handle",
    "create_context", "create_context_connect", "create_context_worker_create",
    "create_context_alias",
})
_GUI_LAUNCH_FIELDS = (
    ("event", _enum_value(GUI_LAUNCH_EVENTS)),
    ("reason", _enum_value(GUI_LAUNCH_REASONS)),
    ("tool", _enum_value(GUI_LAUNCH_TOOLS)),
    ("status", _int_value(0, 65535)),
)

# AUX_GET engine-failure diagnostics emitted by the worker as exactly one fixed
# line even when ATOK_IPC_DIAG is disabled. ``reason`` is the allowlisted
# failure branch, never a path, value, token or errno; unknown fields on the
# source line (path=, value=, ...) are dropped on re-build.
AUX_FAILURE_REASONS = frozenset({
    "allocation", "readonly_begin", "host_get", "reply_shape",
    "reply_text", "dicset_reply", "bitmask_reply", "edict_reply",
    "abbrev_reply", "abbrev_profile", "abbrev_value", "encode",
    "readonly_end",
})
# Optional second fixed field carried only by reason=abbrev_value. It names the
# rejected saved-value stage; no value, path, key, slot, token or errno.
AUX_FAILURE_DETAILS = frozenset({
    "fieldcount", "flag", "type", "basename_empty", "control",
    "label_length", "combined_length", "basename_length", "materialize", "internal",
})
_AUX_FAILURE_FIELDS = (
    ("event", _enum_value(frozenset({"failed"}))),
    ("reason", _enum_value(AUX_FAILURE_REASONS)),
    ("detail", _enum_value(AUX_FAILURE_DETAILS)),
    ("fields", _int_value(0, 0xFFFFFFFF)),
)


def _gui_launch_projection(event, reason, tool="unknown", status=None):
    fields = {"event": event, "reason": reason, "tool": tool}
    if status is not None:
        fields["status"] = status
    parsed = _parse_fields(" ".join(f"{key}={value}" for key, value in fields.items()),
                           _GUI_LAUNCH_FIELDS)
    if parsed is None or not _valid_gui_launch(parsed):
        return None
    return _format_fields("ATOK detail component=gui_launch",
                          [name for name, _ in _GUI_LAUNCH_FIELDS], parsed)


def _valid_gui_launch(parsed):
    event, reason = parsed.get("event"), parsed.get("reason")
    if event == "refused":
        return "status" not in parsed and reason in {
            "xauthority", "display", "endpoint", "owner", "private_home", "lock",
            "lock_active", "lock_open", "lock_permissions", "lock_hardlink",
            "layout", "installation", "dependencies", "root", "other"}
    if event == "x_error":
        return "status" not in parsed and reason == "cannot_open_display"
    if event == "bridge_api":
        # API status is evidence of bridge entry/return only, never window
        # creation, GUI readiness, or a successful user-visible launch.
        return "status" in parsed and reason in {
            "initialize", "create_handle", "create_context", "create_context_connect",
            "create_context_worker_create", "create_context_alias"}
    return False


def _sanitize_gui_launch(line):
    marker = "ATOK detail component=gui_launch"
    if re.search(re.escape(marker) + r"(?=\s|$)", line):
        parsed = _parse_fields(line.split(marker, 1)[1], _GUI_LAUNCH_FIELDS)
        if not parsed or not {"event", "reason", "tool"}.issubset(parsed):
            return None
        if not _valid_gui_launch(parsed):
            return None
        return _format_fields(marker, [name for name, _ in _GUI_LAUNCH_FIELDS], parsed)

    # Restrict these projections to known journal signatures. Never copy text
    # from the source line; even generic launcher failures become `other`.
    if re.search(r"(?<![A-Za-z0-9_.-])atokx3-tool\.py refuses to run as root$", line):
        return _gui_launch_projection("refused", "root")

    refused = re.search(r"(?<![A-Za-z0-9_.-])atokx3-tool\.py: (.+)$", line)
    if refused:
        message = refused.group(1)
        if message.startswith("XAUTHORITY"):
            reason = "xauthority"
        elif message.startswith("DISPLAY"):
            reason = "display"
        elif message.startswith(("AUX endpoint", "socket parent", "--socket")):
            reason = "endpoint"
        elif message.startswith("--owner-pid"):
            reason = "owner"
        elif message.startswith("private GUI home"):
            reason = "private_home"
        elif message.startswith("another ATOK settings GUI"):
            reason = "lock_active"
        elif message.startswith("cannot open settings lock"):
            reason = "lock_open"
        elif message.startswith("settings lock is not a private same-UID file"):
            reason = "lock_permissions"
        elif message.startswith("settings lock is hardlinked"):
            reason = "lock_hardlink"
        elif message.startswith("settings lock"):
            reason = "lock"
        elif message.startswith("missing installed GUI layout") or message.startswith("installed GUI layout"):
            reason = "layout"
        elif message.startswith(("bridge ", "protocol library", "PropertyAux product GUI", "DicUTAux product GUI")):
            reason = "installation"
        else:
            reason = "other"
        return _gui_launch_projection("refused", reason)

    dependency = re.search(r"installed (PropertyAux|DicUTAux) prerequisites are missing:\s*$", line)
    if dependency:
        tool = "propertyaux" if dependency.group(1) == "PropertyAux" else "dicut"
        return _gui_launch_projection("refused", "dependencies", tool)

    product_error = re.search(
        r"\((PropertyAux|DicUTAux):[0-9]+\): Gtk-WARNING \*\*: cannot open display(?::.*)?$", line)
    if product_error:
        tool = "propertyaux" if product_error.group(1) == "PropertyAux" else "dicut"
        return _gui_launch_projection("x_error", "cannot_open_display", tool)

    api_marker = "PAUX_BRIDGE event=api"
    if re.search(re.escape(api_marker) + r"(?=\s|$)", line):
        segment = line.split(api_marker, 1)[1]
        spec = (("api", _enum_value(GUI_LAUNCH_APIS)),
                ("status", _int_value(0, 65535)))
        parsed = _parse_fields(segment, spec)
        if not parsed or len(parsed) != 2:
            return None
        return _gui_launch_projection("bridge_api", parsed["api"], status=parsed["status"])
    return None


def _parse_fields(segment, spec):
    """Parse known fields from *segment*.

    Unknown keys (for example ``title`` or ``path``) are dropped.  A malformed
    or out-of-range value for a known key invalidates the entire line, and a
    duplicated known key is rejected.  Returns a dict on success, else None.
    """
    known = {name: validator for name, validator in spec}
    parsed = {}
    for match in _FIELD_TOKEN.finditer(segment):
        name = match.group(1)
        if name not in known:
            continue
        if name in parsed:
            return None
        value = known[name](match.group(2))
        if value is None:
            return None
        parsed[name] = value
    return parsed


def _format_fields(prefix, order, parsed):
    parts = [prefix]
    for name in order:
        if name in parsed:
            parts.append("%s=%d" % (name, parsed[name]) if isinstance(parsed[name], int)
                         else "%s=%s" % (name, parsed[name]))
    return " ".join(parts)


def _sanitize_aux_failure(line):
    marker = "ATOK detail component=aux_failure"
    # The trailing boundary rejects lookalike components such as
    # ``component=aux_failure_extra``; the field spec rejects unknown or
    # duplicated ``event``/``reason`` values and every private field.
    if re.search(re.escape(marker) + r"(?=\s|$)", line):
        parsed = _parse_fields(line.split(marker, 1)[1], _AUX_FAILURE_FIELDS)
        if not parsed or not {"event", "reason"}.issubset(parsed):
            return None
        if "detail" in parsed and parsed["reason"] != "abbrev_value":
            return None
        if "fields" in parsed and (parsed["reason"] != "abbrev_value"
                                   or parsed.get("detail") != "fieldcount"
                                   or parsed["fields"] not in (1, 2, 3, 5)):
            return None
        return _format_fields(marker, [name for name, _ in _AUX_FAILURE_FIELDS], parsed)
    return None


def _sanitize_line(raw):
    if not isinstance(raw, str):
        return None
    line = raw.replace("\x00", "").rstrip("\r\n")
    if not line or len(line) > MAX_LINE:
        return None
    if not line.strip():
        return None

    gui_launch = _sanitize_gui_launch(line)
    if gui_launch:
        return gui_launch

    aux_failure = _sanitize_aux_failure(line)
    if aux_failure:
        return aux_failure

    if "ATOK detail component=cursor" in line:
        parsed = _parse_fields(line.split("ATOK detail component=cursor", 1)[1], _CURSOR_FIELDS)
        if not parsed or len(parsed) != len(_CURSOR_FIELDS): return None
        if parsed["coordinate_space"] != ("relative" if parsed["relative_rect"] else "unspecified"): return None
        if parsed["rect_valid"] and parsed["rect_height"] <= 0: return None
        return _format_fields("ATOK detail component=cursor", [n for n,_ in _CURSOR_FIELDS], parsed)

    if "ATOK detail component=anchor" in line:
        parsed = _parse_fields(line.split("ATOK detail component=anchor", 1)[1], _ANCHOR_FIELDS)
        if not parsed or len(parsed) != len(_ANCHOR_FIELDS): return None
        return _format_fields("ATOK detail component=anchor",
                              [name for name, _ in _ANCHOR_FIELDS], parsed)

    if "ATOK detail component=viewer" in line:
        segment = line.split("ATOK detail component=viewer", 1)[1]
        is_placement = "event=placement" in segment
        if is_placement:
            parsed = _parse_fields(segment, _PLACEMENT_FIELDS)
            if not parsed or len(parsed) != len(_PLACEMENT_FIELDS): return None
            order = [n for n,_ in _PLACEMENT_FIELDS]
        else:
            raw_event = re.search(r"(?<!\S)event=(\S+)", segment)
            if not raw_event or raw_event.group(1) not in VIEWER_EVENTS: return None
            event = raw_event.group(1)
            spec = tuple((name, _VIEWER_FIELD_VALIDATORS[name]) for name in _VIEWER_ORDERS[event])
            parsed = _parse_fields(segment, spec)
            if not parsed or len(parsed) != len(spec): return None
            order = [n for n,_ in spec]
        return _format_fields("ATOK detail component=viewer", order, parsed)

    if "ATOK detail component=settings" in line:
        segment = line.split("ATOK detail component=settings", 1)[1]
        parsed = _parse_fields(segment, _SETTINGS_FIELDS)
        if not parsed or "event" not in parsed or "reason" not in parsed:
            return None
        return _format_fields("ATOK detail component=settings",
                              [name for name, _ in _SETTINGS_FIELDS], parsed)

    if "ATOK detail component=engine" in line:
        segment = line.split("ATOK detail component=engine", 1)[1]
        parsed = _parse_fields(segment, _ENGINE_FIELDS)
        if not parsed or "event" not in parsed:
            return None
        # engine requires an event; reason is desirable but older/ad-hoc
        # synthetic lines may omit it.
        if "reason" in parsed and parsed["reason"] not in ENGINE_REASONS:
            return None
        return _format_fields("ATOK detail component=engine",
                              [name for name, _ in _ENGINE_FIELDS], parsed)

    if "ATOK detail component=lifecycle" in line:
        segment = line.split("ATOK detail component=lifecycle", 1)[1]
        parsed = _parse_fields(segment, _LIFECYCLE_FIELDS)
        if not parsed or "name" not in parsed or "event" not in parsed:
            return None
        return _format_fields("ATOK detail component=lifecycle",
                              [name for name, _ in _LIFECYCLE_FIELDS], parsed)

    if "LE adapter: electronic metadata rejected" in line:
        segment = line.split("LE adapter: electronic metadata rejected", 1)[1]
        parsed = _parse_fields(segment, _ADAPTER_REJECT_FIELDS)
        if not parsed or "reason" not in parsed:
            return None
        return "LE adapter: electronic metadata rejected " + "reason=%s" % parsed["reason"]

    if "LE adapter: electronic metadata slot=" in line:
        segment = line.split("LE adapter: electronic metadata", 1)[1]
        parsed = _parse_fields(segment, _ADAPTER_SLOT_FIELDS)
        if not parsed or len(parsed) != len(_ADAPTER_SLOT_FIELDS):
            return None
        return _format_fields("LE adapter: electronic metadata",
                              [name for name, _ in _ADAPTER_SLOT_FIELDS], parsed)

    if "dictionary query result=ok" in line:
        segment = line.split("dictionary query result=ok", 1)[1]
        parsed = _parse_fields(segment, _DICTIONARY_OK_FIELDS)
        if not parsed or len(parsed) != len(_DICTIONARY_OK_FIELDS):
            return None
        return _format_fields("dictionary query result=ok",
                              [name for name, _ in _DICTIONARY_OK_FIELDS], parsed)

    if "dictionary query result=error" in line:
        segment = line.split("dictionary query result=error", 1)[1]
        parsed = _parse_fields(segment, _DICTIONARY_ERROR_FIELDS)
        if not parsed or "stage" not in parsed:
            return None
        return _format_fields("dictionary query result=error",
                              [name for name, _ in _DICTIONARY_ERROR_FIELDS], parsed)

    if "dictionary query failed" in line:
        segment = line.split("dictionary query failed", 1)[1]
        parsed = _parse_fields(segment, _DICTIONARY_FAILED_FIELDS)
        if not parsed:
            return None
        return _format_fields("dictionary query failed",
                              [name for name, _ in _DICTIONARY_FAILED_FIELDS], parsed)

    return None


def sanitize_journal(text):
    """Return only allowlisted, rebuilt diagnostic lines from journal *text*.

    The input may be the full raw journal output.  Lines that do not match a
    known diagnostic family are discarded, as are secret-bearing unknown
    fields.  No substring of the raw line is copied verbatim except validated
    fixed values.
    """
    if not isinstance(text, str):
        return []
    result = []
    for raw in text.splitlines():
        line = _sanitize_line(raw)
        if line:
            result.append(line)
    return result


# ---------------------------------------------------------------------------
# Report writing
# ---------------------------------------------------------------------------

_REVISION = re.compile(r"[0-9a-fA-F]{4,64}\Z")
_TIME_LABEL = re.compile(r"(?:@[0-9]{1,12}|[0-9]{4}-[0-9]{2}-[0-9]{2}(?:[ T][0-9]{2}:[0-9]{2}(?::[0-9]{2}(?:\.[0-9]+)?)?(?:Z|[+-][0-9]{2}:?[0-9]{2})?)?|-[0-9]{1,6}(?:s|sec|min|minutes?|h|hours?|d|days?))\Z")


def _safe_revision(revision):
    text = str(revision or "").strip()
    return text if _REVISION.fullmatch(text) else "unavailable"


def _utc_now_iso():
    return datetime.now(timezone.utc).isoformat(timespec="seconds")


def _utc_iso(epoch):
    if epoch is None:
        return "not recorded"
    return datetime.fromtimestamp(epoch, timezone.utc).isoformat(timespec="seconds")


def _safe_time_label(label):
    if label is None:
        return None
    text = str(label)
    return text if _TIME_LABEL.fullmatch(text) else "provided (redacted)"


def _write_private(path, data):
    flags = os.O_WRONLY | os.O_CREAT | os.O_EXCL
    fd = os.open(str(path), flags, 0o600)
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as handle:
            handle.write(data)
            handle.flush()
            os.fsync(handle.fileno())
    except BaseException:
        try:
            os.unlink(str(path))
        except OSError:
            pass
        raise
    try:
        os.chmod(str(path), 0o600)
    except OSError:
        pass


def write_report(basePath, sanitizedlines, revision, *, started_at=None, finished_at=None,
                 mode="interactive", since_label=None, until_label=None,
                 journal_exit=None, journal_error=None, observations=None,
                 include_observations=False):
    """Create a new private report directory and return its path.

    ``sanitizedlines`` is re-sanitised before writing, so a caller cannot
    accidentally persist raw journal text.  The directory name is unique
    (UTC second + random suffix); the function never reuses or overwrites an
    existing directory.
    """
    base = Path(basePath)
    base.mkdir(parents=True, exist_ok=True, mode=0o700)

    clean = sanitize_journal("\n".join(
        str(item) for item in (sanitizedlines or []) if item is not None))

    run_dir = None
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    for _ in range(128):
        candidate = base / ("%s-%s" % (stamp, secrets.token_hex(4)))
        try:
            os.mkdir(str(candidate), 0o700)
        except FileExistsError:
            continue
        run_dir = candidate
        break
    if run_dir is None:
        raise RuntimeError("could not allocate a unique report directory")
    try:
        os.chmod(str(run_dir), 0o700)
    except OSError:
        pass

    revision_text = _safe_revision(revision)
    finished = _utc_iso(finished_at) if finished_at is not None else _utc_now_iso()

    report = [
        "# 電子辞典・詳細表示 手動診断レポート",
        "",
        "- Repository HEAD: `%s`" % revision_text,
        "- Collection mode: %s" % str(mode),
        "- Collection start (UTC): %s" % _utc_iso(started_at),
        "- Collection end (UTC): %s" % finished,
    ]
    if since_label is not None:
        report.append("- journalctl since: `%s`" % _safe_time_label(since_label))
    if until_label is not None:
        report.append("- journalctl until: `%s`" % _safe_time_label(until_label))
    if journal_exit is not None:
        report.append("- journalctl exit status: %d" % int(journal_exit))
    if journal_error:
        report.append("- journalctl collection error: %s" % str(journal_error))
    report.extend([
        "- Sanitized diagnostic line count: %d" % len(clean),
        "",
        "> これは自動GUI検証ではありません。利用者が手動で操作し、目視した結果の記録です。",
        "> 入力・表示・タブ切替の成功を自動判定したものではなく、PASSを主張しません。",
        "> journalctlエラー、診断行0件、期待イベントの欠落はPASSを意味しません。",
        "",
        "## 保存範囲",
        "",
        "辞書名、path、本文、候補title、入力文字、ユーザー設定、生のjournal行は保存しません。",
        "`diagnostics.log` には、許可した固定fieldを数値・列挙値として検証し、",
        "既知の診断行だけを再構築した内容を記録します。",
        "",
    ])
    if not clean:
        report.extend([
            "## 結果",
            "",
            "一致する診断行は0件でした。PASSではなく、未取得として扱ってください。",
            "",
        ])

    if include_observations and observations:
        report.extend([
            "## 操作者の観察（固定選択のみ）",
            "",
        ])
        for label, value in observations:
            report.append("- %s: %s" % (str(label), str(value)))
        report.append("")

    report_text = "\n".join(report)
    diagnostics_text = "".join(line + "\n" for line in clean)

    _write_private(run_dir / "REPORT.md", report_text)
    _write_private(run_dir / "diagnostics.log", diagnostics_text)
    return run_dir


# ---------------------------------------------------------------------------
# Journal collection (no shell, no raw persistence)
# ---------------------------------------------------------------------------


def build_journal_command(since, until=None):
    command = ["journalctl", "--user", "-b", "--since", str(since)]
    if until is not None:
        command.extend(["--until", str(until)])
    command.extend(["--no-pager", "-o", "cat"])
    return command


def collect_journal(since, until=None, timeout=60):
    """Run journalctl and return ``(stdout, exit_code, error_label)``.

    ``error_label`` is a fixed description, never raw stderr, so no path or
    ad-hoc user text is carried into the report.
    """
    command = build_journal_command(since, until)
    try:
        completed = subprocess.run(
            command, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            text=True, encoding="utf-8", errors="replace",
            timeout=timeout, shell=False, check=False)
    except FileNotFoundError:
        return "", None, "journalctl not found"
    except subprocess.TimeoutExpired:
        return "", None, "journalctl timed out"
    except OSError:
        return "", None, "journalctl could not be started"
    if completed.returncode != 0:
        return (completed.stdout or "", completed.returncode,
                "journalctl exited with status %d" % completed.returncode)
    return completed.stdout or "", 0, None


# ---------------------------------------------------------------------------
# Git helpers: exact-path commit only
# ---------------------------------------------------------------------------


def _run_git(repo, args, timeout=30):
    return subprocess.run(
        ["git", "-C", str(repo)] + list(args),
        stdout=subprocess.PIPE, stderr=subprocess.PIPE,
        text=True, encoding="utf-8", errors="replace",
        timeout=timeout, shell=False, check=False)


def _git_repo_root(candidate):
    try:
        completed = _run_git(candidate, ["rev-parse", "--show-toplevel"])
    except (OSError, subprocess.TimeoutExpired):
        return None
    if completed.returncode != 0:
        return None
    root = completed.stdout.strip()
    return Path(root) if root else None


def _git_head(repo):
    try:
        completed = _run_git(repo, ["rev-parse", "HEAD"])
    except (OSError, subprocess.TimeoutExpired):
        return "unavailable"
    if completed.returncode != 0:
        return "unavailable"
    return completed.stdout.strip() or "unavailable"


def _is_within(root, path):
    try:
        Path(path).resolve().relative_to(Path(root).resolve())
        return True
    except (ValueError, OSError):
        return False


def _has_symlink_component(root, path):
    root = Path(root).resolve()
    try:
        # Keep the lexical absolute path here: resolving first would erase
        # evidence that an otherwise in-repository component is a symlink.
        relative = Path(os.path.abspath(str(path))).relative_to(root)
    except (ValueError, OSError):
        return True
    current = root
    for part in relative.parts:
        current = current / part
        if current.is_symlink():
            return True
    return False


def _expected_root():
    """Infer the checkout root from this script, not the caller's cwd."""
    return Path(__file__).resolve().parents[2]


def _commit_report(repo, report_dir):
    files = [report_dir / "REPORT.md", report_dir / "diagnostics.log"]
    relative = []
    for path in files:
        if path.is_symlink() or not path.is_file():
            print("error: report file is not a regular file: %s" % path, file=sys.stderr)
            return 1
        if not _is_within(repo, path) or _has_symlink_component(repo, path):
            print("error: report path escapes the repository or uses a symlink: %s" % path,
                  file=sys.stderr)
            return 1
        relative.append(path.resolve().relative_to(Path(repo).resolve()).as_posix())

    added = _run_git(repo, ["add", "--"] + relative)
    if added.returncode != 0:
        print("error: git add failed; report files were preserved at %s" % report_dir,
              file=sys.stderr)
        if added.stderr:
            print(added.stderr.strip(), file=sys.stderr)
        return 1

    message = "docs(evidence): add electronic detail manual report %s" % report_dir.name
    committed = _run_git(repo, ["commit", "--only", "-m", message, "--"] + relative)
    if committed.returncode != 0:
        print("error: git commit failed; report files were preserved at %s" % report_dir,
              file=sys.stderr)
        if committed.stderr:
            print(committed.stderr.strip(), file=sys.stderr)
        return 1

    head = _git_head(repo)
    print("report: %s" % report_dir)
    print("commit: %s" % head)
    print("push: not performed")
    return 0


def _check_commit_preconditions(repo, base):
    """Validate repository and output location before any GUI work."""
    if _git_head(repo) == "unavailable":
        print("error: repository HEAD is unavailable; cannot use --commit",
              file=sys.stderr)
        return False
    if not _is_within(repo, base):
        print("error: --output-dir is outside the git repository: %s" % base,
              file=sys.stderr)
        return False
    if _has_symlink_component(repo, base):
        print("error: --output-dir uses a symlink component; refusing --commit",
              file=sys.stderr)
        return False
    return True


# ---------------------------------------------------------------------------
# Interactive manual trial
# ---------------------------------------------------------------------------

MANUAL_STEPS = """\
このコマンドは実GUIを自動操作しません。利用者が次の固定手順を手動で行います。

■ 開始前
  1. 未確定入力（変換中・選択中）を確定または取消して終了する。
  2. 表示中の詳細ウィンドウがあれば閉じる。
  3. 入力先アプリと入力経路（native Wayland / XWayland）を自分で把握しておく。

■ 手順A「つ」→「津」
  1. テキスト入力欄で「つ」と入力し、変換して「津」を選ぶ。
  2. Endを押さずに2秒以上静止する。
  3. 期待: 詳細ウィンドウが自動表示され、利用可能なら電子辞典タブが2件見える。
  4. Escapeで取消す。

■ 手順B「たいしょう」→「対象」
  1. 「たいしょう」と入力し、変換して「対象」を選ぶ。
  2. Endを押さずに2秒以上静止する。
  3. 期待: 用例タブが表示され、利用可能なら電子辞典タブも表示される。
  4. Endを押してタブが切り替わることを観察する。
  5. Escapeで取消す。

観察結果は後で yes / no / 未記録 の固定選択だけを尋ねます。
自由記述は入力せず、辞書名・本文・入力文字・ユーザー設定は記録しません。
"""

OBSERVATIONS = (
    ("A: 津でEndなしに詳細ウィンドウが表示された", "a_window"),
    ("A: 津で電子辞典タブが2件見えた", "a_two_dictionaries"),
    ("B: 対象で用例タブが表示された", "b_usage"),
    ("B: 対象で電子辞典タブが表示された", "b_dictionaries"),
    ("B: Endでタブが切り替わった", "b_end"),
)


def _prompt_enter(message):
    try:
        input(message)
    except EOFError:
        return False
    return True


def _ask_observation(label):
    choices = {"y": "yes", "n": "no", "s": "not-recorded"}
    while True:
        try:
            answer = input("%s [y/n/s=未記録] -> " % label).strip().lower()
        except EOFError:
            return None
        if answer == "":
            return "not-recorded"
        if answer in choices:
            return choices[answer]
        print("y, n, s のいずれかを入力してください。")


def _ask_include_observations():
    try:
        answer = input("観察結果（固定のyes/noのみ）をREPORT.mdへ記録しますか？ [y/N] -> ")
    except EOFError:
        return False
    return answer.strip().lower() == "y"


def _interactive_window():
    print(MANUAL_STEPS)
    if not _prompt_enter("準備ができたら Enter を押してください（ここからjournal収集を開始します）: "):
        return None
    started = time.time()
    print("収集開始: %s" % _utc_iso(started))
    print("手動テストを実施してください。")
    if not _prompt_enter("テストが終わったら Enter を押してください（ここで収集を終了します）: "):
        return None
    finished = time.time()
    print("収集終了: %s" % _utc_iso(finished))
    return "@%.6f" % started, "@%.6f" % finished, started, finished


def _interactive_placement_window():
    print(PLACEMENT_STEPS)
    if not _prompt_enter("採取開始前にEnter（journal収集を開始）: "):
        return None
    started = time.time()
    print("収集開始: %s" % _utc_iso(started))
    print("上記の配置試験を手動で実施してください。")
    if not _prompt_enter("試験終了後にEnter（journal収集を終了）: "):
        return None
    finished = time.time()
    print("収集終了: %s" % _utc_iso(finished))
    return "@%.6f" % started, "@%.6f" % finished, started, finished


def _default_output_dir(repo):
    return Path(repo) / "docs" / "evidence" / "electronic-detail-runs"


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Collect allowlisted electronic-detail diagnostics from a manual GUI trial.")
    parser.add_argument("--since", help="journalctl --since value; enables non-interactive collection")
    parser.add_argument("--placement", action="store_true", help="use the native Wayland cursor-placement manual profile")
    parser.add_argument("--until", help="journalctl --until value (with --since)")
    parser.add_argument("--output-dir", help="report parent directory "
                        "(default: <repo>/docs/evidence/electronic-detail-runs)")
    parser.add_argument("--commit", action="store_true",
                        help="commit only the two new report files; never push")
    args = parser.parse_args(argv)

    if args.until is not None and args.since is None:
        parser.error("--until requires --since (non-interactive collection)")

    script_root = _expected_root()
    repo = _git_repo_root(script_root) or script_root

    if args.output_dir:
        base = Path(args.output_dir).expanduser()
        if not base.is_absolute():
            base = Path.cwd() / base
    else:
        base = _default_output_dir(repo)
    base = Path(os.path.abspath(str(base)))

    if args.commit:
        if _git_repo_root(script_root) is None:
            print("error: this script must live in a git checkout to use --commit",
                  file=sys.stderr)
            return 1
        repo = _git_repo_root(script_root)
        if not _check_commit_preconditions(repo, base):
            return 1

    started_at = None
    finished_at = None
    since_label = args.since
    until_label = args.until
    observations = []
    include_observations = False
    mode = "since (existing journal logs)"

    if args.placement:
        mode = "native Wayland placement manual profile"
    if args.since is None and args.placement:
        window = _interactive_placement_window()
        if window is None:
            print("収集中止: レポートは作成していません。", file=sys.stderr)
            return 1
        since_label, until_label, started_at, finished_at = window
    elif args.since is None:
        window = _interactive_window()
        if window is None:
            print("収集中止: レポートは作成していません。", file=sys.stderr)
            return 1
        since_label, until_label, started_at, finished_at = window
        mode = "interactive manual trial"
    else:
        finished_at = time.time()

    raw, exit_code, error_label = collect_journal(since_label, until_label)
    sanitized = sanitize_journal(raw)
    # Drop the raw text as soon as the allowlisted projection exists.
    del raw

    if args.since is not None:
        print("収集した診断行: %d" % len(sanitized))
        if error_label:
            print("journalctl: %s" % error_label, file=sys.stderr)
    elif args.since is None and not args.placement:
        answers = []
        for label, _key in OBSERVATIONS:
            answers.append((label, _ask_observation(label)))
        include_observations = _ask_include_observations()
        if include_observations:
            observations = [(label, value or "not-recorded") for label, value in answers]

    revision = _git_head(repo) if _git_repo_root(script_root) else "unavailable"
    report_dir = write_report(
        base, sanitized, revision,
        started_at=started_at, finished_at=finished_at, mode=mode,
        since_label=since_label, until_label=until_label,
        journal_exit=exit_code, journal_error=error_label,
        observations=observations, include_observations=include_observations)

    print("作成したレポート: %s" % report_dir)
    print("診断行数: %d" % len(sanitized))
    if not sanitized:
        print("注意: 一致する診断行は0件です。PASSではありません。", file=sys.stderr)
    if error_label:
        print("注意: %s。PASSではありません。" % error_label, file=sys.stderr)

    if args.commit:
        return _commit_report(repo, report_dir)

    print("commit: 未実行（--commit 指定なし）")
    return 0


if __name__ == "__main__":
    sys.exit(main())
