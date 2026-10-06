#include "protocol.h"
#include <stdexcept>

namespace atok {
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
Bytes encode(const Request &r, uint32_t id) {
    if (!id || r.payload.size()>MaxFrame-16) throw std::runtime_error("invalid request");
    Bytes out=integers({uint32_t(16+r.payload.size()), 3, r.type, id, r.session});
    out.insert(out.end(), r.payload.begin(), r.payload.end());
    return out;
}
namespace {
struct Reader {
    const Bytes &data;
    size_t pos=20;
    uint32_t word() {
        if (pos+4>data.size()) throw std::runtime_error("short payload");
        auto result=u32(data.data()+pos); pos+=4; return result;
    }
    Text text() {
        auto count=word();
        if (count>32768 || pos+2*count>data.size()) throw std::runtime_error("invalid text length");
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
Reply decode(const Bytes &frame) {
    if (frame.size()<20 || u32(frame.data())!=frame.size()-4 ||
        frame.size()-4>MaxFrame || u32(frame.data()+4)!=3)
        throw std::runtime_error("invalid reply frame");
    Reply r; r.type=u32(frame.data()+8); r.request=u32(frame.data()+12); r.session=u32(frame.data()+16);
    if (!r.request) throw std::runtime_error("zero request ID");
    Reader in{frame};
    switch (r.type) {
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
        break;
    }
    case Commit: r.text=in.text(); break;
    case SettingsSnapshot: {
        auto revision=in.word(), count=in.word();
        if (!revision || !count || count>64) throw std::runtime_error("invalid settings snapshot");
        for (uint32_t i=0;i<count;++i) {
            std::array<std::string,3> fields;
            for (int j=0;j<3;++j) {
                auto text=in.text();
                if (text.offsets.size()>257) throw std::runtime_error("oversized settings text");
                fields[j]=text.utf8;
            }
            if (fields[0]=="入力・変換" && fields[1]=="漢字入力モード") {
                if (fields[2]=="カナ漢") r.kanaMode=true;
                else if (fields[2]=="Ｒ漢") r.kanaMode=false;
            }
            auto choices=in.word();
            if (!choices || choices>6) throw std::runtime_error("invalid enum count");
            for (uint32_t j=0;j<choices;++j) { in.word(); in.text(); }
        }
        r.payload.assign(frame.begin()+20,frame.end());
        break;
    }
    case Forward:
        for (auto &v : r.key) { v=in.word(); if (v>65535) throw std::runtime_error("invalid key"); }
        if (r.key[1]>=0xd800 && r.key[1]<=0xdfff) throw std::runtime_error("surrogate key");
        break;
    case Error: case Done:
        r.code=in.word();
        if (r.code>7 || (r.type==Error && !r.code)) throw std::runtime_error("invalid error code");
        break;
    default: throw std::runtime_error("unknown reply");
    }
    if (in.pos!=frame.size()) throw std::runtime_error("trailing payload");
    return r;
}
} // namespace atok
