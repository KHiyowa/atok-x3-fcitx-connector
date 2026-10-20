#!/usr/bin/env python3
"""Isolated per-case persistence matrix over the real 32bit ATOK LE.

Each probeable schema case is exercised as a direct IPC contract test:

    read baseline -> save target -> readback -> reopen (new role context)
    -> read -> restart (new worker process on the same store) -> read

``persistence`` is reported from real LE replies only.  Because this runner
never drives the product GTK2 GUI and never observes input behavior,
``effect`` and ``gui`` are always ``unverified`` unless a caller supplies an
explicit behavior/GUI observation.  A successfully acknowledged Save is *not*
treated as evidence that the setting took effect.

``persistence=failed`` means the *verification contract* could not be satisfied
(the observed baseline / save ack / readback / reopened / restarted identity
chain did not hold).  It is deliberately not described as proof that the
underlying store lost the setting: a readback correlation defect (for example
a Get that returns a different or masked value while the real store persisted)
also fails this contract.

The runner is designed to execute *inside* one ``--network=none`` container
with the product mounted read-only (the parent orchestrates that container).
It spawns the 32bit worker directly through ``/lib32/ld-linux.so.2``; it never
opens a real user home and never writes outside the approved output/scratch
roots (``/tmp/opencode``).  Every invocation gets a unique run directory, so
repeated runs can never reuse a previous case store.

The planning and classification semantics live in ``settings_matrix.py`` and
are imported directly rather than duplicated here.
"""
import argparse
import json
import os
import pathlib
import shutil
import subprocess
import sys
import time
import uuid

ROOT = pathlib.Path(__file__).resolve().parents[2]
for _entry in (ROOT / "tools", ROOT / "tools/probe", ROOT / "tests/ipc"):
    _entry_str = str(_entry)
    if _entry_str not in sys.path:
        sys.path.insert(0, _entry_str)

from settings_matrix import classify_case, plan_cases

# Approved external roots; callers cannot override these away.
APPROVED_ROOT = pathlib.Path("/tmp/opencode")

# IPC constants (kept local so the runner does not depend on a worker fixture).
AUX_GET = 8
NATIVE_SAVE = 11
CREATE_NATIVE_GUI = 15
DESTROY = 5
STOP = 7
GET_COMMAND = 0x04200003
SAVE_COMMAND = 0x04200004
FINISH_COMMAND = 0x0420000a
# A GUI/native role Get with token/index 5..14 is reserved by the worker for
# the 24-string dictionary-set profile shape and is rejected E_STATE otherwise,
# so single-key reads must use a token outside that window.
GET_TOKEN = 1
SAVE_TOKEN = 17
LOADER = "/lib32/ld-linux.so.2"
LIBRARY_PATH = "/lib32:/usr/lib32:/opt/atokx3/lib/server"
DEFAULT_LE = "/product/usr/lib/iiim/le/atokx3/atokx3.so"

# Imported canonical wire helpers.
from check_worker import aux_request, Client
from check_kana_save import response
from check_dicset_compat import get

# Sections whose rows are inventoried but never driven by this runner.  The
# palette is not implemented yet, and the dictionary/learning section is
# maintenance state rather than a simple scalar setting.  These rows still
# appear in the report with an explicit skip reason.
DEFERRED_SECTIONS = {
    "ＡＴＯＫパレット": "palette rows are deferred",
    "辞書・学習": "dictionary/learning maintenance rows are not probed",
}


def _failure(row, observation, phase, exc):
    row.update({"persistence": "failed", "failed_phase": phase,
                "effect": "unverified", "gui": "unverified",
                "error": f"{type(exc).__name__}: {exc}"})
    row["observation"] = observation
    return row


def run_case(backend, item, target):
    """Probe one case and return the per-case evidence row.

    ``target`` may be a scalar label or an iterable of candidate labels.  With
    an iterable the first candidate different from the observed baseline is
    used; if every candidate already matches, no save is attempted and the
    case is left ``unverified`` (a no-op is never a valid change test).
    """
    row = {"id": item.get("id"), "section": item.get("section"),
           "key": item.get("key")}
    observation = {"target": target}
    try:
        baseline = backend.read(item)
    except Exception as exc:
        # A rejected baseline query is an unreadable case, not a failed save.
        row.update({"persistence": "unverified", "effect": "unverified",
                    "gui": "unverified", "failed_phase": "baseline",
                    "error": f"{type(exc).__name__}: {exc}"})
        row["observation"] = observation
        return row
    observation["baseline"] = baseline
    if isinstance(target, (list, tuple, set, frozenset)):
        target = next((value for value in target if value != baseline), None)
    observation["target"] = target

    if target is None or target == baseline:
        observation["unchanged"] = True
        row.update(classify_case(observation))
        row["observation"] = observation
        return row

    try:
        ack = backend.save(item, target)
    except Exception as exc:
        return _failure(row, observation, "save", exc)
    if not ack:
        # An observed refusal must stop the case; later reads would be no
        # evidence that anything was saved.
        return _failure(row, observation, "save",
                        RuntimeError("save was not acknowledged"))
    observation["save_ack"] = True
    try:
        observation["readback"] = backend.read(item)
    except Exception as exc:
        return _failure(row, observation, "readback", exc)
    try:
        backend.reopen()
        observation["reopened"] = backend.read(item)
    except Exception as exc:
        return _failure(row, observation, "reopen", exc)
    try:
        backend.restart()
        observation["restarted"] = backend.read(item)
    except Exception as exc:
        return _failure(row, observation, "restart", exc)

    row.update(classify_case(observation))
    row["observation"] = observation
    return row


class WorkerBackend:
    """Live backend: one 32bit worker process over a private Unix socket.

    ``reopen`` destroys the native settings role context and creates a fresh
    one in the same worker (a new role context, not a worker restart).
    ``restart`` shuts the worker down and spawns a new process on the *same*
    store, which is the only way a case proves cross-process persistence.  A
    shutdown that exits nonzero, times out, or has to be force-killed is never
    reported as a clean restart: it raises ``RuntimeError``.
    """

    def __init__(self, worker_binary, store, scratch, le_library=DEFAULT_LE,
                 loader=LOADER, library_path=LIBRARY_PATH, diag=False):
        self.worker_binary = str(worker_binary)
        self.store = pathlib.Path(store)
        self.scratch = pathlib.Path(scratch)
        self.le_library = str(le_library)
        self.loader = loader
        self.library_path = library_path
        self.diag = diag
        self.process = None
        self.client = None
        self.session = None
        self.pids = []
        self.lifecycle = []
        self._generation = 0
        self._next_session = 2
        self._stopped = False
        self._log_handle = None
        self.log_path = self.scratch / "worker.log"
        self.lifecycle_path = self.scratch / "lifecycle.jsonl"

    # -- evidence ----------------------------------------------------------
    def _write_lifecycle(self):
        try:
            self.scratch.mkdir(parents=True, exist_ok=True)
            with self.lifecycle_path.open("w", encoding="utf-8") as handle:
                for entry in self.lifecycle:
                    handle.write(json.dumps(entry, ensure_ascii=False) + "\n")
        except OSError:
            pass

    # -- process lifecycle -------------------------------------------------
    def _environment(self):
        env = {
            "PATH": os.environ.get("PATH", "/usr/local/bin:/usr/bin:/bin"),
            "LANG": os.environ.get("LANG", "C.UTF-8"),
            "HOME": str(self.scratch),
            "ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE": "1",
        }
        if self.diag or os.environ.get("ATOK_IPC_DIAG") == "1":
            env["ATOK_IPC_DIAG"] = "1"
        return env

    def _spawn(self):
        self.scratch.mkdir(parents=True, exist_ok=True)
        self._generation += 1
        generation = self._generation
        socket_path = self.scratch / f"worker-{generation}.sock"
        self.socket_path = socket_path
        command = [self.loader, "--library-path", self.library_path,
                   self.worker_binary, self.le_library, str(socket_path),
                   "--native-store", str(self.store), "--native-gui"]
        self._log_handle = self.log_path.open("ab")
        self.process = subprocess.Popen(command, env=self._environment(),
                                        stdout=self._log_handle,
                                        stderr=subprocess.STDOUT)
        entry = {"generation": generation, "pid": self.process.pid,
                 "socket": str(socket_path), "spawned": True,
                 "socket_ready": False, "stop_status": None,
                 "stop_forced": False, "stop_error": None}
        self.lifecycle.append(entry)
        self.pids.append(self.process.pid)
        self._write_lifecycle()
        self._stopped = False
        deadline = time.monotonic() + 20
        while not socket_path.exists():
            if self.process.poll() is not None:
                entry["spawn_exit"] = self.process.returncode
                self._write_lifecycle()
                raise RuntimeError(
                    f"worker exited before creating its socket (status "
                    f"{self.process.returncode}); see {self.log_path}")
            if time.monotonic() > deadline:
                entry["spawn_timeout"] = True
                self._write_lifecycle()
                raise RuntimeError(f"worker socket did not appear: {socket_path}")
            time.sleep(0.02)
        entry["socket_ready"] = True
        self._write_lifecycle()

    def _connect(self):
        self.client = Client(self.socket_path)

    def _create_role(self):
        self.session = self._next_session
        self._next_session += 1
        self.client.request(CREATE_NATIVE_GUI, self.session)

    def start(self):
        self._spawn()
        self._connect()
        self._create_role()

    def _stop(self):
        if self._stopped and self.process is None and self.client is None:
            return
        entry = self.lifecycle[-1] if self.lifecycle else None
        client_error = None
        if self.client is not None:
            try:
                if self.session is not None:
                    self.client.request(DESTROY, self.session)
                self.client.request(STOP)
            except Exception as exc:
                client_error = f"{type(exc).__name__}: {exc}"
            finally:
                try:
                    self.client.close()
                finally:
                    self.client = None
        self.session = None
        status = None
        killed = False
        if self.process is not None:
            try:
                status = self.process.wait(timeout=20)
            except subprocess.TimeoutExpired:
                killed = True
                self.process.terminate()
                try:
                    status = self.process.wait(timeout=10)
                except subprocess.TimeoutExpired:
                    self.process.kill()
                    status = self.process.wait(timeout=10)
            finally:
                self.process = None
        if entry is not None:
            entry["stop_status"] = status
            entry["stop_forced"] = killed
            entry["stop_error"] = client_error
        self._write_lifecycle()
        if self._log_handle is not None:
            self._log_handle.close()
            self._log_handle = None
        self._stopped = True
        if killed:
            raise RuntimeError(
                "worker did not stop gracefully; forced kill is not a clean "
                "restart")
        if status != 0:
            raise RuntimeError(
                f"worker stop exited nonzero (status={status}); not a clean "
                "restart")
        if client_error is not None:
            # The DESTROY/STOP exchange did not complete.  Even with a zero
            # exit status this is not a clean shutdown, so fail closed and
            # keep the diagnostic in the lifecycle entry.
            raise RuntimeError(
                f"graceful shutdown request failed: {client_error}")

    def close(self):
        self._stop()

    # -- backend contract --------------------------------------------------
    def read(self, item):
        if self.client is None or self.session is None:
            raise RuntimeError("worker is not running")
        section, key = item["section"], item["key"]
        _, texts = get(self.client, self.session,
                       [5, 2, GET_COMMAND, GET_TOKEN, 1],
                       [section, key])
        # A single-key Get must echo exactly the requested (section, key) and
        # then one value.  Anything else (including a value for a different
        # setting) is not usable evidence and must fail closed rather than be
        # recorded as the requested setting's value.
        if len(texts) != 3:
            raise RuntimeError(
                f"Get returned {len(texts)} strings, expected section, key, "
                "value")
        if texts[0] != section or texts[1] != key:
            raise RuntimeError(
                f"Get reply identity {texts[:2]!r} does not match request "
                f"{[section, key]!r}")
        return texts[2]

    def save(self, item, value):
        if self.client is None or self.session is None:
            raise RuntimeError("worker is not running")
        payload = aux_request([5, 3, SAVE_COMMAND, SAVE_TOKEN, 1],
                              [item["section"], item["key"], value])
        events = self.client.request(NATIVE_SAVE, self.session, payload)
        response(events, self.session, SAVE_COMMAND, SAVE_TOKEN)
        events = self.client.request(
            NATIVE_SAVE, self.session, aux_request([4, 0, FINISH_COMMAND, 0]))
        response(events, self.session, FINISH_COMMAND, 0)
        return True

    def reopen(self):
        self.client.request(DESTROY, self.session)
        self.session = None
        self._create_role()

    def restart(self):
        self._stop()
        self._spawn()
        self._connect()
        self._create_role()


def _sanitize(name):
    return "".join(ch if ch.isalnum() or ch in "-_." else "_" for ch in str(name))


def _under(path, root):
    path = pathlib.Path(path).expanduser().resolve()
    root = pathlib.Path(root).expanduser().resolve()
    return path == root or root in path.parents


def _resolve_output(output_dir, output_root):
    """Resolve --output-dir under the canonical approved root.

    ``output_root`` may only narrow the search inside the hardcoded approved
    root; it can never move it somewhere else (for example ``/var/tmp``).
    """
    approved = APPROVED_ROOT.resolve()
    root = pathlib.Path(output_root).expanduser().resolve()
    if not _under(root, approved):
        raise SystemExit(f"output root must stay under {approved}: {root}")
    out = pathlib.Path(output_dir).expanduser().resolve()
    if not _under(out, root):
        raise SystemExit(f"--output-dir must resolve under {root}: {out}")
    if _under(out, ROOT):
        raise SystemExit(f"--output-dir must stay outside the repository: {out}")
    if out.exists() and any(out.iterdir()):
        raise SystemExit(f"refusing to overwrite non-empty output dir: {out}")
    return out


def _resolve_scratch(scratch):
    scratch = pathlib.Path(scratch).expanduser().resolve()
    if not _under(scratch, APPROVED_ROOT):
        raise SystemExit(f"--scratch must resolve under {APPROVED_ROOT}: {scratch}")
    if _under(scratch, ROOT):
        raise SystemExit(f"--scratch must stay outside the repository: {scratch}")
    return scratch


def _write_matrix(output, records, title):
    (output / "matrix.json").write_text(
        json.dumps(records, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    counts = {}
    for record in records:
        counts[record["status"]] = counts.get(record["status"], 0) + 1
    lines = [f"# {title}", "",
             "Direct real-LE IPC persistence matrix. `effect` and `gui` are "
             "`unverified` by construction: this runner never drives the "
             "product GUI or observes input behavior.",
             "",
             "`persistence=failed` is a verification-contract failure (the "
             "baseline / ack / readback / reopen / restart identity chain did "
             "not hold), not proof that the underlying store lost the setting.",
             "",
             f"- total rows: {len(records)}",
             f"- status counts: " + ", ".join(
                 f"{key}={counts[key]}" for key in sorted(counts)), "",
             "| id | section | key | codec | candidates | persistence | effect "
             "| gui | failed_phase | note |",
             "|---|---|---|---|---|---|---|---|---|---|"]
    for record in records:
        candidates = ", ".join(record.get("candidates") or []) or "-"
        note = record.get("error") or record.get("skip_reason") or ""
        note = note.replace("|", "\\|").replace("\n", " ")
        cells = [record.get("id", ""), record.get("section", ""),
                 record.get("key", ""), str(record.get("codec", "")),
                 candidates, record.get("persistence", ""),
                 record.get("effect", ""), record.get("gui", ""),
                 record.get("failed_phase", "") or "", note]
        lines.append("| " + " | ".join(
            str(cell).replace("|", "\\|") for cell in cells) + " |")
    (output / "MATRIX.md").write_text("\n".join(lines) + "\n", encoding="utf-8")


def _skipped_record(row, reason):
    return {
        "id": row.get("id"), "section": row.get("section"),
        "key": row.get("key"), "codec": row.get("codec"),
        "candidates": list(row.get("candidates") or []),
        "status": "skipped", "persistence": "unverified",
        "effect": "unverified", "gui": "unverified",
        "skip_reason": reason,
    }


def _probed_record(row, result):
    record = {
        "id": row.get("id"), "section": row.get("section"),
        "key": row.get("key"), "codec": row.get("codec"),
        "candidates": list(row.get("candidates") or []),
    }
    record.update(result)
    if (record.get("persistence") == "unverified"
            and record.get("observation", {}).get("unchanged")):
        record["status"] = "skipped"
        record["skip_reason"] = "baseline already equals every candidate"
    else:
        record["status"] = "probed"
    return record


def _run_one(module_backend, args, row, case_dir):
    store = case_dir / "store"
    store.mkdir(mode=0o700)
    backend = module_backend(args.worker_binary, store, case_dir,
                             le_library=args.le_library)
    try:
        backend.start()
        result = run_case(backend, row, row.get("candidates") or [])
    except Exception as exc:
        result = {"persistence": "failed", "effect": "unverified",
                  "gui": "unverified", "failed_phase": "start",
                  "error": f"{type(exc).__name__}: {exc}"}
    finally:
        try:
            backend.close()
        except Exception as exc:
            shutdown = f"{type(exc).__name__}: {exc}"
            if result.get("persistence") != "failed" or not result.get("error"):
                result.update({"persistence": "failed",
                               "failed_phase": result.get("failed_phase") or "shutdown",
                               "effect": result.get("effect", "unverified"),
                               "gui": result.get("gui", "unverified"),
                               "error": shutdown})
            else:
                result["shutdown_error"] = shutdown
    result["worker_pids"] = list(getattr(backend, "pids", []))
    result["worker_lifecycle"] = [dict(entry) for entry in
                                  getattr(backend, "lifecycle", [])]
    return backend, result


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--schema", required=True, type=pathlib.Path,
                        help="external normalized schema JSON")
    parser.add_argument("--output-dir", required=True, type=pathlib.Path)
    parser.add_argument("--output-root", default=str(APPROVED_ROOT),
                        help="narrow the approved output root (descendant only)")
    parser.add_argument("--worker-binary", required=True, type=pathlib.Path)
    parser.add_argument("--le-library", default=DEFAULT_LE,
                        help="32bit LE shared object used by the worker")
    parser.add_argument("--scratch", default=str(APPROVED_ROOT / "scratch"),
                        help="writable scratch under the approved root")
    parser.add_argument("--isolated", action="store_true",
                        help="acknowledge the isolated, product-read-only, "
                             "no-real-home container this runner expects")
    parser.add_argument("--limit", type=int, default=0,
                        help="probe at most N probeable cases (0 = all)")
    args = parser.parse_args(argv)

    if not args.isolated:
        raise SystemExit("--isolated is required: this runner must run inside "
                         "the isolated, product-read-only container")
    if os.getuid() != 1000:
        raise SystemExit("isolated worker peer checks require UID 1000")

    schema = json.loads(args.schema.expanduser().resolve().read_text(encoding="utf-8"))
    rows = plan_cases(schema["items"])

    output = _resolve_output(args.output_dir, args.output_root)
    scratch_root = _resolve_scratch(args.scratch)
    (output / "raw").mkdir(parents=True)
    # Every invocation gets its own run tree; a repeated run can never pick up
    # or reuse a previous case store or modify an unrelated directory.
    run_dir = scratch_root / "runs" / (
        f"{time.strftime('%Y%m%dT%H%M%S')}-{os.getpid()}-{uuid.uuid4().hex[:8]}")
    run_dir.mkdir(parents=True)

    records = []
    probed = 0
    for row in rows:
        if not row.get("probeable"):
            records.append(_skipped_record(row, row.get("skip_reason") or "not probeable"))
            continue
        reason = DEFERRED_SECTIONS.get(row.get("section"))
        if reason:
            records.append(_skipped_record(row, reason))
            continue
        if args.limit and probed >= args.limit:
            records.append(_skipped_record(row, "not selected by --limit"))
            continue
        probed += 1
        label = f"{probed:03d}-{_sanitize(row.get('id')) or 'case'}"
        case_dir = run_dir / "cases" / label
        case_dir.mkdir(parents=True, mode=0o700)
        backend, result = _run_one(WorkerBackend, args, row, case_dir)
        if getattr(backend, "log_path", None) and backend.log_path.exists():
            shutil.copyfile(backend.log_path, output / "raw" / f"{label}.log")
        if getattr(backend, "lifecycle_path", None) and backend.lifecycle_path.exists():
            shutil.copyfile(backend.lifecycle_path,
                            output / "raw" / f"{label}.lifecycle.jsonl")
        record = _probed_record(row, result)
        records.append(record)
        (output / "cases").mkdir(exist_ok=True)
        (output / "cases" / f"{label}.json").write_text(
            json.dumps(record, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        _write_matrix(output, records, args.output_dir)
        print(f"[{len(records)}/{len(rows)}] {row.get('id')}: "
              f"{record['status']} persistence={record.get('persistence')} "
              f"phase={record.get('failed_phase') or '-'}", flush=True)

    _write_matrix(output, records, args.output_dir)
    counts = {}
    for record in records:
        counts[record["status"]] = counts.get(record["status"], 0) + 1
    summary = {"total": len(records), "probeable": probed,
               "status_counts": counts, "run_dir": str(run_dir),
               "schema_source_sha256": schema.get("source_sha256")}
    (output / "summary.json").write_text(
        json.dumps(summary, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(summary, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
