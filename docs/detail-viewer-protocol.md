# Detail viewer stdin protocol (schema version 1)

The optional `atok-detail-viewer` is a separate-process helper. The experimental
Fcitx bridge connects it to the worker's readonly homonym and electronic-dictionary exports when the
persisted addon option `ShowExampleWindow` is enabled and the installed helper
passes executable/parent-directory safety checks. This option defaults to false.
The explicit `ATOK_FCITX_DETAIL_HELPER` override remains an independent development
opt-in; normal installed use needs no environment edit. Electronic-dictionary
retrieval is connected through the narrow readonly worker request; links and unsupported CONTENTS behavior remain explicitly deferred.
Send UTF-8 JSON over stdin in frames consisting of
an unsigned 32-bit big-endian byte length followed by exactly that many bytes.
The length must be 1..262144. Frames may be fragmented or coalesced. A malformed,
oversize, or invalid-UTF-8/JSON message hides the window; EOF hides it and exits.
The helper never displays content before it receives a valid `display` message.

`display` schema (unknown fields are ignored):

```json
{"version":1,"action":"display","token":"opaque-request-token",
 "identity":{"session":1,"contextGeneration":3,"compositionGeneration":8,
              "ordinal":2,"dictionaryId":"homonym"},
 "format":"plain","kind":"同音語情報","heading":"候補見出し",
 "dictionaries":[{"id":"homonym","name":"同音語情報","body":"plain body",
   "sections":[{"heading":"同音語見出し","body":"plain entry"}]}]}
```

Identity integer fields are JSON integers: session and ordinal are 1..2^32-1;
generations are 0..2^53-1. The JSON numeric limit is deliberate: values beyond
2^53-1 cannot be represented exactly by Qt's double-backed JSON number type and
are rejected. `token` is a
nonempty opaque string. `format` is required and is either `plain` or `atok`.
`plain` body is rendered as literal preformatted text; it must never be parsed
as ATOK markup. `atok` body is the raw ATOK-markup `body` passed to the strict
markup renderer; there is no separate `markup` field. Dictionary
array length is 1..11, `name` <=256 UTF-16 units, and body <=262144 UTF-8 bytes.
Each dictionary may specify an optional `format` (`plain` or `atok`); omitted
values inherit the message-level format. The selected dictionary can be changed
using passive tabs in the viewer. The `next` action carries the complete current
display identity and advances one tab only when it exactly matches the currently
visible display. A stale or mismatched `next` is a successful no-op and cannot
reopen a closed window. No link opens externally
or as a dictionary navigation in this initial helper.

An optional `sections` array is accepted only on the homonym dictionary
(`id` = `homonym`) whose effective format is `plain`; other ids or formats with
`sections` are rejected. When present, it is a nonempty array of 1..9 objects,
each with a nonempty `heading` and `body`. A heading is at most 1024 UTF-16 units
and 4096 UTF-8 bytes; a body is at most 32768 UTF-16 units and 131072 UTF-8
bytes. The combined UTF-8 size of all section headings and bodies is at most
262144 bytes, and the whole frame remains limited to 262144 bytes. Headings and
bodies are literal plain text with no HTML or ATOK-markup interpretation; the
viewer renders each heading bold, separates the sections, and scrolls them
within the single `同音語情報` tab. Without `sections`, the homonym dictionary
falls back to its single `body` as one plain block, which keeps legacy
body-only messages displayable. In the grouped form, that `body` still carries
the selected entry's body as a compatibility fallback for clients that ignore
`sections`.

Hide schema is `{"version":1,"action":"hide","identity":{...}}`; it carries
the complete identity shape but uses `ordinal: 0` as the invalidation sentinel.
`session: 0` is also valid for a global hide before a live session exists. These
sentinels are accepted only for hide; display requires nonzero session and ordinal.
`compositionGeneration` is a sender-global monotonic generation, including
across session/context changes. Hide at generation G is a tombstone: every
display at generation <=G is rejected, so delayed show messages cannot reopen
a hidden popup. A display must advance the last seen generation. Malformed
frames/schema and invalid markup hide stale content and terminate without
attempting stream resynchronization. EOF after complete frames hides and exits
successfully; partial-frame EOF is an error. A regular old display/hide is ignored
without dismissing newer content or terminating the reader. The bridge validates
the executable and parent directories, uses bounded nonblocking writes, and closes
the channel on feature failure; helper failure does not stop normal input. No
automatic reconnection or helper restart is implemented.

The ATOK renderer recognizes `EXT01`, `EXT02`, `I1`, `I2`, `KWIC`, `URL`, `A`
and a small HTML subset (`br`, `p`, `b`, `strong`, `i`, `em`, `ul`, `ol`, `li`),
with no arbitrary attributes. Indentation/headings map to constrained Qt rich
text styles. Unknown, mismatched, malformed, or excessive-nesting tags are
marked visibly as unsupported while surrounding text is preserved; unsupported
markup is never emitted as active HTML. Only HTTP(S) `URL` and relative
dictionary `A` targets are retained as opaque link records, not active hrefs.

## Build and current scope

Build with `-DATOK_BUILD_DETAIL_VIEWER=ON` (default OFF). Qt6 Widgets is required
only for this helper and its tests; the Fcitx module itself does not link Qt.
The helper also builds when `BUILD_TESTING=OFF`. The development Dockerfile is
`tools/docker/Dockerfile.detail`, with Japanese fonts for isolated rendering tests.
`stage_runtime.py --detail-viewer PATH` includes the helper under `${libdir}/atokx3`;
the system bundle can autodetect it in a selected build tree. Installer ownership,
hash/inode checks and user-store preservation apply to this file too. Qt runtime
preflight is a read-only check, not package installation. The native addon option
enables/disables the feature while input is idle, without persistent environment
edits. See [desktop checks](detail-window-desktop-test.md) for the manual gate.

The bridge exports all entries in the selected homonym group as literal plain-text sections (1..9, LE cache order) in a single `同音語情報` tab. The limit of 9 is the adapter's local array capacity, not a product limit, and the group contains the cached nonempty members rather than every conversion candidate. The viewer renders section headings bold with the exact limits above; body-only legacy details remain a single plain block. Any available electronic-dictionary bodies remain restricted ATOK markup in passive tabs. Unmodified
End cycles those tabs only while the focused candidate UI is active; it is consumed
locally and is never injected into the worker or application. Modified End and End
outside candidate conversion retain normal key behavior. Existing candidate comments are retained. Offscreen/headless
tests do not establish native Wayland placement or real-desktop focus preservation.

## Visible-window lifetime

Request invalidation is distinct from closing the displayed window. Once a valid
detail has been displayed, candidate movement cancels obsolete fetches but retains
the visible heading/body until a valid replacement arrives. An empty (`kind=0`)
result does not hide or overwrite that content. Before the first successful detail,
an empty result never opens a window. Candidate closure, commit/cancellation,
focus loss and context/reset/feature shutdown end this lifetime. Stale replies
cannot overwrite the retained body or reopen a closed window; the generation and
tombstone rules remain unchanged. Protocol/helper failures still fail closed.
