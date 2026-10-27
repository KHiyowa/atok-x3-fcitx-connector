#ifndef ATOK_FCITX_PROTOCOL_H
#define ATOK_FCITX_PROTOCOL_H
#include <array>
#include <cstdint>
#include <string>
#include <vector>
#include <optional>
#include <map>

namespace atok {
enum Type : uint32_t { Create=1, Focus, Key, Lookup, Destroy, State, Stop, AuxGet=8, AuxSave=9, CreateGui=10,
                       NativeAuxSave=11, CreateDicut=12, DicutInitial=13, DicutSet=14, CreateNativeGui=15,
                       CreateNativeDicut=16,
                        GetDetail=17, EnsureDetail=18, QueryDictionaries=19, QueryDictionaryAvailability=20,
                         SearchDictionary=21, QueryCurrentSpan=22, QueryPrediction=23, SelectPrediction=24,
                        Snapshot=101, Commit, Forward, Error, Done, AuxReply=106, DetailReply=107, DictionariesReply=108,
                           DictionarySearchReply=109, CurrentSpanReply=110, AudioChunk=111, PredictionReply=112 };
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
};
struct HomonymEntry { Text title, body; };
struct DetailData { uint32_t kind=0, ordinal=0; Text title, dictionaryId, body; std::vector<HomonymEntry> homonyms; };
struct DictionaryResource { uint32_t type=0,key=0,format=0; Text text; Bytes data; };
struct DictionaryEntry { Text id, name, body; std::vector<DictionaryResource> resources; };
struct DictionariesData { uint32_t ordinal=0; Text title; std::vector<DictionaryEntry> entries; };
// Explicit internal-link traversal. The headword is the request word echoed
// verbatim; a miss carries empty id/name/body, never a manufactured entry.
struct DictionarySearchData { uint32_t ordinal=0; Text headword; DictionaryEntry entry; };
struct AudioChunkData { std::string dictionaryId; uint32_t key=0,format=0,total=0,offset=0; Bytes data; };
// Bounded, schema-2 prediction reply. candidates holds exactly count (0 or
// 1..8) entries with the full selected set; the worker validates the frame so
// the engine never trusts a raw string. labels are the (optional) SetData
// captions and never carry candidate text; they are kept for future
// display, never committed. labelFlags bit0/bit1 marks s0/s1 as present, so a
// present empty label is distinct from an absent slot. cursor is the raw LE
// cursor (0..count).
struct PredictionData {
    uint32_t revisionHi=0, revisionLo=0;
    bool visible=false;
    uint32_t count=0;
    uint32_t cursor=0;
    uint32_t hasCorrect=0;
    uint32_t labelFlags=0;
    Text label0, label1;
    std::vector<Text> candidates;
};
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
    bool detailSettingsProbe=false; // Idle STATE probe for the ATOK detail preference.
    bool detailSettingsQuery=false; // Read-only GetProperty; errors fail only the detail feature.
    uint64_t detailSettingsGeneration=0; // Local stale-result guard; never encoded.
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
    AudioChunkData audioChunk;
    PredictionData prediction;
};
uint32_t u32(const uint8_t *p);
void put(Bytes &out, uint32_t value);
Bytes integers(std::initializer_list<uint32_t> values);
Bytes encode(const Request &request, uint32_t id);
Reply decode(const Bytes &frame);
// Used only for the optional detail-settings readback. It validates the IPC
// frame envelope but leaves the AUX payload opaque for the engine's strict,
// feature-local validator, so a malformed setting cannot tear down input.
Reply decodeDetailSettingsAuxReply(const Bytes &frame);
} // namespace atok
#endif
