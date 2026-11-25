#include "protocol.h"
#include <cassert>
#include <stdexcept>

using namespace atok;

static void text(Bytes &b, const char *s)
{
    const std::string v(s);
    std::vector<uint32_t> units;
    for (size_t i=0;i<v.size();) {
        const unsigned char c=static_cast<unsigned char>(v[i++]);
        uint32_t cp; unsigned n;
        if (c<0x80) { cp=c; n=0; }
        else if ((c&0xe0)==0xc0) { cp=c&0x1f; n=1; }
        else if ((c&0xf0)==0xe0) { cp=c&0x0f; n=2; }
        else { cp=c&0x07; n=3; }
        while (n--) cp=(cp<<6)|(static_cast<unsigned char>(v[i++])&0x3f);
        if (cp<0x10000) units.push_back(cp);
        else { cp-=0x10000; units.push_back(0xd800+(cp>>10)); units.push_back(0xdc00+(cp&0x3ff)); }
    }
    put(b, static_cast<uint32_t>(units.size()));
    for (uint32_t c : units) { b.push_back(c>>8); b.push_back(c); }
}
static Bytes queryPayload(uint32_t source=3, uint32_t origin=77,
                          uint32_t units=2, uint16_t repeatedUnit=0x4eac,
                          bool trailing=false)
{
    Bytes b;
    put(b,1); put(b,origin); put(b,source);
    if (units==2 && repeatedUnit==0x4eac) text(b,"京都");
    else {
        put(b,units);
        for (uint32_t i=0;i<units;++i) { b.push_back(repeatedUnit>>8); b.push_back(repeatedUnit); }
    }
    if (trailing) b.push_back(0xaa);
    return b;
}
static Bytes query() { return queryPayload(); }
static Bytes frame(uint32_t type, uint32_t req, const Bytes &p)
{
    Bytes b=integers({static_cast<uint32_t>(16+p.size()),3,type,req,9});
    b.insert(b.end(),p.begin(),p.end());
    return b;
}
struct ReplyFixture {
    Bytes wire;
    size_t schema, origin, source, result, wordLength, wordData;
    size_t idLength, idData, nameLength, nameData, bodyLength, bodyData;
    size_t resourceCount, resourceData;
};
static ReplyFixture replyFixture(uint32_t schema=1, uint32_t req=77, uint32_t source=3,
                                 uint32_t result=1, const char *word="京都",
                                 const char *id=nullptr, uint32_t resources=0,
                                 uint32_t wordUnits=0)
{
    Bytes p;
    ReplyFixture f{};
    f.schema=p.size(); put(p,schema); f.origin=p.size(); put(p,req);
    f.source=p.size(); put(p,source); f.result=p.size(); put(p,result);
    f.wordLength=p.size(); f.wordData=p.size()+4;
    if (wordUnits) {
        put(p,wordUnits);
        for (uint32_t i=0;i<wordUnits;++i) { p.push_back(0x4e); p.push_back(0xac); }
    } else text(p,word);
    const char *entryId=id ? id : (result ? "electronic:4" : "");
    f.idLength=p.size(); f.idData=p.size()+4; text(p,entryId);
    f.nameLength=p.size(); f.nameData=p.size()+4; text(p,result ? "辞典名" : "");
    f.bodyLength=p.size(); f.bodyData=p.size()+4; text(p,result ? "本文" : "");
    if (schema==2) {
        f.resourceCount=p.size(); put(p,resources);
        f.resourceData=p.size();
        for (uint32_t i=0;i<resources;++i) {
            put(p,4); put(p,0); put(p,0); text(p,""); put(p,0);
        }
    }
    f.wire=frame(SpanLinkReply,91,p);
    const size_t header=20;
    f.schema+=header; f.origin+=header; f.source+=header; f.result+=header;
    f.wordLength+=header; f.wordData+=header; f.idLength+=header; f.idData+=header;
    f.nameLength+=header; f.nameData+=header; f.bodyLength+=header; f.bodyData+=header;
    f.resourceCount+=header; f.resourceData+=header;
    return f;
}
static Bytes reply(uint32_t schema=1, uint32_t req=77, uint32_t source=3,
                   uint32_t result=1, const char *word="京都")
{
    return replyFixture(schema,req,source,result,word,nullptr,
                        schema==2 && result ? 1u : 0u).wire;
}
static bool rejects(const Bytes &b)
{
    try { (void)decode(b); return false; } catch (const std::exception &) { return true; }
}
static bool rejectsRequest(const Request &r)
{
    try { (void)encode(r,91); return false; } catch (const std::exception &) { return true; }
}
static bool rejectsWith(const Bytes &b, const char *message)
{
    try { (void)decode(b); return false; }
    catch (const std::exception &e) { return std::string(e.what())==message; }
}
int main()
{
    {
        Bytes chain=integers({2,77,3,2});
        text(chain,"京都"); text(chain,"東京");
        Request cq{QuerySpanLink,9,chain};
        assert(!rejectsRequest(cq));
        assert(spanLinkReplyMatches(decode(reply(1,77,3,1,"東京")),cq,91));
        assert(spanLinkReplyMatches(decode(reply(2,77,3,1,"東京")),cq,91));
        assert(!spanLinkReplyMatches(decode(reply(1,77,3,1,"京都")),cq,91));
        auto zero=integers({2,77,3,0});
        assert(rejectsRequest(Request{QuerySpanLink,9,zero}));
        auto one=integers({2,77,3,1}); text(one,"京都");
        assert(rejectsRequest(Request{QuerySpanLink,9,one}));
        assert(!spanLinkReplyMatches(decode(reply(1,77,3,1,"京都")),
                                     Request{QuerySpanLink,9,one},91));
        auto five=integers({2,77,3,5});
        for (int i=0;i<5;++i) text(five,"京都");
        assert(rejectsRequest(Request{QuerySpanLink,9,five}));
        auto truncated=chain; truncated.pop_back();
        assert(rejectsRequest(Request{QuerySpanLink,9,truncated}));
        auto extra=chain; extra.push_back(0);
        assert(rejectsRequest(Request{QuerySpanLink,9,extra}));
        auto bad=integers({2,77,3,2}); text(bad,"京都"); text(bad,"bad?");
        assert(rejectsRequest(Request{QuerySpanLink,9,bad}));
        auto badSurrogate=integers({2,77,3,2}); text(badSurrogate,"京都");
        put(badSurrogate,1); badSurrogate.push_back(0xd8); badSurrogate.push_back(0x00);
        assert(rejectsRequest(Request{QuerySpanLink,9,badSurrogate}));
        auto classification=integers({1,77,3});
        text(classification,"分類:地名");
        assert(!rejectsRequest(Request{QuerySpanLink,9,classification}));
        auto classificationChain=integers({2,77,3,2});
        text(classificationChain,"京都");
        text(classificationChain,"分類:地名");
        assert(!rejectsRequest(Request{QuerySpanLink,9,classificationChain}));
        auto plainColon=integers({1,77,3});
        text(plainColon,"a:b");
        assert(rejectsRequest(Request{QuerySpanLink,9,plainColon}));
        auto extraColon=integers({2,77,3,2});
        text(extraColon,"分類:地名");
        text(extraColon,"分類:a:b");
        assert(rejectsRequest(Request{QuerySpanLink,9,extraColon}));
    }
    Request q{QuerySpanLink,9,query()};
    const auto encoded=encode(q,91);
    assert(u32(encoded.data()+8)==QuerySpanLink);
    assert(u32(encoded.data()+12)==91);
    auto r=decode(reply());
    assert(r.spanLink.sourceIndex==3 && r.spanLink.word.utf8=="京都");
    assert(r.spanLink.entry.id.utf8=="electronic:4");
    assert(r.spanLink.originRequest==77 && spanLinkReplyMatches(r,q,91));
    assert(!spanLinkReplyMatches(r,q,92));
    assert(decode(replyFixture(1,77,3,1,"分類:地名").wire).spanLink.word.utf8=="分類:地名");
    assert(rejects(replyFixture(1,77,3,1,"分類:地名:別").wire));
    auto wrongSession=reply(); wrongSession[19]=10;
    assert(!spanLinkReplyMatches(decode(wrongSession),q,91));

    auto schema2=decode(reply(2));
    assert(schema2.spanLink.entry.resources.size()==1);
    assert(schema2.spanLink.entry.resources[0].type==4);
    auto miss=decode(reply(1,77,3,0));
    assert(miss.spanLink.entry.id.utf8.empty());
    auto wrongOriginFixture=replyFixture();
    wrongOriginFixture.wire[wrongOriginFixture.origin+3]=78;
    auto wrongOrigin=wrongOriginFixture.wire;
    assert(!spanLinkReplyMatches(decode(wrongOrigin),q,91));
    auto zeroOrigin=replyFixture(); zeroOrigin.wire[zeroOrigin.origin+3]=0;
    assert(rejects(zeroOrigin.wire));
    assert(rejects(replyFixture(1,91).wire));
    assert(rejects(reply(1,77,10)));
    assert(rejects(reply(1,77,3,2)));
    assert(rejects(reply(1,77,3,1,"")));
    assert(rejects(replyFixture(1,77,3,1,"京都","").wire));
    assert(rejects(replyFixture(1,77,3,1,"京都","electronic:10").wire));
    assert(rejects(replyFixture(1,77,3,1,"京都","span-only:1").wire));
    assert(rejects(replyFixture(1,77,3,1,"京都","electronic:4",0,257).wire));
    assert(rejects(replyFixture(1,77,3,1,"foo*").wire));
    assert(!spanLinkReplyMatches(decode(reply(1,77,3,0,"wrong")),q,91));

    auto extra=reply(); extra.push_back(0); assert(rejects(extra));
    auto schema2Extra=reply(2); schema2Extra.push_back(0); assert(rejects(schema2Extra));
    auto duplicateResource=replyFixture(2,77,3,1,"京都",nullptr,2);
    assert(duplicateResource.resourceCount && rejects(duplicateResource.wire));
    auto invalidResource=replyFixture(2,77,3,1,"京都",nullptr,1);
    // Resource type is recorded by the builder; mutate it to an unsupported kind.
    invalidResource.wire[invalidResource.resourceData]=0;
    invalidResource.wire[invalidResource.resourceData+1]=0;
    invalidResource.wire[invalidResource.resourceData+2]=0;
    invalidResource.wire[invalidResource.resourceData+3]=99;
    assert(rejects(invalidResource.wire));
    auto missResources=replyFixture(2,77,3,0,"京都",nullptr,1);
    assert(rejects(missResources.wire));
    auto tooManyResources=replyFixture(2);
    tooManyResources.wire[tooManyResources.resourceCount]=0;
    tooManyResources.wire[tooManyResources.resourceCount+1]=0x0f;
    tooManyResources.wire[tooManyResources.resourceCount+2]=0x42;
    tooManyResources.wire[tooManyResources.resourceCount+3]=0x40;
    assert(rejectsWith(tooManyResources.wire,"too many span-link resources"));
    auto malformed=replyFixture();
    malformed.wire[malformed.wordData]=0xd8;
    malformed.wire[malformed.wordData+1]=0x00;
    assert(rejects(malformed.wire));
    auto tooLarge=reply();
    tooLarge.resize(MaxFrame+5,0);
    tooLarge[0]=0; tooLarge[1]=0x10; tooLarge[2]=0; tooLarge[3]=1;
    assert(rejects(tooLarge));

    Request bad{QuerySpanLink,9,query()};
    bad.payload[3]=2; assert(rejectsRequest(bad));
    bad.payload=queryPayload(3,0); assert(rejectsRequest(bad));
    bad.payload=queryPayload(10); assert(rejectsRequest(bad));
    bad.payload=queryPayload(3,77,257); assert(rejectsRequest(bad));
    bad.payload=queryPayload(3,77,1,0x2a); assert(rejectsRequest(bad));
    bad.payload=queryPayload(3,77,1,0x4eac,true); assert(rejectsRequest(bad));
    assert(rejectsRequest(Request{QuerySpanLink,9,queryPayload(3,91)}));
    assert(!rejectsRequest(Request{QuerySpanLink,9,queryPayload(3,77,1,0x20)}));
    assert(!rejectsRequest(Request{QuerySpanLink,9,queryPayload(3,77,1,0x80)}));
    auto wrongSource=decode(reply());
    wrongSource.spanLink.sourceIndex=4;
    assert(!spanLinkReplyMatches(wrongSource,q,91));
    Reply wrongTypeReply=r; wrongTypeReply.type=DictionarySearchReply;
    assert(!spanLinkReplyMatches(wrongTypeReply,q,91));
    Request wrongType=q; wrongType.type=SearchDictionary;
    assert(!spanLinkReplyMatches(r,wrongType,91));
    Request requestTrailing=q; requestTrailing.payload.push_back(0);
    assert(!spanLinkReplyMatches(r,requestTrailing,91));

    // Existing type-21 request semantics remain unchanged.
    Request old{SearchDictionary,9,{}};
    put(old.payload,1); put(old.payload,2); text(old.payload,"electronic:0"); text(old.payload,"京都");
    const auto oldWire=encode(old,88);
    assert(u32(oldWire.data()+8)==SearchDictionary && u32(oldWire.data()+12)==88);
    old.payload.clear();
    put(old.payload,1); put(old.payload,2); text(old.payload,"electronic:0"); text(old.payload,"分類:地名");
    const auto classificationSearch=encode(old,89);
    assert(u32(classificationSearch.data()+8)==SearchDictionary);
    old.payload.clear();
    put(old.payload,1); put(old.payload,2); text(old.payload,"electronic:0"); text(old.payload,"a:b");
    assert(rejectsRequest(old));
    return 0;
}
