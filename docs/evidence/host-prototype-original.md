# Local C adapter prototype

`atok_adapter.c`/`.h` isolate the ATOK X3 BasicAux adapter from diagnostic
logging and engine instrumentation. The existing **32bit** LE probe is the
local host executable; this is not yet a separate worker, IPC service or IME.
Product binaries are unchanged.

## Implemented

- One caller-owned object per input session, with separate focus, visibility,
  current page/ordinal and reconstructed UTF16 preedit.
- Owned copies of candidate/preedit text, valid after LE instruction memory is
  deleted. Page replacement is transactional on validation/allocation failure.
- Validated BasicAux show/hide/page/current messages for the tested X3 layout.
- Minimal identity and selection/page-navigation event builders using public
  IIIMF structures. Selection requires focus, show, cached page and valid bounds.
- Synchronous callbacks for **actual LE commit** and unconsumed keys. No commit
  is generated from a candidate string. Callback operands are borrowed and must
  be copied by any asynchronous consumer before returning.

Initialize with `atok_adapter_init`, set focus **before** the corresponding LE
focus call, feed instructions through `atok_adapter_instruction`, and destroy
after the LE session is finished. Requests contain self-referential pointers:
build in their final location, do not copy/move them, and keep them alive through
synchronous `if_SendEvent`.

Return -1 means malformed/unsupported data or allocation failure; the host must
not silently continue using a stale visible page. The diagnostic host fails the
test immediately. Opcode/message 0 means unrelated, **not** that all required
LE callback responses have been supplied; those still belong to the host.

## Build and checks (workspace root)

```sh
sh investigation/host/test_adapter.sh
sh investigation/probe/build_probe.sh
python3 investigation/probe/check_selection.py
python3 investigation/probe/check_aux_handshake.py
python3 investigation/probe/check_repeated_selection.py
python3 investigation/probe/check_two_sessions.py
```

The unit test runs as a 32bit binary and as a native ASan/UBSan binary. Sanitizers
cover the pure adapter only, not proprietary ATOK code. Existing real-LE tests
run offline in the established container with fresh disposable user data.

`convert-two` holds different uncommitted compositions in two actual input
sessions on the same desktop, switches focus, restores each composition and
verifies commits on the correct session. BasicAux desktop ownership is
**explicitly re-registered** at handoff. This proves that particular sequence,
not arbitrary separate AUX-owner/input-session routing or concurrency.

## Limits

- No IPC, IBus/Fcitx5 connection, concurrent dispatch or standalone worker yet.
- Single-threaded harness registry has 16 slots, released on session destruction;
  the adapter itself has no global registry or locks.
- Exact tested page format: 43 integers/19 strings, up to nine candidates. Only
  candidate text is retained, not comments, feedback/attributes or suffix data.
- Text capped at 32768 UTF16 units, total candidates at 65535; alternate formats
  are rejected rather than guessed. UTF16 content itself is not normalized.
- Not an untrusted-wire parser: callers must supply valid local ABI objects.
  A future IPC layer needs its own framing, length checks and ownership rules.
- Reset semantics remain unresolved (`ResetSC` is a no-op). Hide/focus loss is
  not composition reset; a commit does not itself imply a hide notification.
- Non-strict probe options retain historical experimental paths, but those are
  not part of the adapter API. Use `--aux-identity --aux-visible-only` for it.
- Shutdown/crashes and long-running resource behavior remain deferred.
