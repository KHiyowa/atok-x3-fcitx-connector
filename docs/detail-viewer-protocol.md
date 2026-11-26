# Detail viewer stdin protocol (schema version 1)

The optional `atok-detail-viewer` is a separate-process helper. The Fcitx bridge
connects it to the worker's readonly homonym and electronic-dictionary exports when
the ATOK PropertyAux settings `[入力・変換] 同音語用例の表示` and
`同音語用例の遅延表示` select manual or automatic display, and the installed helper
passes executable/parent-directory safety checks. The former Fcitx addon option
`ShowExampleWindow` is removed and old saved values are ignored. The explicit
`ATOK_FCITX_DETAIL_HELPER` override selects the helper executable only; it cannot
bypass ATOK's disabled setting. Electronic-dictionary retrieval is connected
through the narrow worker requests. Explicit dictionary
navigation and external links are described below. External file/network
resource loading remains prohibited; dictionary-owned bytes may be supplied
explicitly with an entry as described below.
Send UTF-8 JSON over stdin in frames consisting of
an unsigned 32-bit big-endian byte length followed by exactly that many bytes.
The length must be 1..262144. Frames may be fragmented or coalesced. A malformed,
oversize, or invalid-UTF-8/JSON message hides the window; EOF hides it and exits.
The helper never displays content before it receives a valid `display` message.

## ATOK window-action integration (2026-10-30)

The addon no longer intercepts a fixed End shortcut. It forwards keys to ATOK
and applies verified user-KEY SHOW/PAGE/HIDE notifications after successful DONE
(worker snapshot schema 3; see `ipc-v1.md`). Internal dictionary acquisition must
not open, advance, or close the helper as a side effect.

SHOW acquires the current content. If the worker supplies a safely mapped
`electronic:N` preference present in the returned entries, the addon uses it in
the display identity so the existing viewer selects that dictionary initially.
Subsequent `next` messages retain that same display identity. PAGE sends one local
`next`, cycling only through homonym and dictionary tabs with wraparound; the
explanation tab is excluded. It does not cause another LE page request. HIDE clears
`scope:"detail"`, preserving independently displayed explanation content.
Explanation acquisition itself remains driven by its existing notifications.
No cross-conversion/session/restart last-used persistence is added.

The bridge sends a scoped `select` control with the current display identity to
select the explanation tab or a homonym/dictionary tab on notification. A
mismatched identity or unavailable target is a no-op; selection does not create
content or alter the display identity. Dictionary SHOW without an available ID
keeps the selected dictionary if possible, otherwise selects the first available
dictionary. The addon and helper must be updated together: older helpers do not
support `select`. A key press alone does not trigger selection when ATOK sends no
relevant notification; in particular an already-live homonym may not emit a new
SHOW on End after displaying an explanation.

## Audio transfer and explicit playback (2026-10-24 implementation)

MP3/WAV data uses separate `audio-chunk` messages before the matching `display`;
the ordinary 262144-byte frame limit and image limits do not change. Each chunk
carries `version:1`, `action:"audio-chunk"`, the complete display `identity` and
`token`, and the entry's `dictionaryId`, resource `key`, numeric `format` (16=WAV,
17=MP3), `total`, `offset`, and strict base64 `data`. Chunks contain 1..65536 raw
bytes, start at offset 0, and are contiguous. One resource is at most 4194304
bytes and all reserved audio for a transaction is at most 8MiB. The corresponding
entry declares a type-3 resource with the same key/format and empty inline data.
Partial, duplicate, mismatched, stale or undeclared chunks are not playable.
For a dictionary navigation result, chunks additionally carry the pending
`requestToken` and the source navigation identity/token. Only that pending
request may attach audio at the current display generation; the outer
`dictionaryId` names the resolved entry. Navigation chunks are not reusable by a
later click or a candidate display.

Receiving chunks or displaying a SOUND tag never starts playback. Only a click
on a validated renderer-generated `atok-sound:<index>` anchor starts the separate
`/usr/bin/ffplay` process, with validated bytes on stdin and fixed MP3/WAV options.
No resource URL, dictionary text or shell command is passed to the player.
Only one playback runs; replacement playback, a new displayed candidate, tab
change, hide, close or EOF stops it. `stop-audio` with the current display identity
stops playback without hiding retained dictionary text, including on candidate
movement before a replacement body is available.

`display` schema (unknown fields are ignored). The current Fcitx bridge marks
ordinary homonym/electronic-dictionary snapshots with `scope:"detail"`; legacy
clients may omit scope. Scoped detail updates replace only the detail snapshot,
including all of its tabs, while preserving the explanation and its selection.

```json
{"version":1,"action":"display","token":"opaque-request-token",
 "identity":{"session":1,"contextGeneration":3,"compositionGeneration":8,
              "ordinal":2,"dictionaryId":"homonym"},
  "scope":"detail","format":"plain","kind":"同音語情報","heading":"候補見出し",
 "dictionaries":[{"id":"homonym","name":"同音語情報","body":"plain body",
   "sections":[{"heading":"同音語見出し","body":"plain entry"}]}]}
```

Identity integer fields are JSON integers: session and candidate ordinal are 1..2^32-1;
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
reopen a closed window. Both the OS window title and the visible kind heading
follow the selected tab's full name, independently of compact tab elision.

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

## Proofreading explanation pane

The explanation is an independent `explain` scope in the same viewer process and
window used for homonym/electronic-dictionary details. Every display and hide
frame carries `scope:"detail"` or `scope:"explain"`; each scope has its own
display generation and hide tombstone. Updating, hiding, or failing either scope
must not clear the other scope. Explanation remains independent of the
PropertyAux homonym-detail display setting; it is populated only by the LE's
observed `0x87100001..03` events and the correlated read-only IPC query 25/113.

An explanation display uses `scope:"explain"`, `targetKind:"explain"`, `dictionaryId:"explain"`,
and `ordinal:0`. Its message and only dictionary entry use `format:"explain"`;
the entry has a bounded `lines` array (1..16) of `{type,text,spans}`. Types 2,
0, 3, and 4 render respectively as a bold heading, body, indented example, and
smaller note. `spans` is exactly `text`'s UTF-16 unit length and contains only
`0`/`1`; each contiguous `1` range is underlined after HTML escaping. A range
may not split a surrogate pair. The body is a plain-text compatibility join;
resources, markup, navigation, external URLs, audio and tab cycling are not
accepted or generated for this scope. Frames retain the ordinary 262144-byte
bound; oversized output is dropped whole, never truncated. A normal `hide`
with the same explain identity installs the usual generation tombstone.

Hide schema is `{"version":1,"action":"hide","identity":{...}}`; it carries
the complete identity shape but uses `ordinal: 0` as the invalidation sentinel.
`session: 0` is also valid for a global hide before a live session exists. This
global session sentinel is accepted only for hide; ordinary candidate display requires nonzero session and ordinal. A display identity may instead include `targetKind:"span"` with ordinal 0 for the current-span electronic-dictionary view; omitted `targetKind` is the legacy candidate identity. Other target kinds and span identities with nonzero ordinal are rejected. Span content is electronic-dictionary-only and does not represent a homonym candidate. `next` must match the target kind as well as the other identity fields. Internal dictionary navigation is unavailable for span identities; ordinal 0 is not forwarded to the candidate search operation.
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

The ATOK renderer recognizes `CONTENTS`, `EXT00`–`EXTFF` (hexadecimal indices),
`I1`–`I3`, `KWIC`, `URL`, `A`, `IMG`, `SOUND`, `HR`, `TABLE`, `TR`, and `TD`,
plus a small HTML subset (`br`, `p`, `b`, `strong`, `i`, `em`, `ul`, `ol`, `li`).
It does not assign visual meanings to EXT numbers or dictionary names. EXT,
BASE, and indent definitions come from the dictionary itself. Supported
validated properties include colors, font family/size/weight/style,
underline, and super/subscript. Native EXT opens OR the style index; closing
an EXT resets it to BASE rather than restoring an outer HTML style.
Internal `A` references retain literal ASCII spaces, including trailing spaces,
as dictionary search text. External `URL` references still reject ASCII spaces.
Control characters and internal URL/path delimiters remain rejected; unknown
link attributes remain visibly unsupported.
Definitions may end with either `>` or `/>`. Known empty property values retain
BASE inheritance; unknown properties still produce diagnostics. BASE sizes
without `pt` use pixels. EXT keeps BASE's unit flag: with a point-sized BASE,
even a bare/`px` EXT override stays in points; explicit `pt` selects points.
Otherwise bare/`px` EXT sizes use pixels. Numeric
font weights are bounded to 1..1000 and font sizes to 1..256. Super/subscript
definitions halve an available BASE size once.

Native indent values are DLU, multiplied by eight pixels in this X11 product.
Missing definitions use 32/64/96-pixel defaults for I1/I2/I3. Active overlapping
levels use zero margin, not additive margins. Table cells have local style
contexts and recursively support markup, links, images, and nested tables.
Native table backgrounds and borders are accepted; unrelated HTML attributes
such as `colspan`, `rowspan`, `width`, and `align` are not forwarded.

KWIC displays its original body without invented bold styling. If `subst`
exists, copying a complete KWIC region substitutes that literal text; duplicate
visible words retain distinct regions. Partial selections remain literal.
Temporary boundary markers never appear in displayed/copied text, and cannot
collide with user-authored text. Plain homonym bodies are not parsed as markup.

Unknown, mismatched, malformed, or excessive-nesting markup remains visibly
marked as unsupported during debugging; surrounding text is preserved. This
diagnostic is not silently suppressed. Only HTTP(S) `URL` and dictionary `A`
targets become opaque link records, never original active hrefs. Balanced
`CONTENTS` blocks delimit records, including within a table cell.

### Dictionary-owned resources

An ATOK entry may have an optional `resources` array. Each object contains
integer `type`, `key`, and `format`, string `text`, and canonical-base64 string
`data`. The type/key namespaces and empty-miss meaning are the same as worker
schema2, documented in `ipc-v1.md`. Styles have empty `data`; binary resources
have empty `text`. Duplicate keys, malformed encodings, invalid type/format
combinations, and resource budget violations are rejected. Neither a path nor
a resource URL is accepted. Initial display and navigation results use the
same entry-local representation.

IMG numeric source/variant references resolve only against supplied resources.
GIF/JPEG bytes are decoded in memory after dimension and allocation checks,
then exposed through per-render opaque `atok-image:` handles. All other
resource URLs, including file, HTTP(S), and data URLs, remain blocked. Handles,
decoded image caches, and KWIC regions are bound to the current tab/revision;
switching/replacing content cannot reuse a stale image handle.
Only exact `fold="false"` keeps an image inline; other/absent fold values place
it in a standalone block. Informational IMG `type` never overrides the supplied
resource format or byte validation. Exact `turn` and `color` values (`true` or
`false`) are accepted and the supplied source image is rendered as-is for the
horizontal layout; rotation and vertical writing layout are not implemented.
Other spellings remain visibly unsupported.
`copycontrol="true"` retains image display but excludes the image from copy/
drag MIME extraction while keeping text selection and surrounding text.
Rendering never changes the clipboard. Unknown copy-control values remain
conservatively restricted and visibly diagnosed.

### Selection copy menu (2026-11-25)

The viewer window and the dictionary browser keep `Qt::NoFocus` and
`WindowDoesNotAcceptFocus`. A right-click on an existing text selection shows a
small menu-shaped child widget inside the viewer with an explicit `コピー`
item. It is an ordinary child widget, not a `QMenu` and not a `Qt::Popup`
window; showing it does not change focus or activation, and the default
QTextBrowser context menu is never created. The right-click keeps the current
selection, and right-clicking a link never navigates. Without a selection the
item stays hidden.

The item calls only `QTextBrowser::copy()`, so KWIC `subst` replacement,
`copycontrol` image exclusion and opaque-handle stripping continue through the
existing safe MIME extraction. Pressing elsewhere in the window, changing tabs,
resizing, a `hide` update or closing the window removes the item. Copying does
not hide the viewer and does not change the selection.

SOUND renders a non-autoplay audio indicator for supplied MP3 (format 17,
including bounded ID3v2-prefixed payloads) and RIFF/WAVE (format 16) resources.
Playback starts only after an explicit click, through the separate
`/usr/bin/ffplay` process described above. Missing/unsupported resources retain their
`subst` text and a visible diagnostic. Unproven image transformations and
unsupported binary formats are not treated as fully implemented merely because
the tag name is recognized. The bridge preserves body/style text and omits
binary attachments when needed to stay within the existing frame bound.

## Explicit link actions (version 1)

The bridge's anonymous socket is duplex: the helper receives the usual frames
on stdin and sends reverse frames on that same socket, not on stdout. Both
directions use the bounded length-prefixed UTF-8 JSON framing. Writes must be
nonblocking and bounded; EOF, malformed frames, or transport failure disable the
helper without breaking normal input. No arbitrary AUX payload crosses this channel.

### Confirm-selection viewer action

A `display` frame may carry the optional numeric field `"insertCapability":1`.
Only a viewer that receives this explicit capability exposes the in-window
`確定` item for a nonempty selection in an electronic-dictionary or current-span
tab. Older engine frames omit the field, so the viewer hides the item and sends
no `insert` action. The Fcitx engine advertises candidate and current-span
capabilities by default. Set `ATOK_DETAIL_CONFIRM_INSERT=0` to disable all
confirmation, or `ATOK_DETAIL_CONFIRM_INSERT_SPAN=0` to disable current-span
confirmation while retaining candidate confirmation. Older viewers ignore the
unknown optional capability field and never send a reverse `insert` action;
new viewers paired with older engines do not show the item because the field
is absent.

The confirmation item derives its text from the same safe MIME selection used
by `コピー`: KWIC substitutions are applied, copy-restricted images and opaque
image handles are omitted, and the clipboard is not modified. Empty text,
more than 4096 UTF-16 code units or 16 KiB of UTF-8, malformed surrogate pairs,
or C0/C1 control characters (including line breaks and tabs) are rejected.
The reverse frame shape is:

```json
{"version":1,"action":"insert","token":"display-token",
 "requestToken":"display-token-insert-1",
 "identity":{"session":1,"contextGeneration":3,"compositionGeneration":8,
             "ordinal":2,"activeTab":0,
             "dictionaryId":"electronic:0","targetKind":"candidate"},
 "text":"safe selected text"}
```

The `identity` is the currently displayed three-generation identity plus the
active dictionary tab index and ID. The engine verifies the index resolves to
that ID in the displayed dictionary list. The request token includes the
display token and a monotonically increasing viewer-local serial; the engine
binds it to the display token and rejects reused nonces. The engine revalidates
the display and input state, uses the reset barrier, and only commits after an
empty focused state is verified. It rejects the operation on focus/context
drift, timeout, quarantine, and unexpected worker output. Explicit `0` values
for either environment variable disable the corresponding capability.

`URL` anchors open only after an explicit mouse click on a currently rendered
handle. The viewer validates the current tab, visibility and render revision,
then validates HTTP(S), a nonempty host, no user info, and no literal or decoded
control/backslash bytes. Direct URLs presented as handles are rejected. Browser
launch is separate from resource loading, which remains blocked.

For `A` anchors, the viewer sends:

```json
 {"version":1,"action":"navigate","token":"display-token",
  "requestToken":"unique-click-token",
  "identity":{"session":1,"contextGeneration":3,"compositionGeneration":8,
              "ordinal":2,"dictionaryId":"electronic:0"},"word":"参照語　"}
```

The identity names the currently selected source tab. `token` is the original
display token; `requestToken` binds the result to one explicit action.
For current-span pages, the viewer additionally sends `pageToken` and `revision`
to identify the exact visible tab revision from which the anchor was rendered;
the engine accepts a click only if that page revision has a matching
`navigation-applied` receipt. The word is 1..256 UTF-16 units and is preserved
verbatim, including U+3000. It is not a relative URL or file path. For ordinary
candidate dictionary navigation, Engine checks the current display and input
identity before issuing worker request 21 and again after a matching successful
DONE. Current-span navigation instead uses the type 27 span-link request.
The FE supports schema 2 span display and link chains in the normal path.
Type 26 uses the eight-byte schema 2 payload with capability bit 0, opting in
to notification 115. A type 22 root is published only for a session with this
notification capability. Legacy four-byte type 22 schema 1 is locally rejected
with `E_STATE` without quarantine or LE restore; old workers may reject newer
optional requests with `E_REQUEST`, after which the FE keeps ordinary input
available and sends no automatic Escape.

```json
 {"version":1,"action":"navigation","token":"display-token",
  "requestToken":"unique-click-token",
  "identity":{"session":1,"contextGeneration":3,"compositionGeneration":8,
              "ordinal":2,"dictionaryId":"electronic:0"},
  "word":"参照語　","miss":false,
 "dictionary":{"id":"electronic:1","name":"提供辞典の正式名",
               "format":"atok","body":"restricted ATOK markup"}}
```

The response identity echoes the source action; the dictionary object identifies
the resolved provider, which may differ from the source. A matching response
updates/selects that provider's tab without rebuilding literal homonym sections
or changing the selected candidate. At most ten electronic-dictionary tabs are
kept alongside the optional homonym tab. A miss has `miss:true` and empty id,
name and body, and is reported nonmodally rather than as a stale successful body.
For a successful current-span hit, the viewer sends a separate
`{"version":1,"action":"navigation-applied",...}` reverse frame only after the
result's complete resources are validated, rendered, selected in the visible
window, and applied to the tab. It echoes the request/display identity, target
word, `pageToken`, and `revision`; only that receipt makes the new page a valid
source for a later link. Sending the reply is not proof that it was applied.
The root may originate from a current-span type 22 or type 26 request.
The engine retains a bounded set of acknowledged pages (at most 16) and replays
the exact root-source word chain, capped at four words. Missing, stale, duplicate,
or mismatched receipts never authorize a link. Older viewers that omit receipts
retain one-result/root-click behavior but cannot continue a chain.
The acknowledgment shape is:

```json
{"version":1,"action":"navigation-applied","token":"display-token",
 "requestToken":"unique-click-token","pageToken":"new-page-token","revision":18,
 "identity":{"session":1,"contextGeneration":3,"compositionGeneration":8,
             "ordinal":0,"dictionaryId":"electronic:1"},
 "word":"参照語　"}
```
The initial current-span display's `applyAck:true` flag is the capability
negotiation. When present, the viewer requires valid `pageToken`/`revision` on
successful span-navigation results and acknowledges only fully applied pages.
If the initial display omits this flag (an older engine), the newer viewer
keeps the legacy one-result display and sends legacy root-only navigation
requests without page receipts; it does not require or emit acknowledgments.
Initial multi-source span tabs share the page revision but use source-specific
tokens formed from the page token and canonical tab ID. The echoed identity
still binds each receipt to its exact source tab.
Unmatched, superseded or hidden-window responses are ignored. New display/hide,
close and input lifetime boundaries invalidate pending actions. Rendered handles
also change when a record is replaced within the same tab and sender generation.

An engine-side rejection can return the same matching response with
`cancel:true`, `miss:false`, and empty resolved dictionary fields. It clears
only the pending action; it must not be presented as a dictionary miss. The
viewer also abandons unanswered actions after four seconds and allows a newer
explicit click to supersede the request token. Neither timeout nor cancellation
issues an automatic retry. Reverse JSON identity numbers require canonical
nonnegative integer digits (no fractional rounding), with nonzero session and
ordinal 1..65535. The parser bounds depth, total nodes, object members and array
elements before schema checking, in addition to the frame-byte limit.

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

The bridge exports all entries in the selected homonym group as literal plain-text sections (1..9, LE cache order) in a single `同音語情報` tab. The limit of 9 is the adapter's local array capacity, not a product limit, and the group contains the cached nonempty members rather than every conversion candidate. The viewer renders section headings bold with the exact limits above; body-only legacy details remain a single plain block. Any available electronic-dictionary bodies remain restricted ATOK markup in passive tabs.
ATOK's configured display/page keys reach the worker normally; their verified
notifications control the unified tabs as described above. There is no fixed
unmodified-End interception. Existing candidate comments are retained. Offscreen/headless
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
