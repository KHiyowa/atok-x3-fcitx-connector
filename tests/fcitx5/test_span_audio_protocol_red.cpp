/* Executable RED for the FE half of schema-2 correction-span resources+audio.
 *
 * Links the REAL repository src/fcitx5/protocol.cpp (no fcitx dependency).
 * Against HEAD 908c36b the desired cases fail at runtime:
 *   - AudioChunk with the q26 display identity "span-only:N" is rejected by
 *     dictionary_source_id()/AudioAssembly.
 *   - CurrentSpanCacheReply schema2 with COMPLETE/PARTIAL resources is rejected
 *     by the Stage A parser before any resource item is read.
 *
 * The control cases (electronic:N audio, Stage A 114) must keep passing.
 * This regression probe is registered as the span_audio_protocol CTest.
 *
 * Build (container):
 *   g++ -std=c++17 -Wall -Wextra -Werror -I <repo>/src/fcitx5 \
 *       test_fe_span_audio_red.cpp <repo>/src/fcitx5/protocol.cpp -o fe_red
 */
#include "protocol.h"
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>

using atok::Bytes;

static void put32(Bytes &b, uint32_t v) {
    b.push_back(uint8_t(v >> 24)); b.push_back(uint8_t(v >> 16));
    b.push_back(uint8_t(v >> 8));  b.push_back(uint8_t(v));
}
static void putText(Bytes &b, const std::string &s) {
    put32(b, uint32_t(s.size()));
    for (unsigned char c : s) { b.push_back(0); b.push_back(c); }
}
static Bytes frame(uint32_t type, uint32_t request, uint32_t session, const Bytes &payload) {
    Bytes f;
    put32(f, uint32_t(payload.size() + 16));
    put32(f, 3);
    put32(f, type);
    put32(f, request);
    put32(f, session);
    f.insert(f.end(), payload.begin(), payload.end());
    return f;
}
static Bytes audioPayload(const std::string &id, uint32_t key, uint32_t format,
                          uint32_t total, uint32_t offset, const Bytes &data) {
    Bytes p;
    put32(p, 1);
    putText(p, id);
    put32(p, key); put32(p, format); put32(p, total); put32(p, offset);
    put32(p, uint32_t(data.size()));
    p.insert(p.end(), data.begin(), data.end());
    return p;
}
static void entry114(Bytes &p, const std::string &id, uint32_t state,
                     uint32_t count, uint32_t omitted) {
    putText(p, id); putText(p, "NAME-" + id); putText(p, "BODY-" + id);
    put32(p, state); put32(p, count); put32(p, omitted);
}
static void imageItem(Bytes &p, uint32_t key, uint32_t format, const Bytes &data) {
    put32(p, 3); put32(p, key); put32(p, format); putText(p, "");
    put32(p, uint32_t(data.size()));
    p.insert(p.end(), data.begin(), data.end());
}
static void audioDecl(Bytes &p, uint32_t key, uint32_t format) {
    put32(p, 3); put32(p, key); put32(p, format); putText(p, "");
    put32(p, 0);
}
static void baseItem(Bytes &p) {
    put32(p, 4); put32(p, 0); put32(p, 0); putText(p, ""); put32(p, 0);
}

static int failures;
static void red(const char *what, const char *why) {
    std::printf("RED %s: %s\n", what, why);
    ++failures;
}
static void ok(const char *what) { std::printf("PASS %s\n", what); }

static void case_audio_span_only() {
    const Bytes data = {0xff, 0xf3, 0x80, 0x00};
    const Bytes f = frame(atok::AudioChunk, 42, 7,
                           audioPayload("span-only:1", 17, 17, 4, 0, data));
    try {
        const auto r = atok::decode(f);
        if (r.type != atok::AudioChunk || r.audioChunk.dictionaryId != "span-only:1" ||
            r.audioChunk.key != 17 || r.audioChunk.format != 17 ||
            r.audioChunk.total != 4 || r.audioChunk.offset != 0 ||
            r.audioChunk.data != data)
            red("audio-span-only-decode", "decoded fields do not match");
        else ok("audio-span-only-decode");
    } catch (const std::exception &e) {
        red("audio-span-only-decode", e.what());
    }
    atok::AudioChunkData chunk;
    chunk.dictionaryId = "span-only:1"; chunk.key = 17; chunk.format = 17;
    chunk.total = 4; chunk.offset = 0; chunk.data = data;
    atok::AudioAssembly assembly;
    if (!assembly.append(chunk)) red("audio-span-only-assembly", "append rejected");
    else {
        std::vector<atok::DictionaryEntry> entries(2);
        entries[0].id.utf8 = "span-only:0"; entries[0].name.utf8 = "N0"; entries[0].body.utf8 = "B0";
        entries[1].id.utf8 = "span-only:1"; entries[1].name.utf8 = "N1"; entries[1].body.utf8 = "B1";
        entries[1].resources.push_back({3, 17, 17, {}, {}});
        if (!assembly.attach(entries) || entries[1].resources[0].data != data)
            red("audio-span-only-attach", "complete span-only audio did not attach");
        else ok("audio-span-only-attach");
    }
}

static bool audio_decodes(const std::string &id) {
    try {
        atok::decode(frame(atok::AudioChunk, 50, 7,
            audioPayload(id, 17, 17, 4, 0, Bytes{0xff,0xf3,0x80,0x00})));
        return true;
    } catch (const std::exception &) { return false; }
}
static void case_audio_id_shapes() {
    const char *accepted[] = {"electronic:0", "electronic:9", "span-only:0", "span-only:9"};
    const char *rejected[] = {"electronic:10", "span-only:10", "span-only:", "span-only:x",
                              "homonym:0", "electronic:-1", "span-only:0 "};
    bool okAll = true;
    for (const char *id : accepted) if (!audio_decodes(id)) { okAll = false; std::printf("  rejected %s\n", id); }
    for (const char *id : rejected) if (audio_decodes(id)) { okAll = false; std::printf("  accepted %s\n", id); }
    if (okAll) ok("audio-id-shapes"); else red("audio-id-shapes", "id admission changed");
}

static void case_assembly_cross_entry() {
    const Bytes data = {0xff, 0xf3, 0x80, 0x00};
    atok::AudioChunkData a, b;
    a.dictionaryId = "span-only:0"; a.key = 17; a.format = 17;
    a.total = 4; a.offset = 0; a.data = data;
    b = a; b.dictionaryId = "span-only:1";
    atok::AudioAssembly assembly;
    if (!assembly.append(a) || !assembly.append(b)) {
        red("audio-cross-entry", "append rejected");
        return;
    }
    std::vector<atok::DictionaryEntry> entries(2);
    entries[0].id.utf8 = "span-only:0"; entries[0].name.utf8 = "N0"; entries[0].body.utf8 = "B0";
    entries[1].id.utf8 = "span-only:1"; entries[1].name.utf8 = "N1"; entries[1].body.utf8 = "B1";
    /* Only entry 1 declares audio.  Entry 0's bytes must never be attached to
     * it, and no partial data may leak into the entries on failure. */
    entries[1].resources.push_back({3, 17, 17, {}, {}});
    if (assembly.attach(entries)) red("audio-cross-entry", "undeclared part attached");
    else if (!entries[1].resources[0].data.empty()) red("audio-cross-entry", "failed attach mutated entry");
    else ok("audio-cross-entry");
}

static void case_assembly_incomplete() {
    const Bytes half = {0xff, 0xf3};
    atok::AudioChunkData c;
    c.dictionaryId = "span-only:0"; c.key = 17; c.format = 17;
    c.total = 4; c.offset = 0; c.data = half;
    atok::AudioAssembly assembly;
    if (!assembly.append(c)) { red("audio-incomplete", "append rejected"); return; }
    std::vector<atok::DictionaryEntry> entries(1);
    entries[0].id.utf8 = "span-only:0"; entries[0].name.utf8 = "N"; entries[0].body.utf8 = "B";
    entries[0].resources.push_back({3, 17, 17, {}, {}});
    if (assembly.attach(entries)) red("audio-incomplete", "incomplete chunks attached");
    else if (!entries[0].resources[0].data.empty()) red("audio-incomplete", "failed attach mutated entry");
    else ok("audio-incomplete");
}

static void case_assembly_format_mismatch() {
    atok::AudioChunkData c;
    c.dictionaryId = "span-only:0"; c.key = 17; c.format = 16;
    c.total = 4; c.offset = 0; c.data = Bytes{0xff,0xf3,0x80,0x00};
    atok::AudioAssembly assembly;
    if (!assembly.append(c)) { red("audio-format-mismatch", "append rejected"); return; }
    std::vector<atok::DictionaryEntry> entries(1);
    entries[0].id.utf8 = "span-only:0"; entries[0].name.utf8 = "N"; entries[0].body.utf8 = "B";
    entries[0].resources.push_back({3, 17, 17, {}, {}});
    if (assembly.attach(entries)) red("audio-format-mismatch", "mismatched format attached");
    else ok("audio-format-mismatch");
}

static void case_114_audio_only() {
    Bytes p; put32(p, 2); putText(p, "TITLE"); put32(p, 0); put32(p, 1);
    entry114(p, "span-only:0", 1, 2, 0);
    baseItem(p);
    audioDecl(p, 17, 17);
    try {
        const auto r = atok::decode(frame(atok::CurrentSpanCacheReply, 47, 7, p));
        const auto &e = r.dictionaries.entries[0];
        if (e.resources.size() == 2 && e.resources[1].type == 3 &&
            e.resources[1].key == 17 && e.resources[1].format == 17 &&
            e.resources[1].data.empty()) ok("114-audio-only");
        else red("114-audio-only", "audio declaration changed");
    } catch (const std::exception &e) { red("114-audio-only", e.what()); }
}

static void case_114_audio_inline_rejected() {
    Bytes p; put32(p, 2); putText(p, "TITLE"); put32(p, 0); put32(p, 1);
    entry114(p, "span-only:0", 1, 1, 0);
    put32(p, 3); put32(p, 17); put32(p, 17); putText(p, "");
    put32(p, 4); p.insert(p.end(), {0xff, 0xf3, 0x80, 0x00});
    try {
        atok::decode(frame(atok::CurrentSpanCacheReply, 48, 7, p));
        red("114-audio-inline", "inline audio bytes accepted");
    } catch (const std::exception &) { ok("114-audio-inline"); }
}

static void case_114_duplicate_key_rejected() {
    Bytes p; put32(p, 2); putText(p, "TITLE"); put32(p, 0); put32(p, 1);
    entry114(p, "span-only:0", 1, 2, 0);
    imageItem(p, 5, 5, {'P','N','G'});
    imageItem(p, 5, 5, {'P','N','G'});
    try {
        atok::decode(frame(atok::CurrentSpanCacheReply, 49, 7, p));
        red("114-duplicate-key", "duplicate resource key accepted");
    } catch (const std::exception &) { ok("114-duplicate-key"); }
}

static void case_114_count_mismatch_rejected() {
    Bytes p; put32(p, 2); putText(p, "TITLE"); put32(p, 0); put32(p, 1);
    entry114(p, "span-only:0", 1, 2, 0);
    imageItem(p, 5, 5, {'P','N','G'});
    try {
        atok::decode(frame(atok::CurrentSpanCacheReply, 51, 7, p));
        red("114-count-mismatch", "declared count did not match items");
    } catch (const std::exception &) { ok("114-count-mismatch"); }
}

static void case_114_audio_state_partial() {
    /* PARTIAL may omit a *different* resource but a declared audio item is
     * still an all-or-nothing declaration; the parser keeps state/omitted. */
    Bytes p; put32(p, 2); putText(p, "TITLE"); put32(p, 0); put32(p, 1);
    entry114(p, "span-only:0", 2, 1, 2);
    audioDecl(p, 17, 17);
    try {
        const auto r = atok::decode(frame(atok::CurrentSpanCacheReply, 52, 7, p));
        if (r.dictionaries.resourceStates[0] == 2 &&
            r.dictionaries.omittedCounts[0] == 2 &&
            r.dictionaries.entries[0].resources.size() == 1)
            ok("114-audio-partial-state");
        else red("114-audio-partial-state", "state/omitted changed");
    } catch (const std::exception &e) { red("114-audio-partial-state", e.what()); }
}

static void case_114_state1_requires_base() {
    Bytes missing; put32(missing, 2); putText(missing, "TITLE"); put32(missing, 0); put32(missing, 1);
    entry114(missing, "span-only:0", 1, 1, 0);
    imageItem(missing, 5, 5, {'P','N','G'});
    bool rejected=false;
    try { (void)atok::decode(frame(atok::CurrentSpanCacheReply, 53, 7, missing)); }
    catch (const std::exception &) { rejected=true; }
    if (!rejected) red("114-state1-base-required", "COMPLETE resources without BASE accepted");
    else ok("114-state1-base-required");

    Bytes complete; put32(complete, 2); putText(complete, "TITLE"); put32(complete, 0); put32(complete, 1);
    entry114(complete, "span-only:0", 1, 2, 0);
    imageItem(complete, 5, 5, {'P','N','G'}); baseItem(complete);
    try {
        const auto r=atok::decode(frame(atok::CurrentSpanCacheReply, 54, 7, complete));
        if (r.dictionaries.entries[0].resources.size()==2 &&
            r.dictionaries.entries[0].resources[1].type==4)
            ok("114-state1-base-present");
        else red("114-state1-base-present", "BASE resource was not preserved");
    } catch (const std::exception &e) { red("114-state1-base-present", e.what()); }

    /* Stage-1 worker renderer requires BASE only for COMPLETE. PARTIAL can
     * have every resource omitted, while omitted>0 remains authoritative. */
    Bytes partial; put32(partial, 2); putText(partial, "TITLE"); put32(partial, 0); put32(partial, 1);
    entry114(partial, "span-only:0", 2, 0, 1);
    try {
        const auto r=atok::decode(frame(atok::CurrentSpanCacheReply, 55, 7, partial));
        if (r.dictionaries.resourceStates[0]==2 && r.dictionaries.entries[0].resources.empty())
            ok("114-state2-empty-consistent");
        else red("114-state2-empty-consistent", "PARTIAL state/count changed");
    } catch (const std::exception &e) { red("114-state2-empty-consistent", e.what()); }
}

static void case_audio_electronic_control() {
    const Bytes data = {0xff, 0xf3, 0x80, 0x00};
    try {
        const auto r = atok::decode(frame(atok::AudioChunk, 43, 7,
            audioPayload("electronic:0", 17, 17, 4, 0, data)));
        if (r.audioChunk.dictionaryId == "electronic:0") ok("audio-electronic-control");
        else red("audio-electronic-control", "fields changed");
    } catch (const std::exception &e) {
        red("audio-electronic-control", e.what());
    }
}

static void case_114_stage_a_control() {
    Bytes p; put32(p, 2); putText(p, "TITLE"); put32(p, 0); put32(p, 1);
    entry114(p, "span-only:0", 0, 0, 0);
    try {
        const auto r = atok::decode(frame(atok::CurrentSpanCacheReply, 44, 7, p));
        if (r.dictionaries.schema == 2 && r.dictionaries.entries.size() == 1)
            ok("114-stage-a-control");
        else red("114-stage-a-control", "fields changed");
    } catch (const std::exception &e) {
        red("114-stage-a-control", e.what());
    }
}

static void case_114_images_and_audio() {
    /* Two entries, multiple images in the first, two audio declarations in
     * the second. The audio bytes are not inlined; declarations stay empty. */
    Bytes p; put32(p, 2); putText(p, "TITLE"); put32(p, 1); put32(p, 2);
    entry114(p, "span-only:0", 1, 3, 0);
    imageItem(p, 5, 5, {'P','N','G',1});
    imageItem(p, 6, 5, {'J','P','G',2});
    baseItem(p);
    entry114(p, "span-only:1", 1, 4, 0);
    imageItem(p, 7, 5, {'G','I','F',3});
    audioDecl(p, 17, 17);
    audioDecl(p, 18, 16);
    baseItem(p);
    try {
        const auto r = atok::decode(frame(atok::CurrentSpanCacheReply, 45, 7, p));
        const auto &d = r.dictionaries;
        if (d.schema != 2 || d.selectedIndex != 1 || d.entries.size() != 2 ||
            d.resourceStates.size() != 2 || d.resourceStates[0] != 1 ||
            d.resourceCounts[0] != 3 || d.entries[0].resources.size() != 3 ||
            d.resourceStates[1] != 1 || d.resourceCounts[1] != 4 ||
            d.entries[1].resources.size() != 4) {
            red("114-images-audio", "schema2 resources were not parsed");
            return;
        }
        const auto &a = d.entries[1].resources[1];
        const auto &b = d.entries[1].resources[2];
        if (a.type != 3 || a.key != 17 || a.format != 17 || !a.data.empty() ||
            b.type != 3 || b.key != 18 || b.format != 16 || !b.data.empty()) {
            red("114-images-audio", "audio declarations changed");
            return;
        }
        ok("114-images-audio");
    } catch (const std::exception &e) {
        red("114-images-audio", e.what());
    }
}

static void case_114_partial() {
    Bytes p; put32(p, 2); putText(p, "TITLE"); put32(p, 0); put32(p, 1);
    entry114(p, "span-only:0", 2, 1, 3);
    imageItem(p, 5, 5, {'P','N','G'});
    try {
        const auto r = atok::decode(frame(atok::CurrentSpanCacheReply, 46, 7, p));
        if (r.dictionaries.resourceStates.size() == 1 &&
            r.dictionaries.resourceStates[0] == 2 &&
            r.dictionaries.omittedCounts[0] == 3) ok("114-partial");
        else red("114-partial", "state/omitted changed");
    } catch (const std::exception &e) {
        red("114-partial", e.what());
    }
}

int main() {
    case_audio_span_only();
    case_audio_id_shapes();
    case_audio_electronic_control();
    case_assembly_cross_entry();
    case_assembly_incomplete();
    case_assembly_format_mismatch();
    case_114_stage_a_control();
    case_114_images_and_audio();
    case_114_partial();
    case_114_audio_only();
    case_114_audio_inline_rejected();
    case_114_duplicate_key_rejected();
    case_114_count_mismatch_rejected();
    case_114_audio_state_partial();
    case_114_state1_requires_base();
    if (failures) { std::printf("RESULT RED (%d)\n", failures); return 1; }
    std::printf("RESULT GREEN\n");
    return 0;
}
