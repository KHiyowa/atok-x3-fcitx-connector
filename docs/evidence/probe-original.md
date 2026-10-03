# ATOK LE diagnostic probe

Run from the workspace root:

```sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/run_probe.py convert-basic
```

Requires existing GCC multilib support, Docker, and a locally available
`python:3.11-slim` image. Nothing is installed or downloaded. Base server
libraries are copied into `runtime/`, with up2 core/de overlaid; original
product files remain unchanged.

The disposable container is offline, unprivileged, and read-only except for
temporary `/tmp` and ATOK user-data storage. By default each invocation starts
with fresh user data. `--store NAME` instead uses only `stores/NAME/` in this
probe directory. Full output is written to `<mode>.log`, or `<tag>.log` with
`--tag NAME` (replaced on rerun). Docker `--init` keeps the probe out of namespace
PID 1 so deliberate SIGKILL tests actually terminate it.

Modes: `lazy`, `now`, `open`, `close`, `desktop`, `session`, `convert-basic`,
`convert`, `convert-select`, `convert-cycle`.

- `lazy`: load and query ABI, currently exits 0.
- `now`: eager symbol resolution, currently exits 3 (unresolved AUX symbol).
- Other modes: IF initialization onward; currently exit 139 in the LE's
  process-exit cleanup by default, **even when conversion succeeds**.
- `convert-basic`: `nihongo`, Space, Enter; commits `日本語`.
- `convert`: two Spaces, Enter; returns standard candidates and commits `にほんご`.
- `convert-select`: two Spaces, Up, Enter; arrow selection is unresolved.
- `convert-cycle`: three Spaces, Enter; lookup cursor changes but commit does
  not match it. This is an unresolved compatibility problem, not a passing test.

## Selection, shutdown and persistence experiments

```sh
python3 investigation/probe/run_probe.py convert --keys SPACE,SPACE,SPACE,ENTER --trace-engine --exit-style quick --tag selection-test
python3 investigation/probe/run_probe.py convert-basic --trace-loader --exit-style normal --tag shutdown-failure
python3 investigation/probe/run_probe.py convert-basic --guard-dlclose --exit-style normal --tag shutdown-guard
python3 investigation/probe/run_probe.py convert --keys SPACE,SPACE,ENTER --exit-style quick --store my-test --tag learn-first
python3 investigation/probe/run_probe.py convert --keys SPACE,ENTER --exit-style quick --store my-test --tag learn-restart
```

- `--keys` replaces the keys after romaji input. Tokens: `SPACE`, `ENTER`,
  `UP`, `DOWN`, `UPCHAR`, `UPSYM`, `DOWNSYM`, single digits, `RESET`.
  `UPSYM`/`DOWNSYM` send X11 keysyms in keyChar. `--word` changes lowercase
  romaji input (default `nihongo`). Selection consistency remains unresolved.
- `--exit-style normal` calls CloseIF and then returns normally.
  `quick` also calls CloseIF, then `_Exit(0)`, skipping ELF/C++ destructors.
  This is an experimental isolated-worker shutdown, not proof of full cleanup.
- `--trace-engine` logs selected LE C++ methods via ELF interposition;
  packet/object offsets are disassembly-derived diagnostic details, not an ABI.
- `--trace-loader` counts observed public dlopen/dlclose calls.
  `--guard-dlclose` experimentally rejects exhausted tracked handles and NULL
  with -1. It is not a general-purpose reference-counting loader or a shipped fix.
- `--abort-at commit-callback|after-keys|after-desktop-close` deliberately sends
  SIGKILL at that checkpoint; use a **separate new test store**. Exit 137 is
  expected. These tests do not interrupt an in-progress disk write.
- Existing test stores are not reset; learning changes subsequent results.
  Do not use these options on real user dictionaries. Store contents are local
  diagnostic artifacts; `persistence-results.json` records per-run hashes and
  outcomes of the documented tests, including an invalid early PID-1 kill test.

## Active lookup selection (follow-up)

The earlier `nihongo` cursor/commit mismatch is **not evidence that ordinary
GUI ATOK selection is broken**. Candidate data can be cached without a visible
candidate window. Minimal BasicAux identity registration reveals that `nihongo`
receives a page-data message but no lookup-show message; `kanji` does receive
show and supports consistent selection. See the latest report section.

```sh
python3 investigation/probe/run_probe.py convert --word kanji --keys SPACE,SPACE,3 --exit-style quick --tag kanji-digit
python3 investigation/probe/run_probe.py convert --word kanji --keys SPACE,SPACE,AUXSELECT10,ENTER --aux-identity --aux-visible-only --exit-style quick --tag aux-page2
python3 investigation/probe/check_selection.py
python3 investigation/probe/check_repeated_selection.py
```

- `AUXSELECT<N>` selects a 1-based **global** ordinal without committing;
  `AUXCOMMIT<N>` selects and commits. Both use `IM_EventAuxSet` through SendEvent,
  not a direct core call. The ATOK integer payload is disassembly-derived.
  Out-of-range selections are rejected. No source GUI library is loaded.
- `--aux-identity` sends a minimal GenericAux identity message registering
  BasicAux on the diagnostic session. This is not the full GUI negotiation.
- `--aux-visible-only` (requires identity) rejects selection until the BasicAux
  lookup-show message arrives, and again after hide. Page-data messages only
  update the candidate cache. AUX page/current/visibility messages are logged.
- `--lookup-bridge` and `--select-ex` are **negative diagnostic experiments**:
  OR-ing the cached standard-lookup flag into IsShowing, or remapping selection
  0x336 to 0x338, did not solve the `nihongo` mismatch. Neither is a proposed fix.
- `check_selection.py` runs 24 fresh-data cases without either intervention or
  engine tracing, including numeric selection, Up with X11 keysym, selection
  across pages, repeated selection, select-and-commit, stale/out-of-range
  rejection, cache-only `nihongo`, cancellation, focus restoration, navigation,
  page wrap and the observed ResetSC no-op. It replaces `regression-*.log`.
  The visibility cache is single-session diagnostic state, not a multiclient UI.
- `AUXNEXT`/`AUXPREV` send actions 4/5; `AUXPAGEDOWN`/`AUXPAGEUP` send 6/7.
  These operate only on visible lookups when `--aux-visible-only` is enabled.
  Raw `PAGEUP`/`PAGEDOWN` keys do **not** perform candidate paging in the tested
  style; use the explicit AUX events for this diagnostic adapter.
- `ESC` cancels composition in the tested style. `BACKSPACE`, `PAGEUP`,
  `PAGEDOWN` send their X11 keysyms. `TYPE:hashi` inputs more romaji in the same
  session; `UNFOCUS`/`FOCUS` call the supplied focus methods.
- **ResetSC is a no-op in this LE.** `RESET` records this behavior; do not treat
  NULL as proof that composition or the candidate list was cleared. The host
  must not hide UI locally and then leave the engine composition alive.
- `check_repeated_selection.py` checks 20 conversions in one session against
  the current AUX candidate page, allowing candidate order to change through
  learning. It replaces `regression-repeat20.log`. This is not a long-running
  stability or concurrency test.

## AUX handshake subsets and order

```sh
python3 investigation/probe/check_aux_handshake.py
python3 investigation/probe/run_probe.py convert --word kanji --keys SPACE,SPACE,AUXPAGEDOWN,1 --aux-handshake list,basic,negotiate1 --aux-visible-only --trace-engine --exit-style quick --tag my-handshake
```

`--aux-handshake` accepts ordered, comma-separated steps:

- `basic`: GenericAux SetValues `[5,0,1,0,1]`, registering BasicAux on this
  session. Equivalent to `--aux-identity`, sufficient for tested lookup actions.
- `generic`: same identity, but AUX slot 0. Not a substitute for BasicAux.
- `list`: GenericAux SetValues `[7,2,2,0,2,0x11006,0x11006]` plus two UTF16
  domain strings (GenericAux, BasicAux). A **two-entry** list, not the full GUI
  auxiliary catalog. It sets domain/version metadata but does not register.
- `negotiate0`/`negotiate1`: GenericAux GetValues request
  `[7,0,0xff200000,42,0,0x11006,flag]`, with flag 0/1 and no strings. The reply
  includes `[7,2,0xff300000,42,0,0x11006,1]` plus host/user strings. It updates
  only AUX slots already registered on the requesting session.

The 14-case handshake checker verifies lookup-page selection and metadata
setter traces. A reply received **before identity** does not mean the later
registered AUX was negotiated. For the tested single-session lookup feature,
only BasicAux identity is required; to retain negotiation metadata, send it
after identity. The meanings of feature bits and full GUI compatibility remain
unverified. The tests run after focus/TriggerOn and before typing; they do not
establish arbitrary late-attachment behavior. Logs: `regression-handshake-*.log`.

## C adapter prototype

The probe now links `investigation/host/atok_adapter.c`. Strict AUX requests
(`--aux-visible-only`) and commit/key output go through that module. Candidate
and preedit text is copied into caller-owned, per-session state rather than
depending on LE instruction memory or one global lookup cache.

```sh
sh investigation/host/test_adapter.sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/check_two_sessions.py
```

The added `convert-two` scenario keeps uncommitted `kanji`/`hashi` compositions
in two actual LE input sessions and switches focus, explicitly handing BasicAux
ownership over on the shared desktop. It verifies session A commits `幹事` and
B commits `箸`, with independent cached pages/preedits. This is a synchronous
prototype, not proof of arbitrary AUX-owner routing, concurrency or a complete
IME. See `investigation/host/README.md` for API/lifetime rules and limitations.

This is not a production host: remote listeners, value storage, exhaustive
callback replies, cache teardown, and robust crash
handling are not implemented. The crash handler is best-effort diagnostics.
See `../REPORT.md` for observations and next investigation priorities.
