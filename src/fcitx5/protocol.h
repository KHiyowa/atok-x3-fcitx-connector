#ifndef ATOK_FCITX_PROTOCOL_H
#define ATOK_FCITX_PROTOCOL_H
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include <optional>
#include <map>
#include <functional>

namespace atok {
enum Type : uint32_t { Create=1, Focus, Key, Lookup, Destroy, State, Stop, AuxGet=8, AuxSave=9, CreateGui=10,
                       NativeAuxSave=11, CreateDicut=12, DicutInitial=13, DicutSet=14, CreateNativeGui=15,
                       CreateNativeDicut=16,
                        GetDetail=17, EnsureDetail=18, QueryDictionaries=19, QueryDictionaryAvailability=20,
                         SearchDictionary=21, QueryCurrentSpan=22, QueryPrediction=23, SelectPrediction=24,
                           QueryExplain=25, QueryCurrentSpanCache=26, QuerySpanLink=27,
                        Snapshot=101, Commit, Forward, Error, Done, AuxReply=106, DetailReply=107, DictionariesReply=108,
                           DictionarySearchReply=109, CurrentSpanReply=110, AudioChunk=111, PredictionReply=112,
                             ExplainReply=113, CurrentSpanCacheReply=114,
                             SpanLinkReply=116,
                            InputQuarantined=115 };
using Bytes = std::vector<uint8_t>;
constexpr uint32_t MaxFrame = 1048576;
struct Text {
    std::string utf8;
    // UTF16 boundaries -> UTF8 bytes; -1 is inside a surrogate pair.
    std::vector<int> offsets;
};
struct SnapshotData {
    bool focused=false, visible=false;
    uint32_t total=0, ordinal=0, pageOrdinal=0, pageStart=0;
    int cursor=0;
    Text preedit;
    std::vector<uint32_t> feedback; // Decoration bits: reverse=1, underline=2; UTF16 units.
    std::vector<Text> candidates;
    std::vector<Text> comments;
    // Snapshot schema 2 trail. Empty for schema 1. Each entry: bit0 =
    // per-candidate homonym/detail ID present; bit1 = electronic dictionary
    // data available; other bits reserved zero.
    std::vector<uint32_t> detailFlags;
    struct WindowAction { uint64_t sequence=0; uint32_t family=0,kind=0,origin=0; std::string selectedDictionaryId; };
    std::vector<WindowAction> windowActions;
};
struct HomonymEntry { Text title, body; };
struct DetailData { uint32_t kind=0, ordinal=0; Text title, dictionaryId, body; std::vector<HomonymEntry> homonyms; };
struct DictionaryResource { uint32_t type=0,key=0,format=0; Text text; Bytes data; };
struct DictionaryEntry { Text id, name, body; std::vector<DictionaryResource> resources; };
struct DictionariesData {
    uint32_t ordinal=0, schema=0, selectedIndex=0;
    Text title;
    // Schema-2 current-span cache entries explicitly distinguish resources
    // not fetched from a completed empty resource set.
    std::vector<uint32_t> resourceStates, resourceCounts, omittedCounts;
    std::vector<DictionaryEntry> entries;
};
// Explicit internal-link traversal. The headword is the request word echoed
// verbatim; a miss carries empty id/name/body, never a manufactured entry.
struct DictionarySearchData { uint32_t ordinal=0; Text headword; DictionaryEntry entry; };
struct SpanLinkData {
    uint32_t originRequest=0;
    uint32_t sourceIndex=0;
    Text word;
    DictionaryEntry entry;
};
struct AudioChunkData { std::string dictionaryId; uint32_t key=0,format=0,total=0,offset=0; Bytes data; };
struct PredictionData { uint32_t revisionHi=0, revisionLo=0, count=0, cursor=0, kind=0; bool visible=false; std::vector<Text> candidates; };
// One proofreading-explanation line. `type` is the observed ATOK kind
// (0=body/note, 2=title, 3=example, 4=parenthesized comment) and `spans` is a
// same-UTF16-length mask of '0'/'1' where '1' runs mark correction spans. The
// mask is never interpreted as the line text.
struct ExplainLine { uint32_t type=0; Text text; std::string spans; };
// Read-only projection of the adapter's 0x87 ExplainView cache. `revision` is
// the worker's monotonic non-zero generation and the only display-update
// authority; `preedit` must echo the session snapshot exactly.
struct ExplainData { uint64_t revision=0; bool visible=false; std::string preedit; std::vector<ExplainLine> lines; };
class AudioAssembly {
public:
    bool append(const AudioChunkData &chunk);
    bool attach(std::vector<DictionaryEntry> &entries);
    void clear();
private:
    struct Part { uint32_t format=0,total=0; Bytes data; };
    std::map<std::pair<std::string,uint32_t>,Part> parts_;
    size_t totalBytes_=0;
    bool failed_=false;
};
struct Request {
    uint32_t type, session;
    Bytes payload;
    // Client-local routing only; never encoded on the wire.
    uint64_t epoch=0;
    bool internal=false;
    uint64_t auxTag=0; // Local AuxService routing token; never encoded.
    bool inputModeQuery=false; // Client-local classification for mode readback.
    bool characterTypeQuery=false; // Read-only PropertyAux character-type readback.
    bool detailSettingsProbe=false; // Idle STATE probe for the ATOK detail preference.
    bool detailSettingsQuery=false; // Read-only GetProperty; errors fail only the detail feature.
    uint64_t detailSettingsGeneration=0; // Local stale-result guard; never encoded.
    bool candidateKeyQuery=false; // Optional candidate-label setting readback.
    uint64_t candidateKeyGeneration=0; // Local stale-result guard; never encoded.
    uint64_t candidateKeyInputGeneration=0; // Local input-state guard; never encoded.
    bool recoveryModeKey=false; // Queued user KEY has raw FE data for recovery-only re-encoding.
    uint64_t recoveryModeKeyId=0; // Correlates this exact queued KEY with the local pending-key ledger.
    std::array<uint32_t,3> recoveryModeRawKey{};
    uint64_t recoveryModeFocusGeneration=0; // Informational origin; recovery rewrites all later same-session KEYs.
    std::function<void()> recoveryModeFallback{}; // Local frontend passthrough if the new mode cannot map this key.
};
struct Reply {
    uint32_t type=0, request=0, session=0, code=0;
    Text text;
    SnapshotData state;
    std::array<uint32_t, 3> key{};
    Bytes opaqueBytes; // Validated AUX schema bytes; item semantics remain opaque.
    DetailData detail;
    DictionariesData dictionaries;
    DictionarySearchData dictionarySearch;
    SpanLinkData spanLink;
    AudioChunkData audioChunk;
    PredictionData prediction;
    ExplainData explain;
    // Best-effort, payload-free session quarantine notice. Valid only for
    // schema 1 and reasons 1 (entered) / 2 (Esc recovery completed).
    uint32_t noticeSchema=0, noticeReason=0;
};
uint32_t u32(const uint8_t *p);
void put(Bytes &out, uint32_t value);
Bytes integers(std::initializer_list<uint32_t> values);
Bytes encode(const Request &request, uint32_t id);
Reply decode(const Bytes &frame);
bool spanLinkReplyMatches(const Reply &reply, const Request &request, uint32_t requestId);
// Used only for the optional detail-settings readback. It validates the IPC
// frame envelope but leaves the AUX payload opaque for the engine's strict,
// feature-local validator, so a malformed setting cannot tear down input.
Reply decodeDetailSettingsAuxReply(const Bytes &frame);
Reply decodeCandidateKeyAuxReply(const Bytes &frame);
} // namespace atok
#endif
