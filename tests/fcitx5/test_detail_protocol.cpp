#include "protocol.h"
#include "../../src/ipc/detail_limits.h"
#include <cassert>
#include <stdexcept>

using namespace atok;

static void text(Bytes &b, std::initializer_list<uint16_t> s)
{
    put(b, s.size());
    for (auto c : s) { b.push_back(c >> 8); b.push_back(c); }
}
static Bytes frame(Bytes payload)
{
    auto b = integers({uint32_t(16 + payload.size()), 3, 107, 42, 7});
    b.insert(b.end(), payload.begin(), payload.end());
    return b;
}
static bool rejects(const Bytes &b)
{
    try { (void)decode(b); return false; }
    catch (const std::exception &) { return true; }
}
// schema 2 homonym group with a selected entry at index 1.
static Bytes groupOf(uint32_t count)
{
    auto b=integers({2,1,3});
    text(b,{'B'});text(b,{});text(b,{'2'});
    put(b,count);
    for(uint32_t i=0;i<count;++i) {
        if(i==1) { text(b,{'B'});text(b,{'2'}); }
        else { text(b,{uint16_t('A'+i)});text(b,{uint16_t('a'+i)}); }
    }
    return b;
}
int main()
{
    // Optional read-only request 17, response 107; ordinary v3 snapshots stay unchanged.
    auto request = encode({GetDetail, 7, integers({1})}, 42);
    assert(u32(request.data()+8) == 17);
    auto payload = integers({1, 1, 3}); // schema, kind=homonym, selected ordinal
    text(payload, {0x5bfe, 0x8c61}); // synthetic title
    text(payload, {}); // no dictionary ID for homonyms
    text(payload, {'<', 'x', '>', '\n', 0x6587}); // plain text, NOT HTML
    auto r = decode(frame(payload));
    assert(r.type == DetailReply && r.request == 42 && r.session == 7);
    assert(r.detail.kind == 1 && r.detail.ordinal == 3);
    assert(r.detail.title.utf8 == "対象");
    assert(r.detail.dictionaryId.utf8.empty());
    assert(r.detail.body.utf8 == "<x>\n文");
    auto empty = integers({1, 0, 0});
    text(empty, {}); text(empty, {}); text(empty, {});
    assert(decode(frame(empty)).detail.kind == 0);
    auto bad = payload; bad[3] = 2; assert(rejects(frame(bad))); // unsupported schema
    bad = payload; bad[7] = 3; assert(rejects(frame(bad))); // unknown kind
    bad = payload; bad[11] = 0; assert(rejects(frame(bad))); // shown data needs an ordinal
    bad = payload; bad.push_back(0); assert(rejects(frame(bad)));
    bad = empty; bad[11] = 1; assert(rejects(frame(bad))); // none must not carry stale identity
    bad = integers({1, 1, 1, 1}); bad.push_back(0xd8); bad.push_back(0);
    text(bad, {}); text(bad, {}); assert(rejects(frame(bad)));
    assert(rejects(frame(integers({1, 1, 1, 32769}))));
    // Fixed narrow ensure request 18: schema 1 + expected selected ordinal.
    auto ensure = encode({EnsureDetail, 7, integers({1, 3})}, 43);
    assert(ensure.size()==28 && u32(ensure.data()+8)==18 && u32(ensure.data()+24)==3);
    auto ensureRejects=[&](uint32_t session, Bytes payload) {
        try { (void)encode({EnsureDetail, session, payload}, 43); return false; }
        catch (const std::exception &) { return true; }
    };
    assert(ensureRejects(7, integers({1})));
    assert(ensureRejects(7, integers({1, 0})));
    assert(ensureRejects(7, integers({1, 65536})));
    assert(ensureRejects(7, integers({2, 1})));
    assert(ensureRejects(0, integers({1, 1})));
    auto groupedRequest=encode({GetDetail,7,integers({2})},44);
    assert(u32(groupedRequest.data()+20)==2);
    auto grouped=integers({2,1,3});
    text(grouped,{'B'});text(grouped,{});text(grouped,{'2'});
    put(grouped,3);
    for(auto c:{'A','B','C'}) { text(grouped,{uint16_t(c)});text(grouped,{uint16_t(c-'A'+'1')}); }
    auto groupReply=decode(frame(grouped));
    assert(groupReply.detail.homonyms.size()==3);
    assert(groupReply.detail.title.utf8=="B"&&groupReply.detail.body.utf8=="2");
    assert(groupReply.detail.homonyms[0].title.utf8=="A"&&groupReply.detail.homonyms[2].body.utf8=="3");
    auto invalidGroup=grouped;invalidGroup.pop_back();assert(rejects(frame(invalidGroup)));
    auto noneGroup=integers({2,0,0});text(noneGroup,{});text(noneGroup,{});text(noneGroup,{});put(noneGroup,0);
    assert(decode(frame(noneGroup)).detail.homonyms.empty());
    auto wrongGroup=integers({2,1,3});text(wrongGroup,{'B'});text(wrongGroup,{});text(wrongGroup,{'2'});
    put(wrongGroup,1);text(wrongGroup,{'A'});text(wrongGroup,{'1'});
    assert(rejects(frame(wrongGroup))); // a group must contain the selected entry
    auto noEntries=integers({2,1,3});text(noEntries,{'B'});text(noEntries,{});text(noEntries,{'2'});put(noEntries,0);
    assert(rejects(frame(noEntries)));
    // Ten-entry real notification and the explicit connector bound are valid.
    auto tenGroup=decode(frame(groupOf(10)));
    assert(tenGroup.detail.homonyms.size()==10);
    assert(tenGroup.detail.homonyms[0].title.utf8=="A"&&tenGroup.detail.homonyms[9].body.utf8=="j");
    auto maxGroup=decode(frame(groupOf(ATOK_HOMONYM_MAX)));
    assert(maxGroup.detail.homonyms.size()==ATOK_HOMONYM_MAX);
    assert(rejects(frame(groupOf(ATOK_HOMONYM_MAX+1))));
    // kind=2 is the explicit "current detail suppressed, clear it" reply. It
    // is schema 2 only and carries no stale title/body/entries.
    auto suppressed=integers({2,2,0});text(suppressed,{});text(suppressed,{});text(suppressed,{});put(suppressed,0);
    auto suppressedReply=decode(frame(suppressed));
    assert(suppressedReply.detail.kind==2&&suppressedReply.detail.ordinal==0);
    assert(suppressedReply.detail.title.utf8.empty()&&suppressedReply.detail.body.utf8.empty());
    assert(suppressedReply.detail.homonyms.empty());
    auto badSuppressed=suppressed;badSuppressed[3]=1;assert(rejects(frame(badSuppressed))); // schema 1
    badSuppressed=suppressed;badSuppressed[11]=1;assert(rejects(frame(badSuppressed))); // ordinal
    badSuppressed=integers({2,2,0});text(badSuppressed,{'X'});text(badSuppressed,{});text(badSuppressed,{});put(badSuppressed,0);
    assert(rejects(frame(badSuppressed))); // stale title
    badSuppressed=integers({2,2,0});text(badSuppressed,{});text(badSuppressed,{});text(badSuppressed,{});put(badSuppressed,1);
    text(badSuppressed,{'A'});text(badSuppressed,{'B'});
    assert(rejects(frame(badSuppressed))); // suppressed reply cannot carry entries
    auto manyEntries=groupOf(ATOK_HOMONYM_MAX+1);assert(rejects(frame(manyEntries)));
    auto emptyEntry=integers({2,1,3});text(emptyEntry,{'B'});text(emptyEntry,{});text(emptyEntry,{'2'});
    put(emptyEntry,1);text(emptyEntry,{'B'});text(emptyEntry,{});assert(rejects(frame(emptyEntry)));
    auto wrongBody=integers({2,1,3});text(wrongBody,{'B'});text(wrongBody,{});text(wrongBody,{'2'});
    put(wrongBody,1);text(wrongBody,{'B'});text(wrongBody,{'9'});assert(rejects(frame(wrongBody)));
    auto staleEmpty=noneGroup;staleEmpty.back()=1;text(staleEmpty,{'B'});text(staleEmpty,{'2'});
    assert(rejects(frame(staleEmpty)));
    // A current-span consult has no candidate ordinal or caller-supplied word.
    auto spanRequest=encode({22,7,integers({1})},45);
    assert(spanRequest.size()==24 && u32(spanRequest.data()+8)==22);
    // Correction-span cache is a distinct, optional one-shot request.
    auto correctionRequest=encode({26,7,integers({1})},46);
    assert(correctionRequest.size()==24 && u32(correctionRequest.data()+8)==26);
    for(auto invalid: {integers({}),integers({3}),integers({1,1})}) {
        bool rejected=false;
        try { (void)encode({26,7,invalid},46); } catch(const std::exception &) { rejected=true; }
        assert(rejected);
    }
    auto quarantineCapableRequest=encode({26,7,integers({2})},47);
    assert(quarantineCapableRequest.size()==24 &&
           u32(quarantineCapableRequest.data()+8)==26 &&
           u32(quarantineCapableRequest.data()+20)==2);
    auto cacheRequest=encode({26,7,integers({1})},47);
    assert(cacheRequest.size()==24 && u32(cacheRequest.data()+8)==26);
    bool cacheNoSession=false;
    try { (void)encode({26,0,integers({1})},47); } catch(const std::exception &) { cacheNoSession=true; }
    assert(cacheNoSession);
    auto cachePayload=integers({1});text(cachePayload,{'a'});put(cachePayload,1);
    text(cachePayload,{'e','l','e','c','t','r','o','n','i','c',':','0'});
    text(cachePayload,{'D'});text(cachePayload,{'b'});put(cachePayload,0);
    auto cacheFrame=[&](Bytes b) {
        auto result=integers({uint32_t(16+b.size()),3,114,47,7});
        result.insert(result.end(),b.begin(),b.end());return result;
    };
    auto cacheReply=decode(cacheFrame(cachePayload));
    assert(cacheReply.type==114 && cacheReply.dictionaries.ordinal==0);
    assert(cacheReply.dictionaries.title.utf8=="a" && cacheReply.dictionaries.entries.size()==1);
    assert(cacheReply.dictionaries.entries[0].id.utf8=="electronic:0");
    assert(cacheReply.dictionaries.entries[0].name.utf8=="D");
    assert(cacheReply.dictionaries.entries[0].body.utf8=="b");
    // Every truncation boundary, including the envelope, must fail closed.
    auto completeCacheFrame=cacheFrame(cachePayload);
    for(size_t i=0;i<completeCacheFrame.size();++i)
        assert(rejects(Bytes(completeCacheFrame.begin(),completeCacheFrame.begin()+i)));
    auto badCache=cachePayload;badCache[3]=2;assert(rejects(cacheFrame(badCache)));
    badCache=integers({2});text(badCache,{'a'});put(badCache,0);assert(rejects(cacheFrame(badCache)));
    badCache=integers({1});text(badCache,{});put(badCache,0);assert(rejects(cacheFrame(badCache))); // title required
    badCache=cachePayload;badCache.push_back(0);assert(rejects(cacheFrame(badCache)));
    badCache=integers({1});text(badCache,{'a'});put(badCache,1);
    text(badCache,{'x'});text(badCache,{'D'});text(badCache,{'b'});put(badCache,0);
    assert(rejects(cacheFrame(badCache))); // only canonical electronic:N identities
    badCache=integers({1});text(badCache,{'a'});put(badCache,1);
    text(badCache,{'e','l','e','c','t','r','o','n','i','c',':','0'});
    text(badCache,{});text(badCache,{'b'});put(badCache,0);
    assert(rejects(cacheFrame(badCache))); // entries are complete
    badCache=integers({1});text(badCache,{'a'});put(badCache,2);
    for(int i=0;i<2;++i) {
        text(badCache,{'e','l','e','c','t','r','o','n','i','c',':','0'});
        text(badCache,{'D'});text(badCache,{'b'});put(badCache,0);
    }
    assert(rejects(cacheFrame(badCache))); // duplicate cache identity
    auto zeroSessionFrame=completeCacheFrame;zeroSessionFrame[19]=0;
    zeroSessionFrame[16]=zeroSessionFrame[17]=zeroSessionFrame[18]=0;
    assert(rejects(zeroSessionFrame));
    auto wrongRequestFrame=completeCacheFrame;wrongRequestFrame[15]=46;
    // The codec validates the frame, not transaction correlation; request 46
    // remains a valid nonzero envelope value.
    assert(decode(wrongRequestFrame).request==46);
    auto emptyCache=integers({1});text(emptyCache,{'a'});put(emptyCache,0);
    assert(decode(cacheFrame(emptyCache)).dictionaries.entries.empty());
    // Codec validation remains structural: semantic requirements such as a
    // nonempty/single-entry result belong to the worker/engine stage.
    auto distinctEntries=integers({1});text(distinctEntries,{'a'});put(distinctEntries,2);
    for(int i=0;i<2;i++) {
        text(distinctEntries,{'e','l','e','c','t','r','o','n','i','c',':',uint16_t('0'+i)});
        text(distinctEntries,{'D'});text(distinctEntries,{'b'});put(distinctEntries,0);
    }
    assert(decode(cacheFrame(distinctEntries)).dictionaries.entries.size()==2);

    auto resourceCache=integers({1});text(resourceCache,{'a'});put(resourceCache,1);
    text(resourceCache,{'e','l','e','c','t','r','o','n','i','c',':','0'});
    text(resourceCache,{'D'});text(resourceCache,{'b'});put(resourceCache,1);
    put(resourceCache,3);put(resourceCache,17);put(resourceCache,17);text(resourceCache,{});
    put(resourceCache,2);resourceCache.insert(resourceCache.end(),{0xff,0xd8});
    auto resourceReply=decode(cacheFrame(resourceCache));
    assert(resourceReply.dictionaries.entries[0].resources.size()==1);
    for(size_t i=0;i<resourceCache.size();++i)
        assert(rejects(cacheFrame(Bytes(resourceCache.begin(),resourceCache.begin()+i))));
    auto badResource=integers({1});text(badResource,{'a'});put(badResource,1);
    text(badResource,{'e','l','e','c','t','r','o','n','i','c',':','0'});
    text(badResource,{'D'});text(badResource,{'b'});put(badResource,1);
    put(badResource,1);put(badResource,0);put(badResource,0);text(badResource,{0xd800});put(badResource,0);
    assert(rejects(cacheFrame(badResource))); // unpaired surrogate in resource text
    badResource=resourceCache;badResource[badResource.size()-3]=3;
    assert(rejects(cacheFrame(badResource))); // declared blob length exceeds payload
    auto span=integers({1});text(span,{'a'});put(span,1);
    text(span,{'e','l','e','c','t','r','o','n','i','c',':','0'});
    text(span,{'D'});text(span,{'b'});put(span,0);
    auto spanFrame=[&](Bytes b) {
        auto result=integers({uint32_t(16+b.size()),3,110,45,7});
        result.insert(result.end(),b.begin(),b.end());return result;
    };
    auto spanReply=decode(spanFrame(span));
    assert(spanReply.type==110 && spanReply.dictionaries.ordinal==0);
    assert(spanReply.dictionaries.title.utf8=="a" && spanReply.dictionaries.entries.size()==1);
    for(size_t i=0;i<span.size();++i)
        assert(rejects(spanFrame(Bytes(span.begin(),span.begin()+i))));
    auto trailingSpan=span;trailingSpan.push_back(0);assert(rejects(spanFrame(trailingSpan)));
    auto emptySpan=integers({1});text(emptySpan,{'a'});put(emptySpan,0);
    assert(decode(spanFrame(emptySpan)).dictionaries.entries.empty());
    auto wrongSpanSchema=span;wrongSpanSchema[3]=2;
    assert(rejects(spanFrame(wrongSpanSchema)));
    auto noticeFrame=[](Bytes p) {
        auto result=integers({uint32_t(16+p.size()),3,115,45,7});
        result.insert(result.end(),p.begin(),p.end());return result;
    };
    auto notice=decode(noticeFrame(integers({1,1})));
    assert(notice.type==InputQuarantined && notice.noticeSchema==1 &&
           notice.noticeReason==1 && notice.session==7 && notice.request==45);
    assert(decode(noticeFrame(integers({1,2}))).noticeReason==2);
    assert(rejects(noticeFrame(integers({1,0}))));
    assert(rejects(noticeFrame(integers({1,3}))));
    assert(rejects(noticeFrame(integers({2,1}))));
    assert(rejects(noticeFrame(integers({1,1,0}))));
    auto noHeadword=integers({1,0,0});assert(rejects(spanFrame(noHeadword)));
    auto tooMany=integers({1});text(tooMany,{'a'});put(tooMany,11);
    assert(rejects(spanFrame(tooMany)));
    auto duplicate=integers({1});text(duplicate,{'a'});put(duplicate,2);
    for(int i=0;i<2;i++) {
        text(duplicate,{'e'});text(duplicate,{'D'});text(duplicate,{'b'});put(duplicate,0);
    }
    assert(rejects(spanFrame(duplicate)));
    bool zeroSessionRejected=false;
    try { (void)encode({22,0,integers({1})},45); }
    catch(const std::exception &) { zeroSessionRejected=true; }
    assert(zeroSessionRejected);
    // Audio travels in bounded, correlated chunks, not a larger ordinary frame.
    auto audioFrame=[&](Bytes data,uint32_t total,uint32_t offset,uint32_t format=17) {
        auto p=integers({1});text(p,{'e','l','e','c','t','r','o','n','i','c',':','0'});
        put(p,17);put(p,format);put(p,total);put(p,offset);put(p,data.size());
        p.insert(p.end(),data.begin(),data.end());
        auto result=integers({uint32_t(16+p.size()),3,111,45,7});
        result.insert(result.end(),p.begin(),p.end());return result;
    };
    auto audioReply=decode(audioFrame({0xff,0xf3,0x80,0},4194304,0));
    assert(audioReply.type==111&&audioReply.audioChunk.dictionaryId=="electronic:0");
    assert(audioReply.audioChunk.total==4194304&&audioReply.audioChunk.offset==0);
    assert(rejects(audioFrame({},1,0)));
    assert(rejects(audioFrame({0},4194305,0)));
    assert(rejects(audioFrame({0},1,1)));
    assert(rejects(audioFrame({0},1,0,1)));
    AudioAssembly assembly;
    assert(assembly.append(audioReply.audioChunk));
    for(uint32_t offset=4;offset<4194304;) {
        const uint32_t count=std::min(65536u,4194304-offset);
        auto part=decode(audioFrame(Bytes(count,0),4194304,offset));
        assert(assembly.append(part.audioChunk));offset+=count;
    }
    DictionaryEntry soundEntry;
    soundEntry.id.utf8="electronic:0";soundEntry.name.utf8="D";soundEntry.body.utf8="<SOUND source=17 />";
    soundEntry.resources.push_back({3,17,17,{}, {}});
    std::vector<DictionaryEntry> withSound{soundEntry};
    assert(assembly.attach(withSound));
    assert(withSound[0].resources[0].data.size()==4194304);
    AudioAssembly incomplete;assert(incomplete.append(audioReply.audioChunk));
    withSound={soundEntry};assert(!incomplete.attach(withSound));
    AudioAssembly reordered;
    auto later=audioReply.audioChunk;later.offset=1;assert(!reordered.append(later));
    AudioAssembly duplicateAudio;assert(duplicateAudio.append(audioReply.audioChunk));
    assert(!duplicateAudio.append(audioReply.audioChunk));
    AudioAssembly absentAudio;withSound={soundEntry};assert(!absentAudio.attach(withSound));
    auto inlineSound=soundEntry;inlineSound.resources[0].data={0xff,0xf3,0x80,0};
    AudioAssembly legacyAudio;withSound={inlineSound};assert(legacyAudio.attach(withSound));
    assert(withSound[0].resources[0].data==inlineSound.resources[0].data);
    AudioAssembly reservedLimit;
    assert(reservedLimit.append(audioReply.audioChunk));
    auto other=audioReply.audioChunk;other.key=18;assert(reservedLimit.append(other));
    other.key=19;assert(!reservedLimit.append(other));
    return 0;
}
