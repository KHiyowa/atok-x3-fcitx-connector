#include "protocol.h"
#include "../ipc/detail_limits.h"
#include <stdexcept>
#include <unordered_set>
#include <set>

namespace atok {
namespace {
bool audio_source_id(const std::string &value) {
    return (value.size()==12 && value.compare(0,11,"electronic:")==0 &&
            value[11]>='0' && value[11]<='9') ||
           (value.size()==11 && value.compare(0,10,"span-only:")==0 &&
            value[10]>='0' && value[10]<='9');
}
}
uint32_t u32(const uint8_t *p) {
    return uint32_t(p[0])<<24 | uint32_t(p[1])<<16 | uint32_t(p[2])<<8 | p[3];
}
void put(Bytes &out, uint32_t v) {
    for (int shift=24; shift>=0; shift-=8) out.push_back(v>>shift);
}
Bytes integers(std::initializer_list<uint32_t> values) {
    Bytes out;
    for (auto v : values) put(out, v);
    return out;
}
void AudioAssembly::clear() { parts_.clear(); totalBytes_=0; failed_=false; }
bool AudioAssembly::append(const AudioChunkData &chunk) {
    auto fail=[this]() { clear(); failed_=true; return false; };
    if (failed_ || !audio_source_id(chunk.dictionaryId) || (chunk.format!=16 && chunk.format!=17) ||
        chunk.total<1 || chunk.total>4194304 || chunk.data.empty() || chunk.data.size()>65536 ||
        chunk.offset>chunk.total || chunk.data.size()>chunk.total-chunk.offset) return fail();
    auto key=std::make_pair(chunk.dictionaryId,chunk.key);
    auto it=parts_.find(key);
    if (it==parts_.end()) {
        if (chunk.offset || totalBytes_>8u*1024u*1024u-chunk.total) return fail();
        Part part; part.format=chunk.format; part.total=chunk.total;
        it=parts_.emplace(std::move(key),std::move(part)).first;
        totalBytes_+=chunk.total;
    }
    auto &part=it->second;
    if (part.format!=chunk.format || part.total!=chunk.total || part.data.size()!=chunk.offset) return fail();
    part.data.insert(part.data.end(),chunk.data.begin(),chunk.data.end());
    return true;
}
bool AudioAssembly::attach(std::vector<DictionaryEntry> &entries) {
    auto fail=[this]() { clear(); failed_=true; return false; };
    if (failed_) return false;
    std::map<std::pair<std::string,uint32_t>,DictionaryResource*> declarations;
    for (auto &entry:entries) for (auto &resource:entry.resources) if (resource.type==3 && (resource.format==16 || resource.format==17))
        if (!declarations.emplace(std::make_pair(entry.id.utf8,resource.key),&resource).second) return fail();
    for (const auto &declaration:declarations) {
        const auto chunk=parts_.find(declaration.first);
        const auto &resource=*declaration.second;
        if (resource.data.empty()) {
            if (chunk==parts_.end() || chunk->second.data.size()!=chunk->second.total ||
                chunk->second.format!=resource.format) return fail();
        } else if (chunk!=parts_.end()) return fail();
    }
    for (const auto &part:parts_) {
        auto found=declarations.find(part.first);
        if (found==declarations.end() || part.second.data.size()!=part.second.total || found->second->format!=part.second.format) return fail();
    }
    for (auto &part:parts_) declarations.at(part.first)->data=std::move(part.second.data);
    clear(); return true;
}
namespace {
// Internal-link words are a single visible word: no ASCII space/control or
// path/markup delimiter. Only the exact nonempty "分類:" prefix may contain a
// colon. U+3000 is data (field padding), so it must survive.
bool dictionary_word_unit(uint32_t cp) {
    return cp>=0x20 && cp!=0x7f && cp!='\\' && cp!='/';
}
bool valid_dictionary_colons(const std::string &word) {
    const auto colon=word.find(':');
    if(colon==std::string::npos) return true;
    return colon==std::string("分類:").size()-1 &&
           word.compare(0,colon+1,"分類:")==0 && colon+1<word.size() &&
           word.find(':',colon+1)==std::string::npos;
}
bool span_link_word_unit(uint32_t cp) {
    return dictionary_word_unit(cp) && cp!='*' && cp!='?' && cp!='"' &&
           cp!='<' && cp!='>' && cp!='|';
}
// Only the canonical electronic:N ids (N = single digit 0..9) cross this wire.
bool dictionary_source_id(const std::string &value) {
    return value.size()==12 && value.compare(0,11,"electronic:")==0 &&
           value[11]>='0' && value[11]<='9';
}
struct Reader {
    const Bytes &data;
    size_t pos=20;
    uint32_t word() {
        if (pos+4>data.size()) throw std::runtime_error("short payload");
        auto result=u32(data.data()+pos); pos+=4; return result;
    }
    Text text(uint32_t *units=nullptr, bool (*unit_ok)(uint32_t)=nullptr) {
        auto count=word();
        if (count>32768 || pos+2*count>data.size()) throw std::runtime_error("invalid text length");
        if (units) *units=count;
        Text out; out.offsets.push_back(0);
        for (uint32_t i=0; i<count; ++i) {
            uint32_t cp=uint32_t(data[pos])<<8 | data[pos+1]; pos+=2;
            if (cp>=0xd800 && cp<=0xdbff) {
                if (++i>=count) throw std::runtime_error("unpaired surrogate");
                auto low=uint32_t(data[pos])<<8 | data[pos+1]; pos+=2;
                if (low<0xdc00 || low>0xdfff) throw std::runtime_error("unpaired surrogate");
                out.offsets.push_back(-1);
                cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);
            } else if (cp>=0xdc00 && cp<=0xdfff) throw std::runtime_error("unpaired surrogate");
            if (!cp) throw std::runtime_error("NUL in text");
            if (unit_ok && !unit_ok(cp)) throw std::runtime_error("invalid text unit");
            if (cp<0x80) out.utf8.push_back(cp);
            else {
                unsigned n=cp<0x800 ? 2 : cp<0x10000 ? 3 : 4;
                out.utf8.push_back((n==2 ? 0xc0 : n==3 ? 0xe0 : 0xf0) | (cp>>(6*(n-1))));
                for (unsigned j=n-1; j>0; --j) out.utf8.push_back(0x80 | ((cp>>(6*(j-1)))&0x3f));
            }
            out.offsets.push_back(out.utf8.size());
        }
        return out;
    }
};
}
Bytes encode(const Request &r, uint32_t id) {
    if (!id || r.payload.size()>MaxFrame-16) throw std::runtime_error("invalid request");
    if ((r.type==AuxGet || r.type==AuxSave || r.type==CreateDicut || r.type==DicutInitial || r.type==DicutSet) && !r.session) throw std::runtime_error("invalid AUX request");
    if (r.type==GetDetail && (!r.session || r.payload.size()!=4 || (u32(r.payload.data())!=1 && u32(r.payload.data())!=2))) throw std::runtime_error("invalid detail request");
    // Fixed narrow ensure request: schema 1 plus the selected ordinal that the
    // worker must still observe. No AUX index, event or string crosses here.
    if (r.type==EnsureDetail && (!r.session || r.payload.size()!=8 || u32(r.payload.data())!=1 ||
        u32(r.payload.data()+4)<1 || u32(r.payload.data()+4)>65535)) throw std::runtime_error("invalid detail ensure request");
    if (r.type==QueryCurrentSpan && (!r.session ||
        !((r.payload.size()==4 && u32(r.payload.data())==1) ||
          (r.payload.size()==8 && u32(r.payload.data())==2 &&
           u32(r.payload.data()+4)==1))))
        throw std::runtime_error("invalid current-span request");
    if (r.type==QueryCurrentSpanCache && (!r.session ||
        (r.payload.size()!=4&&r.payload.size()!=8) ||
        (u32(r.payload.data())!=1 && u32(r.payload.data())!=2) ||
        (r.payload.size()==8 &&
         (u32(r.payload.data())!=2 || (u32(r.payload.data()+4)&~1u)))))
        throw std::runtime_error("invalid current-span cache request");
    if ((r.type==QueryPrediction && (!r.session || r.payload.size()!=4 || u32(r.payload.data())!=2)) ||
        (r.type==SelectPrediction && (!r.session || r.payload.size()!=16 || u32(r.payload.data())!=2 ||
          (!u32(r.payload.data()+4) && !u32(r.payload.data()+8)))))
        throw std::runtime_error("invalid prediction request");
    // Fixed cache-only explanation query: schema 1 and nothing else. No word,
    // AUX index/event, ordinal, revision or other session may be chosen.
    if (r.type==QueryExplain && (!r.session || r.payload.size()!=4 || u32(r.payload.data())!=1))
        throw std::runtime_error("invalid explain request");
    // Explicit dictionary traversal: schema, current ordinal, canonical source
    // id, and one visible word. The source id is an identity token, never an
    // AUX command, index or path.
    if (r.type==SearchDictionary) {
        if (!r.session) throw std::runtime_error("invalid search request");
        Reader in{r.payload,0};
        const auto schema=in.word();
        const auto ordinal=in.word();
        const auto source=in.text();
        uint32_t units=0;
        const auto word=in.text(&units,dictionary_word_unit);
        if ((schema!=1&&schema!=2) || ordinal<1 || ordinal>65535 || in.pos!=r.payload.size() ||
            !dictionary_source_id(source.utf8) || units<1 || units>256 ||
            !valid_dictionary_colons(word.utf8))
            throw std::runtime_error("invalid search request");
    }
    if (r.type==QuerySpanLink) {
        if (!r.session) throw std::runtime_error("invalid span-link request");
        Reader in{r.payload,0};
        const auto schema=in.word(), origin=in.word(), source=in.word();
        if ((schema!=1 && schema!=2) || !origin || origin==id || source>9)
            throw std::runtime_error("invalid span-link request");
        const auto count=schema==1 ? 1u : in.word();
        if ((schema==1 && count!=1) || (schema==2 && (count<2 || count>4)))
            throw std::runtime_error("invalid span-link chain count");
        for (uint32_t i=0;i<count;++i) {
            uint32_t units=0;
            const auto word=in.text(&units,span_link_word_unit);
            if (units<1 || units>256 || !valid_dictionary_colons(word.utf8))
                throw std::runtime_error("invalid span-link word");
        }
        if (in.pos!=r.payload.size()) throw std::runtime_error("invalid span-link framing");
    }
    Bytes out=integers({uint32_t(16+r.payload.size()), 3, r.type, id, r.session});
    out.insert(out.end(), r.payload.begin(), r.payload.end());
    return out;
}
Reply decode(const Bytes &frame) {
    if (frame.size()<20 || u32(frame.data())!=frame.size()-4 ||
        frame.size()-4>MaxFrame || u32(frame.data()+4)!=3)
        throw std::runtime_error("invalid reply frame");
    Reply r; r.type=u32(frame.data()+8); r.request=u32(frame.data()+12); r.session=u32(frame.data()+16);
    if (!r.request) throw std::runtime_error("zero request ID");
    Reader in{frame};
    switch (r.type) {
    case InputQuarantined:
        r.noticeSchema=in.word();
        r.noticeReason=in.word();
        if (r.noticeSchema!=1 || (r.noticeReason!=1 && r.noticeReason!=2))
            throw std::runtime_error("invalid quarantine notice");
        break;
    case Snapshot: {
        auto focused=in.word(), visible=in.word();
        auto &s=r.state; s.focused=focused; s.visible=visible;
        s.total=in.word(); s.ordinal=in.word(); auto count=in.word();
        s.pageOrdinal=in.word(); s.pageStart=in.word(); auto caret=in.word();
        if (focused>1 || visible>1 || s.total>65535 || count>9 ||
            s.ordinal>s.total || s.pageOrdinal>count || s.pageStart>s.total || count>s.total-s.pageStart)
            throw std::runtime_error("invalid snapshot");
        s.preedit=in.text();
        if (caret>=s.preedit.offsets.size() || s.preedit.offsets[caret]<0)
            throw std::runtime_error("invalid caret");
        s.cursor=s.preedit.offsets[caret];
        for (uint32_t i=0; i<count; ++i) s.candidates.push_back(in.text());
        auto feedbackCount=in.word();
        if (feedbackCount+1!=s.preedit.offsets.size()) throw std::runtime_error("invalid feedback count");
        for (uint32_t i=0;i<feedbackCount;++i) {
            auto flags=in.word();
            if (flags>3 || (s.preedit.offsets[i]<0 && (s.feedback.empty() || flags!=s.feedback.back())))
                throw std::runtime_error("invalid feedback flags / surrogate boundary");
            s.feedback.push_back(flags);
        }
        for (uint32_t i=0;i<count;++i) s.comments.push_back(in.text());
        // Optional schema 2 trail. Schema 1 ends after comments and means no
        // per-candidate detail flags. Schema 2 must carry exactly one flag per
        // candidate and only defined bits (currently bit0).
        if (in.pos<frame.size()) {
            auto trail=in.word();
            if (trail!=2 && trail!=3) throw std::runtime_error("unsupported snapshot schema");
            auto flagCount=in.word();
            if (flagCount!=count) throw std::runtime_error("invalid detail flag count");
            for (uint32_t i=0;i<flagCount;++i) {
                auto flags=in.word();
                if (flags&~3u) throw std::runtime_error("unknown detail flag bits");
                s.detailFlags.push_back(flags);
            }
            if(trail==3) {
                const auto actions=in.word(); if(actions>32)throw std::runtime_error("too many window actions");
                uint64_t previous=0;
                for(uint32_t i=0;i<actions;++i) {
                    SnapshotData::WindowAction a;
                    // Read hi/lo in explicit statements so the wire order does
                    // not depend on unspecified operand evaluation order.
                    const auto sequenceHi=in.word();
                    const auto sequenceLo=in.word();
                    a.sequence=(uint64_t(sequenceHi)<<32)|sequenceLo;
                    a.family=in.word();a.kind=in.word();a.origin=in.word();
                    a.selectedDictionaryId=in.text().utf8;
                    if(!a.sequence||a.sequence<=previous||a.family<1||a.family>2||a.kind<1||a.kind>3||a.origin<1||a.origin>3)
                        throw std::runtime_error("invalid window action");
                    if(!a.selectedDictionaryId.empty() &&
                       (a.selectedDictionaryId.size()!=12 || a.selectedDictionaryId.compare(0,11,"electronic:") ||
                        a.selectedDictionaryId[11]<'0' || a.selectedDictionaryId[11]>'9'))
                        throw std::runtime_error("invalid selected dictionary id");
                    previous=a.sequence;s.windowActions.push_back(std::move(a));
                }
            }
        }
        break;
    }
    case Commit: r.text=in.text(); break;
    case Forward:
        for (auto &v : r.key) { v=in.word(); if (v>65535) throw std::runtime_error("invalid key"); }
        if (r.key[1]>=0xd800 && r.key[1]<=0xdfff) throw std::runtime_error("surrogate key");
        break;
    case Error: case Done:
        r.code=in.word();
        if (r.code>5 || (r.type==Error && !r.code)) throw std::runtime_error("invalid error code");
        break;
    case AuxReply: {
        // Public-data AUX schema: index, integer count, string count, integers,
        // then UTF-16BE strings each prefixed with a code-unit count.
        auto index=in.word(), ni=in.word(), ns=in.word();
        (void)index;
        if (ni>4096 || ns>4096 || in.pos>frame.size() || uint64_t(ni)*4>frame.size()-in.pos)
            throw std::runtime_error("invalid AUX reply counts");
        for (uint32_t i=0;i<ni;++i) in.word();
        for (uint32_t i=0;i<ns;++i) {
            const auto units=in.word();
            if (units>32768 || in.pos>frame.size() || uint64_t(units)*2>frame.size()-in.pos)
                throw std::runtime_error("invalid AUX reply string");
            uint32_t high=0;
            for (uint32_t j=0;j<units;++j) {
                uint32_t c=uint32_t(frame[in.pos])<<8|frame[in.pos+1]; in.pos+=2;
                if (!c || (c>=0xdc00 && c<=0xdfff && !high) || (high && (c<0xdc00 || c>0xdfff)))
                    throw std::runtime_error("invalid AUX UTF-16");
                high=c>=0xd800 && c<=0xdbff;
            }
            if (high) throw std::runtime_error("unpaired AUX surrogate");
        }
        r.opaqueBytes.assign(frame.begin()+20,frame.end());
        break;
    }
    case DetailReply: {
        auto schema=in.word(); auto kind=in.word(); auto ordinal=in.word();
        if ((schema!=1 && schema!=2) || kind>2 ||
            ((kind==0 || kind==2) ? ordinal!=0 : (ordinal==0 || ordinal>65535)) ||
            (kind==2 && schema!=2)) throw std::runtime_error("invalid detail header");
        r.detail.kind=kind; r.detail.ordinal=ordinal;
        r.detail.title=in.text(); r.detail.dictionaryId=in.text(); r.detail.body=in.text();
        if (kind==0) {
            if (!r.detail.title.utf8.empty() || !r.detail.dictionaryId.utf8.empty() || !r.detail.body.utf8.empty()) throw std::runtime_error("invalid empty detail");
        } else if (kind==1) {
            if (r.detail.title.utf8.empty() || r.detail.body.utf8.empty() || !r.detail.dictionaryId.utf8.empty()) throw std::runtime_error("invalid homonym detail");
        } else {
            /* Explicit complete suppression: no identity or body may travel. */
            if (!r.detail.title.utf8.empty() || !r.detail.dictionaryId.utf8.empty() || !r.detail.body.utf8.empty()) throw std::runtime_error("invalid suppressed detail");
        }
        if(schema==2) {
            const auto count=in.word();
            if(count>ATOK_HOMONYM_MAX || (kind==1 ? count==0 : count!=0)) throw std::runtime_error("invalid homonym count");
            bool selected=false;
            for(uint32_t i=0;i<count;++i) { HomonymEntry e; e.title=in.text(); e.body=in.text(); if(e.title.utf8.empty()||e.body.utf8.empty()) throw std::runtime_error("empty homonym entry"); if(e.title.utf8==r.detail.title.utf8 && e.body.utf8==r.detail.body.utf8) selected=true; r.detail.homonyms.push_back(std::move(e)); }
            if(kind==1 && !selected) throw std::runtime_error("selected homonym missing");
        }
        break;
    }
    case DictionariesReply: case CurrentSpanReply: case CurrentSpanCacheReply: {
        if (r.type==CurrentSpanCacheReply && !r.session)
            throw std::runtime_error("invalid current-span cache session");
        const auto schema=in.word();
        const bool span=r.type==CurrentSpanReply || r.type==CurrentSpanCacheReply;
        r.dictionaries.schema=schema;
        r.dictionaries.ordinal=span ? 0 : in.word();
        if ((r.type==CurrentSpanReply && schema!=1) ||
            (r.type==CurrentSpanCacheReply && schema!=1 && schema!=2) ||
            (r.type==DictionariesReply && schema!=1&&schema!=2) ||
            (!span && (!r.dictionaries.ordinal || r.dictionaries.ordinal>65535)))
            throw std::runtime_error("invalid dictionaries header");
        r.dictionaries.title=in.text();
        if (r.dictionaries.title.utf8.empty()) throw std::runtime_error("empty dictionaries title");
        if (r.type==CurrentSpanCacheReply && schema==2) {
            r.dictionaries.selectedIndex=in.word();
            const auto count=in.word();
            if (!count || count>10 || r.dictionaries.selectedIndex>=count)
                throw std::runtime_error("invalid schema-2 current-span selection");
            std::unordered_set<std::string> ids;
            for (uint32_t i=0;i<count;++i) {
                DictionaryEntry entry;
                entry.id=in.text(); entry.name=in.text(); entry.body=in.text();
                const std::string expected="span-only:"+std::to_string(i);
                if (entry.id.utf8!=expected || entry.name.utf8.empty() ||
                    entry.body.utf8.empty() || !ids.insert(entry.id.utf8).second)
                    throw std::runtime_error("invalid schema-2 current-span entry");
                const auto state=in.word(), resourceCount=in.word(), omitted=in.word();
                if (state>2 || (state==0 && (resourceCount || omitted)) ||
                    (state==1 && omitted) || (state==2 && !omitted))
                    throw std::runtime_error("invalid schema-2 current-span resource state");
                r.dictionaries.resourceStates.push_back(state);
                r.dictionaries.resourceCounts.push_back(resourceCount);
                r.dictionaries.omittedCounts.push_back(omitted);
                if (resourceCount>(frame.size()-in.pos)/20)
                    throw std::runtime_error("too many schema-2 current-span resources");
                std::set<std::pair<uint32_t,uint32_t>> keys;
                bool hasBase=false;
                for (uint32_t j=0;j<resourceCount;++j) {
                    DictionaryResource x;
                    x.type=in.word(); x.key=in.word(); x.format=in.word();
                    if (!((x.type==1&&x.key<=255)||(x.type==2&&x.key>=1&&x.key<=3)||
                          x.type==3||(x.type==4&&x.key==0)) ||
                        !keys.emplace(x.type,x.key).second)
                        throw std::runtime_error("invalid schema-2 current-span resource key");
                    if (x.type==4 && x.key==0) hasBase=true;
                    x.text=in.text();
                    const auto n=in.word();
                    if (n>frame.size()-in.pos) throw std::runtime_error("invalid schema-2 resource blob");
                    x.data.assign(frame.begin()+in.pos,frame.begin()+in.pos+n); in.pos+=n;
                    const bool audio=x.type==3 && (x.format==16 || x.format==17);
                    const bool textResource=x.type==1 || x.type==2 || x.type==4;
                    if ((textResource && (x.format!=0 || !x.data.empty())) ||
                        (x.type==3 && (x.format==0 || !x.text.utf8.empty() ||
                                      (audio ? !x.data.empty() : x.data.empty()))))
                        throw std::runtime_error("invalid schema-2 current-span resource format");
                    entry.resources.push_back(std::move(x));
                }
                if ((state==0 && resourceCount!=0) || (state==1 && resourceCount==0))
                    throw std::runtime_error("invalid schema-2 current-span resource count");
                if (state==1 && !hasBase)
                    throw std::runtime_error("complete schema-2 current-span resources lack BASE");
                r.dictionaries.entries.push_back(std::move(entry));
            }
            if (in.pos!=frame.size()) throw std::runtime_error("trailing schema-2 current-span bytes");
            break;
        }
        const auto count=in.word();
        if (count>10) throw std::runtime_error("too many dictionaries");
        std::unordered_set<std::string> ids;
        for (uint32_t i=0;i<count;++i) {
            DictionaryEntry entry;
            entry.id=in.text(); entry.name=in.text(); entry.body=in.text();
            if (entry.id.utf8.empty() || entry.name.utf8.empty() || entry.body.utf8.empty() ||
                !ids.insert(entry.id.utf8).second)
                throw std::runtime_error("invalid dictionary entry");
            if (r.type==CurrentSpanCacheReply && !dictionary_source_id(entry.id.utf8))
                throw std::runtime_error("invalid current-span cache dictionary id");
            if(schema==2 || span) {
                const auto rc=in.word(); if(in.pos>frame.size() || rc>(frame.size()-in.pos)/20) throw std::runtime_error("too many dictionary resources");
                std::set<std::pair<uint32_t,uint32_t>> keys;
                for(uint32_t j=0;j<rc;++j) {
                    DictionaryResource x; x.type=in.word();x.key=in.word();x.format=in.word();
                    if(!((x.type==1&&x.key<=255)||(x.type==2&&x.key>=1&&x.key<=3)||(x.type==3)||(x.type==4&&x.key==0)) || !keys.emplace(x.type,x.key).second) throw std::runtime_error("invalid dictionary resource key");
                    x.text=in.text(); const auto n=in.word();
                    if(in.pos>frame.size() || n>frame.size()-in.pos) throw std::runtime_error("invalid dictionary resource blob");
                    x.data.assign(frame.begin()+in.pos,frame.begin()+in.pos+n); in.pos+=n;
                    const bool textResource=x.type==1 || x.type==2 || x.type==4;
                    if((textResource && (x.format!=0 || !x.data.empty())) ||
                       (x.type==3 && (!x.text.utf8.empty() || (x.format==0 && !x.data.empty()))))
                        throw std::runtime_error("invalid dictionary resource format");
                    entry.resources.push_back(std::move(x));
                }
            }
            r.dictionaries.entries.push_back(std::move(entry));
        }
        break;
    }
    case DictionarySearchReply: {
        const auto schema=in.word();
        r.dictionarySearch.ordinal=in.word();
        if ((schema!=1 && schema!=2) || !r.dictionarySearch.ordinal || r.dictionarySearch.ordinal>65535)
            throw std::runtime_error("invalid search reply header");
        uint32_t headwordUnits=0;
        r.dictionarySearch.headword=in.text(&headwordUnits,dictionary_word_unit);
        auto &entry=r.dictionarySearch.entry;
        entry.id=in.text(); entry.name=in.text(); entry.body=in.text();
        // The headword echoes the request word, so it carries the same 1..256
        // unit bound and visible-word policy.
        if (headwordUnits<1 || headwordUnits>256 ||
            !valid_dictionary_colons(r.dictionarySearch.headword.utf8))
            throw std::runtime_error("invalid search headword");
        // A miss is a successful answer with every entry field empty. A hit
        // must be complete; no partially populated entry is accepted.
        const bool empty=entry.id.utf8.empty()&&entry.name.utf8.empty()&&entry.body.utf8.empty();
        const bool full=!entry.id.utf8.empty()&&!entry.name.utf8.empty()&&!entry.body.utf8.empty();
        if (!empty && !full) throw std::runtime_error("incomplete search entry");
        if (full && !dictionary_source_id(entry.id.utf8))
            throw std::runtime_error("invalid search dictionary id");
        if(schema==2) {
            const auto count=in.word(); if(in.pos>frame.size() || count>(frame.size()-in.pos)/20) throw std::runtime_error("too many dictionary resources");
            std::set<std::pair<uint32_t,uint32_t>> keys;
            for(uint32_t j=0;j<count;++j) { DictionaryResource x; x.type=in.word();x.key=in.word();x.format=in.word(); if(!((x.type==1&&x.key<=255)||(x.type==2&&x.key>=1&&x.key<=3)||(x.type==3)||(x.type==4&&x.key==0))||!keys.emplace(x.type,x.key).second)throw std::runtime_error("invalid dictionary resource key"); x.text=in.text();auto n=in.word();if(in.pos>frame.size()||n>frame.size()-in.pos)throw std::runtime_error("invalid dictionary resource blob");x.data.assign(frame.begin()+in.pos,frame.begin()+in.pos+n);in.pos+=n;const bool textResource=x.type==1||x.type==2||x.type==4;if((textResource&&(x.format!=0||!x.data.empty()))||(x.type==3&&(!x.text.utf8.empty()||(x.format==0&&!x.data.empty()))))throw std::runtime_error("invalid dictionary resource format");entry.resources.push_back(std::move(x)); }
        }
        break;
    }
    case SpanLinkReply: {
        const auto schema=in.word(), origin=in.word(), source=in.word(), result=in.word();
        uint32_t wordUnits=0;
        if ((schema!=1 && schema!=2) || !origin || origin==r.request || source>9 || result>1)
            throw std::runtime_error("invalid span-link reply header");
        r.spanLink.originRequest=origin;
        r.spanLink.sourceIndex=source;
        r.spanLink.word=in.text(&wordUnits,span_link_word_unit);
        if (!wordUnits || wordUnits>256 || !valid_dictionary_colons(r.spanLink.word.utf8))
            throw std::runtime_error("invalid span-link word");
        auto &entry=r.spanLink.entry;
        entry.id=in.text(); entry.name=in.text(); entry.body=in.text();
        const bool empty=entry.id.utf8.empty() && entry.name.utf8.empty() && entry.body.utf8.empty();
        const bool full=!entry.id.utf8.empty() && !entry.name.utf8.empty() && !entry.body.utf8.empty();
        if ((result==0 && !empty) || (result==1 && !full) ||
            (full && !dictionary_source_id(entry.id.utf8)))
            throw std::runtime_error("invalid span-link result/identity");
        if (schema==2) {
            const auto count=in.word();
            if (count>(frame.size()-in.pos)/20) throw std::runtime_error("too many span-link resources");
            std::set<std::pair<uint32_t,uint32_t>> keys;
            for (uint32_t j=0;j<count;++j) {
                DictionaryResource x;
                x.type=in.word(); x.key=in.word(); x.format=in.word();
                if (!((x.type==1&&x.key<=255)||(x.type==2&&x.key>=1&&x.key<=3)||
                      x.type==3||(x.type==4&&x.key==0)) ||
                    !keys.emplace(x.type,x.key).second)
                    throw std::runtime_error("invalid span-link resource key");
                x.text=in.text();
                const auto n=in.word();
                if (n>frame.size()-in.pos) throw std::runtime_error("invalid span-link resource blob");
                x.data.assign(frame.begin()+in.pos,frame.begin()+in.pos+n); in.pos+=n;
                const bool textResource=x.type==1 || x.type==2 || x.type==4;
                if ((textResource && (x.format!=0 || !x.data.empty())) ||
                    (x.type==3 && (!x.text.utf8.empty() ||
                                   (x.format==0 && !x.data.empty()))))
                    throw std::runtime_error("invalid span-link resource format");
                entry.resources.push_back(std::move(x));
            }
            if (!result && count) throw std::runtime_error("resources on span-link miss");
        }
        break;
    }
    case AudioChunk: {
        if (!r.session) throw std::runtime_error("invalid audio session");
        const auto schema=in.word();
        auto id=in.text();
        r.audioChunk.dictionaryId=std::move(id.utf8);
        r.audioChunk.key=in.word(); r.audioChunk.format=in.word(); r.audioChunk.total=in.word();
        r.audioChunk.offset=in.word(); const auto count=in.word();
        if (schema!=1 || !audio_source_id(r.audioChunk.dictionaryId) ||
            (r.audioChunk.format!=16 && r.audioChunk.format!=17) || r.audioChunk.total<1 || r.audioChunk.total>4194304 ||
            count<1 || count>65536 || r.audioChunk.offset>r.audioChunk.total || count>r.audioChunk.total-r.audioChunk.offset ||
            count!=frame.size()-in.pos) throw std::runtime_error("invalid audio chunk");
        r.audioChunk.data.assign(frame.begin()+in.pos,frame.end()); in.pos=frame.size();
        break;
    }
    case PredictionReply: {
        if (in.word()!=2) throw std::runtime_error("invalid prediction schema");
        r.prediction.revisionHi=in.word(); r.prediction.revisionLo=in.word();
        const auto visible=in.word();
        if (visible>1 || (!r.prediction.revisionHi && !r.prediction.revisionLo && visible))
            throw std::runtime_error("invalid prediction revision");
        r.prediction.visible=visible;
        r.prediction.count=in.word(); r.prediction.cursor=in.word(); r.prediction.kind=in.word();
        if (r.prediction.count>8 || r.prediction.kind>2 ||
            (!visible && (r.prediction.count || r.prediction.cursor || r.prediction.kind || r.prediction.revisionHi || r.prediction.revisionLo)) ||
             (visible && (!r.prediction.count || r.prediction.cursor>r.prediction.count ||
                           (r.prediction.cursor==0 && r.prediction.count!=1) ||
                          (r.prediction.kind!=1 && r.prediction.kind!=2) || (!r.prediction.revisionHi&&!r.prediction.revisionLo))))
            throw std::runtime_error("invalid prediction text");
        for(uint32_t i=0;i<r.prediction.count;++i) {
            auto text=in.text();
            if(text.utf8.empty()) throw std::runtime_error("empty prediction candidate");
            r.prediction.candidates.push_back(std::move(text));
        }
        break;
    }
    case ExplainReply: {
        // schema 1 only. A hidden answer is a normal "no explanation" result,
        // never an error; a visible answer carries at most 16 typed lines whose
        // span mask has exactly the body's UTF-16 length. The connector bounds
        // below are local safety limits, not product maxima.
        if (in.word()!=1) throw std::runtime_error("invalid explain schema");
        const auto revisionHi=in.word(), revisionLo=in.word();
        const auto visible=in.word(), count=in.word();
        if (visible>1) throw std::runtime_error("invalid explain visibility");
        if (!visible) {
            if (revisionHi || revisionLo || count) throw std::runtime_error("invalid hidden explain state");
        } else if ((!revisionHi && !revisionLo) || count<1 || count>16) {
            throw std::runtime_error("invalid explain header");
        }
        r.explain.revision=uint64_t(revisionHi)<<32 | revisionLo;
        r.explain.visible=visible;
        r.explain.preedit=in.text().utf8;
        uint32_t totalUnits=0;
        for (uint32_t i=0;i<count;++i) {
            ExplainLine line;
            line.type=in.word();
            if (line.type!=0 && line.type!=2 && line.type!=3 && line.type!=4)
                throw std::runtime_error("invalid explain line type");
            line.text=in.text();
            if (line.text.utf8.empty()) throw std::runtime_error("empty explain line");
            const auto units=static_cast<uint32_t>(line.text.offsets.size()-1);
            if (units>4096) throw std::runtime_error("explain line too long");
            totalUnits+=units;
            if (totalUnits>16384) throw std::runtime_error("explain text too long");
            auto spans=in.text();
            if (spans.offsets.size()!=line.text.offsets.size())
                throw std::runtime_error("explain span length mismatch");
            for (char c:spans.utf8)
                if (c!='0' && c!='1') throw std::runtime_error("invalid explain span unit");
            for (size_t unit=0;unit+1<line.text.offsets.size();++unit)
                if (line.text.offsets[unit+1]<0 && spans.utf8[unit]!=spans.utf8[unit+1])
                    throw std::runtime_error("explain span splits surrogate pair");
            line.spans=std::move(spans.utf8);
            r.explain.lines.push_back(std::move(line));
        }
        break;
    }
    default: throw std::runtime_error("unknown reply");
    }
    if (in.pos!=frame.size()) throw std::runtime_error("trailing payload");
    return r;
}

bool spanLinkReplyMatches(const Reply &reply, const Request &request, uint32_t requestId) {
    if (request.type!=QuerySpanLink || reply.type!=SpanLinkReply ||
        !request.session || !requestId || reply.request!=requestId ||
        reply.session!=request.session) return false;
    try {
        Reader in{request.payload,0};
        const auto schema=in.word();
        if (schema!=1 && schema!=2) return false;
        const auto origin=in.word();
        if (!origin || origin==requestId) return false;
        const auto source=in.word();
        if (source>9) return false;
        const auto count=schema==1 ? 1u : in.word();
        if ((schema==1 && count!=1) || (schema==2 && (count<2 || count>4))) return false;
        Text word;
        for (uint32_t i=0;i<count;++i) {
            uint32_t units=0;
            auto current=in.text(&units,span_link_word_unit);
            if (units<1 || units>256 || !valid_dictionary_colons(current.utf8)) return false;
            if (i+1==count) word=std::move(current);
        }
        if (in.pos!=request.payload.size()) return false;
        return reply.spanLink.originRequest==origin &&
               reply.spanLink.sourceIndex==source &&
               reply.spanLink.word.utf8==word.utf8;
    } catch (...) {
        return false;
    }
}

Reply decodeDetailSettingsAuxReply(const Bytes &frame) {
    if (frame.size()<20 || u32(frame.data())!=frame.size()-4 ||
        frame.size()-4>MaxFrame || u32(frame.data()+4)!=3 ||
        u32(frame.data()+8)!=AuxReply)
        throw std::runtime_error("invalid detail-settings AUX frame");
    Reply r;
    r.type=AuxReply;
    r.request=u32(frame.data()+12);
    r.session=u32(frame.data()+16);
    if (!r.request) throw std::runtime_error("zero detail-settings request ID");
    r.opaqueBytes.assign(frame.begin()+20,frame.end());
    return r;
}
Reply decodeCandidateKeyAuxReply(const Bytes &frame) {
    if (frame.size()<20 || u32(frame.data())!=frame.size()-4 ||
        frame.size()-4>MaxFrame || u32(frame.data()+4)!=3 ||
        u32(frame.data()+8)!=AuxReply)
        throw std::runtime_error("invalid candidate-key AUX frame");
    Reply r;
    r.type=AuxReply; r.request=u32(frame.data()+12); r.session=u32(frame.data()+16);
    if (!r.request) throw std::runtime_error("zero candidate-key request ID");
    r.opaqueBytes.assign(frame.begin()+20,frame.end());
    return r;
}
} // namespace atok
