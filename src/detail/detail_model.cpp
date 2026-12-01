#include "detail_model.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>

namespace atok::detail {
namespace {
constexpr std::size_t maxMarkup = 262144;
// Native GetIndentWidth stores raw dialog units. Missing or empty I-level
// definitions fall back to g_nDefIndentSize = {4, 8, 12} DLU; every consumer
// multiplies by GetDialogBaseUnits().LOWORD, which is the constant 8 here.
constexpr unsigned defaultIndentDlu[3] = {4, 8, 12};
constexpr unsigned dialogBaseUnit = 8;

void validateUtf8(const std::string &s) {
    for (std::size_t i = 0; i < s.size();) {
        unsigned char c = static_cast<unsigned char>(s[i]);
        std::size_t n = c < 0x80 ? 1 : (c >= 0xc2 && c <= 0xdf ? 2 : (c >= 0xe0 && c <= 0xef ? 3 : (c >= 0xf0 && c <= 0xf4 ? 4 : 0)));
        if (!n || i + n > s.size()) throw std::invalid_argument("invalid UTF-8");
        for (std::size_t j = 1; j < n; ++j)
            if ((static_cast<unsigned char>(s[i+j]) & 0xc0) != 0x80) throw std::invalid_argument("invalid UTF-8");
        if ((n == 3 && c == 0xe0 && static_cast<unsigned char>(s[i+1]) < 0xa0) ||
            (n == 3 && c == 0xed && static_cast<unsigned char>(s[i+1]) >= 0xa0) ||
            (n == 4 && c == 0xf0 && static_cast<unsigned char>(s[i+1]) < 0x90) ||
            (n == 4 && c == 0xf4 && static_cast<unsigned char>(s[i+1]) >= 0x90)) throw std::invalid_argument("invalid UTF-8");
        i += n;
    }
}
std::string escape(const std::string &s) {
    std::string o;
    for (char c : s) switch (c) { case '&': o += "&amp;"; break; case '<': o += "&lt;"; break; case '>': o += "&gt;"; break; case '"': o += "&quot;"; break; case '\'': o += "&#39;"; break; default: o += c; }
    return o;
}
std::string decodeEntitiesOnce(const std::string &s) {
    std::string out;
    for (std::size_t i=0;i<s.size();) {
        if (s[i]=='&') {
            const auto end=s.find(';',i+1);
            if(end!=std::string::npos && end-i<=10) {
                const auto entity=s.substr(i,end-i+1);
                if(entity=="&amp;") {out+='&';i=end+1;continue;}
                if(entity=="&lt;") {out+='<';i=end+1;continue;}
                if(entity=="&gt;") {out+='>';i=end+1;continue;}
                if(entity=="&quot;") {out+='\"';i=end+1;continue;}
                if(entity=="&apos;" || entity=="&#39;") {out+='\'';i=end+1;continue;}
            }
        }
        out+=s[i++];
    }
    return out;
}
std::string lower(std::string value) { for(char &c:value)c=static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return value; }
std::string unsupportedTag(const std::string &name) { return "<span style=\"color: #8b0000\">[unsupported: "+escape(name)+"]</span>"; }

// Raw dictionary definitions are single tags. Native resources terminate them
// with '>' or '/>'; a '>' inside a quoted value is data, not the terminator.
std::size_t definitionTagEnd(const std::string &s, std::size_t start) {
    char quote=0;
    for(std::size_t i=start;i<s.size();++i) {
        if(quote) { if(s[i]==quote) quote=0; }
        else if(s[i]=='\''||s[i]=='"') quote=s[i];
        else if(s[i]=='>') return i;
    }
    return std::string::npos;
}

using Attributes = std::map<std::string, std::string>;
bool parseAttributes(const std::string &tag, std::size_t pos, Attributes &attrs, std::size_t end = std::string::npos) {
    if (end > tag.size()) end = tag.size();
    while (pos < end) {
        while (pos < end && std::isspace(static_cast<unsigned char>(tag[pos]))) ++pos;
        if (pos == end) return true;
        if (tag[pos] == '/') {
            // Only whitespace may follow a self-closing slash; attributes
            // hidden after it are malformed, not ignorable.
            while (pos < end && (std::isspace(static_cast<unsigned char>(tag[pos])) || tag[pos] == '/')) ++pos;
            return pos == end;
        }
        const auto start = pos;
        while (pos < end && (std::isalnum(static_cast<unsigned char>(tag[pos])) || tag[pos]=='-' || tag[pos]=='_')) ++pos;
        if (start == pos) return false;
        auto key = lower(tag.substr(start, pos-start));
        while (pos < end && std::isspace(static_cast<unsigned char>(tag[pos]))) ++pos;
        if (pos == end || tag[pos++] != '=') return false;
        while (pos < end && std::isspace(static_cast<unsigned char>(tag[pos]))) ++pos;
        if (pos == end) return false;
        std::string value;
        if (tag[pos] == '\'' || tag[pos] == '"') {
            const char q = tag[pos++];
            const auto valueEnd = tag.find(q, pos);
            if (valueEnd == std::string::npos || valueEnd >= end) return false;
            value = tag.substr(pos, valueEnd-pos); pos = valueEnd+1;
        } else {
            const auto startValue=pos;
            while (pos<end&&!std::isspace(static_cast<unsigned char>(tag[pos]))&&tag[pos]!='/') ++pos;
            if(startValue==pos)return false;
            value=tag.substr(startValue,pos-startValue);
        }
        if (!attrs.emplace(key, value).second) return false;
    }
    return true;
}
bool decimal(const std::string &s, unsigned &v) {
    if (s.empty()) return false;
    unsigned n=0;
    for(unsigned char c:s) { if(c<'0'||c>'9'||n>(std::numeric_limits<unsigned>::max()-(c-'0'))/10)return false; n=n*10+(c-'0'); }
    v=n; return true;
}
// Indent definitions accept full-width digits as a compatibility extension.
// This is deliberately separate from decimal(): other numeric attributes keep
// their ASCII-only contract. Each byte must be part of an ASCII digit or a
// well-formed U+FF10..U+FF19, and the whole value must be one number.
bool indentDecimal(const std::string &s, unsigned &v) {
    if (s.empty()) return false;
    unsigned n=0;
    for(std::size_t i=0;i<s.size();) {
        const unsigned char c=static_cast<unsigned char>(s[i]);
        unsigned digit=0; std::size_t width=0;
        if(c>='0'&&c<='9') {digit=c-'0';width=1;}
        else if(c==0xef) {
            if(i+2>=s.size())return false;
            const unsigned char c1=static_cast<unsigned char>(s[i+1]);
            const unsigned char c2=static_cast<unsigned char>(s[i+2]);
            if(c1!=0xbc||c2<0x90||c2>0x99)return false;
            digit=c2-0x90;width=3;
        }
        else return false;
        if(n>(std::numeric_limits<unsigned>::max()-digit)/10)return false;
        n=n*10+digit;i+=width;
    }
    v=n; return true;
}
bool styleKeyAllowed(const std::string &key) {
    static const std::set<std::string> allowed={"color","background-color","font-size","font-weight","font-style","text-decoration","vertical-align","text-indent","font-family"};
    return allowed.count(key)!=0;
}
// Native treats a bare or px-suffixed size as direct device units; only an
// explicit pt suffix requests point conversion.
bool fontSizeValue(const std::string &value, unsigned &size, bool &points) {
    if(value.empty())return false;
    auto text=lower(value);
    points=false;
    if(text.size()>2&&text.compare(text.size()-2,2,"pt")==0){points=true;text.resize(text.size()-2);}
    else if(text.size()>2&&text.compare(text.size()-2,2,"px")==0){text.resize(text.size()-2);}
    if(!decimal(text,size)||size==0||size>256)return false;
    return true;
}
// An EXT entry starts as a copy of BASE. Known attributes with an empty value
// are skipped by native, so they keep the inherited value. Unknown names are
// diagnostics even when empty, never silently inherited.
bool effectiveStyle(const Attributes &definition, const Attributes *base, Attributes &out) {
    out=base?*base:Attributes{};
    for(const auto &kv:definition) {
        if(!styleKeyAllowed(kv.first))return false;
        if(kv.second.empty())continue;
        out[kv.first]=kv.second;
    }
    if(base) {
        // EXT keeps BASE's point-unit flag. Bare/px values never clear it;
        // only an explicit pt sets it. Normalise the effective value before
        // the vertical-align block, which later replaces it unconditionally.
        bool inheritedPoints=false;
        auto inheritedSize=base->find("font-size");
        if(inheritedSize!=base->end()) {
            unsigned ignored=0; bool points=false;
            if(fontSizeValue(inheritedSize->second,ignored,points)) inheritedPoints=points;
        }
        auto definedSize=definition.find("font-size");
        if(definedSize!=definition.end()&&!definedSize->second.empty()) {
            unsigned size=0; bool points=false;
            if(fontSizeValue(definedSize->second,size,points))
                out["font-size"]=std::to_string(size)+((points||inheritedPoints)?"pt":"px");
        }
        auto align=definition.find("vertical-align");
        if(align!=definition.end()) {
            const auto value=lower(align->second);
            if(value=="super"||value=="sub") {
                unsigned size=0; bool points=false;
                // v-align discards the descendant's own size and copies
                // half the inherited BASE size plus BASE's unit flag.
                if(inheritedSize!=base->end()&&fontSizeValue(inheritedSize->second,size,points)&&size>=2)
                    out["font-size"]=std::to_string(size/2)+(points?"pt":"px");
            }
        }
    }
    return true;
}
bool resourceDecimal(const std::string &s, std::uint32_t &v) {
    if (s.empty()) return false;
    bool negative = s[0] == '-';
    std::size_t pos = negative ? 1 : 0;
    if (pos == s.size()) return false;
    std::uint64_t n=0;
    const std::uint64_t limit=negative ? 2147483648ULL : 4294967295ULL;
    for(;pos<s.size();++pos) {
        unsigned char c=static_cast<unsigned char>(s[pos]);
        if(c<'0'||c>'9'||n>(limit-(c-'0'))/10)return false;
        n=n*10+(c-'0');
    }
    v=negative ? static_cast<std::uint32_t>(static_cast<std::int32_t>(-static_cast<std::int64_t>(n))) : static_cast<std::uint32_t>(n);
    return true;
}
bool imageFormat(const std::vector<unsigned char> &data, std::string &format) {
    if(data.size()>=6 && data[0]=='G' && data[1]=='I' && data[2]=='F' && data[3]=='8' &&
       ((data[4]=='7'&&data[5]=='a')||(data[4]=='9'&&data[5]=='a'))) { format="GIF"; return true; }
    if(data.size()>=3 && data[0]==0xff && data[1]==0xd8 && data[2]==0xff) { format="JPEG"; return true; }
    return false;
}
std::uint32_t little32(const std::vector<unsigned char> &data, std::size_t pos) {
    return static_cast<std::uint32_t>(data[pos]) |
           (static_cast<std::uint32_t>(data[pos+1])<<8) |
           (static_cast<std::uint32_t>(data[pos+2])<<16) |
           (static_cast<std::uint32_t>(data[pos+3])<<24);
}
bool mpegHeader(const std::vector<unsigned char> &data, std::size_t pos) {
    if(pos+4>data.size())return false;
    if(data[pos]!=0xff||(data[pos+1]&0xe0)!=0xe0)return false;
    const unsigned version=(data[pos+1]>>3)&3;
    const unsigned layer=(data[pos+1]>>1)&3;
    const unsigned bitrate=(data[pos+2]>>4)&0xf;
    const unsigned sampleRate=(data[pos+2]>>2)&3;
    // Reserved version/layer, free/bad bitrate, and reserved sample rate are
    // not a recognizable MPEG audio frame.
    return version!=1&&layer!=0&&bitrate!=0&&bitrate!=15&&sampleRate!=3;
}
bool mp3Payload(const std::vector<unsigned char> &data) {
    if(data.size()>=3&&data[0]=='I'&&data[1]=='D'&&data[2]=='3') {
        if(data.size()<10)return false;
        // ID3v2 major 2..4; 0xff is reserved in the version/revision bytes.
        if(data[3]<2||data[3]>4||data[4]==0xff)return false;
        // v2.2: unsync/compression; v2.3: +extended header/experimental;
        // v2.4: +footer. Lower bits are reserved and must be zero.
        const unsigned char allowedFlags=data[3]==2?0xc0:(data[3]==3?0xe0:0xf0);
        if((data[5]&static_cast<unsigned char>(~allowedFlags))!=0)return false;
        if((data[6]|data[7]|data[8]|data[9])&0x80)return false;
        const std::uint32_t size=(static_cast<std::uint32_t>(data[6])<<21)|
                                 (static_cast<std::uint32_t>(data[7])<<14)|
                                 (static_cast<std::uint32_t>(data[8])<<7)|
                                 static_cast<std::uint32_t>(data[9]);
        const std::uint64_t audio=10ULL+size;
        if(audio>data.size())return false;
        return mpegHeader(data,static_cast<std::size_t>(audio));
    }
    return mpegHeader(data,0);
}
bool wavPayload(const std::vector<unsigned char> &data) {
    if(data.size()<12)return false;
    if(data[0]!='R'||data[1]!='I'||data[2]!='F'||data[3]!='F'||
       data[8]!='W'||data[9]!='A'||data[10]!='V'||data[11]!='E')return false;
    const std::uint64_t end=8ULL+little32(data,4);
    if(little32(data,4)<4||end>data.size())return false;
    bool format=false,audio=false;
    std::size_t pos=12;
    while(pos+8<=end) {
        const std::uint32_t size=little32(data,pos+4);
        const std::uint64_t payload=pos+8ULL;
        if(payload+size>end)return false;
        const bool isFormat=data[pos]=='f'&&data[pos+1]=='m'&&data[pos+2]=='t'&&data[pos+3]==' ';
        const bool isData=data[pos]=='d'&&data[pos+1]=='a'&&data[pos+2]=='t'&&data[pos+3]=='a';
        if(isFormat) {if(size<16)return false;format=true;}
        else if(isData) {if(size==0)return false;audio=true;}
        const std::uint64_t next=payload+size+(size&1U);
        if(next>end)return false;
        pos=static_cast<std::size_t>(next);
    }
    return pos==end&&format&&audio;
}
bool cssColor(std::string value, std::string &out) {
    value=lower(value);
    static const std::set<std::string> colors={"black","silver","gray","white","maroon","red","purple","fuchsia","green","lime","olive","yellow","navy","blue","teal","aqua"};
    if(colors.count(value)){out=value;return true;}
    if(value.size()==7&&value[0]=='#'&&std::all_of(value.begin()+1,value.end(),[](unsigned char c){return std::isxdigit(c);})) {out=value;return true;}
    return false;
}
bool styleCss(const Attributes &a, std::string &css) {
    for(const auto &kv:a) if(!styleKeyAllowed(kv.first))return false;
    for(const auto &kv:a) {
        const auto &k=kv.first; const auto &v=kv.second; std::string val;
        if(v.empty())continue;
        if(k=="color"||k=="background-color") {if(!cssColor(v,val))return false;}
        else if(k=="font-size") {unsigned n=0;bool points=false;if(!fontSizeValue(v,n,points))return false;val=std::to_string(n)+(points?"pt":"px");}
        else if(k=="font-weight") {auto l=lower(v); if(l=="normal")val="400";else if(l=="bold")val="700";else {unsigned n;if(!decimal(v,n)||n<1||n>1000)return false;val=std::to_string(n);}}
        else if(k=="font-style") {val=lower(v);if(val!="italic"&&val!="normal")return false;}
        else if(k=="text-decoration") {val=lower(v);if(val!="underline"&&val!="none")return false;}
        else if(k=="vertical-align") {val=lower(v);if(val!="super"&&val!="sub")return false;}
        else if(k=="text-indent") {unsigned n;if(!decimal(v,n)||n>256)return false;val=std::to_string(n)+"px";}
        else if(k=="font-family") {
            if(v.size()>128)return false;
            validateUtf8(v);
            for(unsigned char c:v) if(c<0x80&&!(std::isalnum(c)||c==' '||c=='-'||c=='_'||c==','||c=='.'))return false;
            val=v;
        }
        if(!css.empty()) css+=';';
        css+=k+":"+val;
    }
    return true;
}
}

bool validSound(const std::string &format, const std::vector<unsigned char> &data) {
    if(data.empty() || data.size()>4*1024*1024)return false;
    if(format=="MP3")return mp3Payload(data);
    if(format=="WAV")return wavPayload(data);
    return false;
}

RenderResult renderMarkup(const std::string &s) {
    return renderMarkup(s, {});
}

RenderResult renderMarkup(const std::string &s, const std::vector<MarkupResource> &resources) {
    if (s.size() > maxMarkup) throw std::length_error("markup too large");
    validateUtf8(s);
    RenderResult r; r.html = "<div style=\"white-space: pre-wrap\">";
    std::map<std::uint32_t,std::size_t> soundIndexes;
    std::map<std::pair<std::uint32_t,std::uint32_t>,const MarkupResource*> resourceMap;
    for(const auto &resource:resources) {
        if(resource.text.size()>4096 || resource.data.size()>16*1024*1024) { r.unsupported=true; continue; }
        if(!resourceMap.emplace(std::make_pair(resource.type,resource.key),&resource).second) r.unsupported=true;
    }
    Attributes baseAttrs;
    auto base=resourceMap.find({4,0});
    if(base!=resourceMap.end()&&!base->second->text.empty()) {
        Attributes a; std::string css;
        auto t=lower(base->second->text); auto p=t.find("<base"); auto q=definitionTagEnd(base->second->text,p);
        if(p==std::string::npos||q==std::string::npos||!parseAttributes(base->second->text,p+5,a,q)||!effectiveStyle(a,nullptr,baseAttrs)||!styleCss(baseAttrs,css)){r.unsupported=true;r.html+=unsupportedTag("BASE");baseAttrs.clear();}
        else if(!css.empty())r.html="<div style=\"white-space: pre-wrap;"+escape(css)+"\">";
    }
    struct OpenTag { std::string name; std::string close; };
    std::vector<OpenTag> stack;
    unsigned extStyle=0;
    std::string activeCss;
    unsigned kwicNumber=0;
    std::vector<std::pair<unsigned,std::string>> kwicStack;
    // I1/I2/I3 are independent bits (not a style stack). One active bit
    // paints its raw DLU offset; several active bits paint nothing (0px).
    // Closing a level clears only its own bit.
    unsigned indentBits=0;
    unsigned indentRaw[3]={defaultIndentDlu[0],defaultIndentDlu[1],defaultIndentDlu[2]};
    bool indentSegmentOpen=false;
    struct CellContext {
        unsigned extStyle;
        std::string activeCss;
        unsigned indentBits;
        unsigned indentRaw[3];
        bool indentSegmentOpen;
    };
    std::vector<CellContext> cellContexts;
    auto indentMargin=[&](){
        unsigned count=0; int active=-1;
        for(int i=0;i<3;++i) if(indentBits&(1u<<i)){++count;active=i;}
        return count==1?indentRaw[active]*dialogBaseUnit:0u;
    };
    auto emitText=[&](const std::string &v){
        if (activeCss.empty()) r.html += escape(v);
        else r.html += "<span style=\""+escape(activeCss)+"\">"+escape(v)+"</span>";
    };
    for (std::size_t p=0;p<s.size();) {
        if (s[p] != '<') { auto e=s.find('<',p); if(e==std::string::npos)e=s.size(); emitText(decodeEntitiesOnce(s.substr(p,e-p))); p=e; continue; }
        auto e=p+1; char quote=0;
        for(;e<s.size();++e) { if(quote) { if(s[e]==quote) quote=0; } else if(s[e]=='\''||s[e]=='"') quote=s[e]; else if(s[e]=='>') break; }
        if(e>=s.size()){emitText(s.substr(p)); r.unsupported=true; break;}
        std::string tag=s.substr(p+1,e-p-1); bool close=!tag.empty()&&tag[0]=='/'; if(close)tag.erase(0,1);
        auto tail=tag.find_last_not_of(" \t\r\n"); const bool selfClosing=!close&&tail!=std::string::npos&&tag[tail]=='/';
        auto space=tag.find_first_of(" \t\r\n"); std::string rawName=tag.substr(0,space); std::string name=lower(rawName);
        const bool hasAttrs=space!=std::string::npos;
        if(tag.size()>4096 || name.empty()) { r.unsupported=true; r.html+=unsupportedTag("malformed"); p=e+1; continue; }
        if(close) {
            if(!hasAttrs && !stack.empty() && stack.back().name==name) {
                const auto closeText=stack.back().close; stack.pop_back();
                if(name.size()==2&&name[0]=='i'&&name[1]>='1'&&name[1]<='3') {
                    // Native close clears the level's own bit; the remaining
                    // single level (if any) is painted again from this point.
                    if(indentSegmentOpen){r.html+="</div>";indentSegmentOpen=false;}
                    indentBits&=~(1u<<(name[1]-'1'));
                    if(indentBits) {
                        r.html+="<div style=\"margin-left:"+std::to_string(indentMargin())+"px\">";
                        indentSegmentOpen=true;
                    }
                } else {
                    r.html+=closeText;
                    if(name=="td" && !cellContexts.empty()) {
                        const auto context=cellContexts.back(); cellContexts.pop_back();
                        extStyle=context.extStyle; activeCss=context.activeCss;
                        indentBits=context.indentBits;
                        std::copy(std::begin(context.indentRaw),std::end(context.indentRaw),indentRaw);
                        indentSegmentOpen=context.indentSegmentOpen;
                    }
                }
            }
            else { r.unsupported=true; r.html+=unsupportedTag("/"+rawName); }
            if(name.size()==5&&name.rfind("ext",0)==0) { extStyle=0; activeCss.clear(); }
        } else {
            std::string opening,ending;
            bool indentScoped=false;
            // CONTENTS is the attribute-free record frame the electronic
            // dictionary emits only when several records are returned. It is
            // structure, not visible text: balanced top-level blocks map to
            // plain record containers so sibling records stay distinct.
            if(name=="contents" && !hasAttrs && (stack.empty() || (!stack.empty() && stack.back().name=="td"))) { opening="<div>";ending="</div>"; }
            else if(name.size()==5&&name.rfind("ext",0)==0&&std::isxdigit(static_cast<unsigned char>(name[3]))&&std::isxdigit(static_cast<unsigned char>(name[4]))) {
                activeCss.clear();
                unsigned key=0; for(std::size_t i=3;i<5;i++){char c=static_cast<char>(std::toupper(static_cast<unsigned char>(name[i])));key=key*16+(c<='9'?c-'0':c-'A'+10);}
                 extStyle=(extStyle|key)&255;
                 auto it=resourceMap.find({1,extStyle});
                 if(extStyle==0) it=resourceMap.find({4,0});
                 if(it==resourceMap.end()){r.unsupported=true;opening=unsupportedTag(rawName);ending="</span>";}
                else if(!it->second->text.empty()) {
                    Attributes a,effective;std::string css; auto def=lower(it->second->text); auto bp=def.find('<');auto ep=definitionTagEnd(it->second->text,bp);
                    const auto defNameEnd=def.find_first_of(" \t\r\n/>",bp+1);
                    const char hexDigits[]="0123456789abcdef";
                    const auto expected=extStyle==0?std::string("base"):std::string("ext")+hexDigits[(extStyle>>4)&15]+hexDigits[extStyle&15];
                    if(bp==std::string::npos||ep==std::string::npos||defNameEnd==std::string::npos||def.substr(bp+1,defNameEnd-bp-1)!=expected||!parseAttributes(it->second->text,defNameEnd+1,a,ep)||!effectiveStyle(a,extStyle==0?nullptr:&baseAttrs,effective)||!styleCss(effective,css)){r.unsupported=true;opening=unsupportedTag(rawName);ending="</span>";}
                    else {activeCss=css; opening="<span>";ending="</span>";}
                } else {activeCss.clear(); opening="<span>";ending="</span>";}
            }
            else if(name.size()==2&&name[0]=='i'&&name[1]>='1'&&name[1]<='3') {
                const unsigned level=static_cast<unsigned>(name[1]-'1');
                auto it=resourceMap.find({2,level+1});
                std::string css;
                unsigned raw=defaultIndentDlu[level];
                bool valid=true;
                if(it==resourceMap.end()) {
                    // A missing definition means the resource fetch failed; show
                    // the same visible warning and keep the native default.
                    r.unsupported=true; valid=false;
                } else if(!it->second->text.empty()) {
                    const auto d=lower(it->second->text);
                    const auto bp=d.find_first_of(" \t\r\n"),ep=definitionTagEnd(it->second->text,0);
                    Attributes attrs;
                    if(bp==std::string::npos||ep==std::string::npos||d.substr(1,bp-1)!=name||!parseAttributes(it->second->text,bp+1,attrs,ep)) valid=false;
                    else {
                        auto indent=attrs.find("text-indent");
                        if(indent!=attrs.end()) {
                            const auto value=indent->second;
                            attrs.erase(indent);
                            if(value.empty()) raw=0;
                            else {
                                unsigned n=0;
                                // Native truncates the parsed value into u16 storage.
                                if(!indentDecimal(value,n)) valid=false;
                                else raw=n&0xffffu;
                            }
                        } else raw=0;
                        if(valid&&!styleCss(attrs,css)) valid=false;
                    }
                    if(!valid){r.unsupported=true;css.clear();raw=defaultIndentDlu[level];}
                }
                if(!selfClosing) {
                    // Emit one indent segment per active combination. The
                    // segment is closed before a sibling level changes the
                    // combination so restored text gets the ancestor margin.
                    if(indentSegmentOpen){r.html+="</div>";indentSegmentOpen=false;}
                    indentRaw[level]=raw;
                    indentBits|=1u<<level;
                    opening="<div style=\"margin-left:"+std::to_string(indentMargin())+"px";
                    if(!css.empty()) opening+=";"+escape(css);
                    opening+="\">";
                    indentSegmentOpen=true;
                    indentScoped=true;
                } else opening="<div></div>";
                if(!valid) opening=unsupportedTag(rawName)+opening;
                ending.clear();
            }
              else if(name=="kwic") { Attributes a; if(!parseAttributes(tag,space==std::string::npos?tag.size():space+1,a)||a.size()>(a.count("subst")?1U:0U)){r.unsupported=true;opening=unsupportedTag(rawName);ending="</span>";}else {auto sub=a.find("subst"); if(sub==a.end()){opening="<span>";ending="</span>";}else {unsigned id=++kwicNumber; r.copyRegions.push_back({"atok-copy:"+std::to_string(id),decodeEntitiesOnce(sub->second)});opening="<a name=\"atok-copy:"+std::to_string(id)+":start\"></a><span>";ending="</span><a name=\"atok-copy:"+std::to_string(id)+":end\"></a>";}} }
             else if((name=="b"||name=="strong") && !hasAttrs) { opening="<strong>";ending="</strong>"; }
            else if((name=="i"||name=="em") && !hasAttrs) { opening="<em>";ending="</em>"; }
             else if(name=="img" && hasAttrs) {
                Attributes a;
                 std::uint32_t source=0;
                 bool good=parseAttributes(tag,space+1,a) && a.count("source") && resourceDecimal(a["source"],source);
                bool copyRestricted=false,copyControlUnknown=false,blockImage=true;
                // "type" is authoring metadata Native never reads; wire format
                // and payload magic remain authoritative. fold is exact and
                // case-sensitive: only "false" selects inline flow.
                static const std::set<std::string> known={"source","xsource1","xsource2","vsource","xvsource1","xvsource2","fold","color","turn","subst","copycontrol","type"};
                if(good) for(const auto &attribute:a) {
                    if(!known.count(attribute.first)) { good=false; break; }
                    if(attribute.first=="source"||attribute.first=="xsource1"||attribute.first=="xsource2"||
                       attribute.first=="vsource"||attribute.first=="xvsource1"||attribute.first=="xvsource2") {
                         std::uint32_t ignored=0;
                         if(!resourceDecimal(attribute.second,ignored)) { good=false; break; }
                    } else if(attribute.first=="copycontrol") {
                        // Native compares exactly "true" (case-sensitive). The
                        // baseline asset still renders for every value; an
                        // unrecognised spelling conservatively stays restricted
                        // instead of being treated as an explicit permission.
                        if(attribute.second=="true") copyRestricted=true;
                        else if(attribute.second!="false") { copyRestricted=true; copyControlUnknown=true; }
                    } else if(attribute.first=="fold") {
                        // Any value other than exact "false" (including true,
                        // TRUE, absent, or garbage) is the standalone state.
                        if(attribute.second=="false") blockImage=false;
                    } else if(attribute.first=="turn") {
                        if(attribute.second!="true"&&attribute.second!="false") { good=false; break; }
                        // Both exact values are accepted for the supplied
                        // horizontal image, which is shown as-is. Rotation and
                        // vertical writing layout are not implemented here.
                    } else if(attribute.first=="color") {
                        if(attribute.second!="true"&&attribute.second!="false") { good=false; break; }
                        // Both exact values are display hints for the supplied
                        // horizontal image; neither suppresses the resource.
                    }
                }
                auto it=good?resourceMap.find({3,source}):resourceMap.end();
                std::string format;
                good=good && it!=resourceMap.end() && it->second->format!=0 && imageFormat(it->second->data,format);
                if(good) good=(format=="GIF"&&it->second->format==1)||(format=="JPEG"&&it->second->format==2);
                 if(good) {
                     if(copyControlUnknown) r.unsupported=true;
                     r.images.push_back({format,it->second->data,copyRestricted});
                     const auto subst=a.find("subst");
                     const auto image="<img src=\"atok-image:"+std::to_string(r.images.size())+"\" alt=\""+
                        (subst==a.end()?std::string():escape(subst->second))+"\">";
                     opening=(copyControlUnknown?unsupportedTag(rawName):std::string())+
                        (blockImage?"<div>"+image+"</div>":image);
                } else {
                    r.unsupported=true;
                    const auto subst=a.find("subst");
                    if(subst!=a.end()) emitText(subst->second);
                    opening=unsupportedTag(rawName);
                }
            }
             else if(name=="sound" && hasAttrs) {
                 Attributes a; std::uint32_t source=0; bool good=parseAttributes(tag,space+1,a)&&a.count("source")&&resourceDecimal(a["source"],source);
                 for(const auto &kv:a) {
                     if(kv.first=="source"||kv.first=="subst") continue;
                     // Native ignores SOUND's informational type label. The
                     // resource's wire format and payload remain authoritative.
                     if(kv.first=="type") continue;
                     good=false;
                 }
                 auto it=good?resourceMap.find({3,source}):resourceMap.end();
                 if(good&&it!=resourceMap.end()) {
                     const auto &resource=*it->second;
                      good=(resource.format==17&&validSound("MP3",resource.data))||
                           (resource.format==16&&validSound("WAV",resource.data));
                 } else good=false;
                 if(!good){r.unsupported=true;auto sub=a.find("subst");if(sub!=a.end())emitText(decodeEntitiesOnce(sub->second));opening=unsupportedTag(rawName);}
                  else {auto sub=a.find("subst");const std::string format=it->second->format==17?"MP3":"WAV";auto index=soundIndexes.find(source);if(index==soundIndexes.end()){const auto n=r.sounds.size()+1;r.sounds.push_back({format,it->second->data});index=soundIndexes.emplace(source,n).first;}opening="<a href=\"atok-sound:"+std::to_string(index->second)+"\">[音声 "+format+(sub==a.end()?std::string():" "+escape(decodeEntitiesOnce(sub->second)))+"]</a>";}
             }
             else if(name=="br" && !hasAttrs) { opening="<br>";ending=""; }
              else if(name=="hr") { Attributes a; if(!parseAttributes(tag,space==std::string::npos?tag.size():space+1,a)||a.size()>(a.count("size")?1U:0U)+(a.count("color")?1U:0U)){r.unsupported=true;opening=unsupportedTag(rawName);ending="</span>";}else {std::string attrs; bool bad=false; auto z=a.find("size");unsigned n=1;if(z!=a.end()&&(!decimal(z->second,n)||n>16)){r.unsupported=true;bad=true;n=1;} if(z!=a.end()&&!bad)attrs=" style=\"height:"+std::to_string(n)+"px\"";auto c=a.find("color");std::string col;if(c!=a.end()){if(!cssColor(c->second,col)){r.unsupported=true;bad=true;}else if(!bad)attrs=" style=\""+(z==a.end()?std::string():"height:"+std::to_string(n)+"px;")+"background-color:"+col+";border:0\"";}opening=(bad?unsupportedTag(rawName):std::string())+"<hr"+attrs+">";} }
            else if(name=="table"||name=="tr"||name=="td") { Attributes a; bool structure=true; if(name=="tr") structure=!stack.empty()&&stack.back().name=="table"; else if(name=="td") structure=!stack.empty()&&stack.back().name=="tr"; if(!structure){r.unsupported=true;opening=unsupportedTag(rawName);} if(!parseAttributes(tag,space==std::string::npos?tag.size():space+1,a)){r.unsupported=true;opening+=unsupportedTag(rawName);ending="</span>";}else {std::string attr;bool bad=false;for(const auto &kv:a){bool valid=false;if(name=="table")valid=kv.first=="id"||kv.first=="size"||kv.first=="border"||kv.first=="bordercolor"||kv.first=="bgcolor";else if(name=="tr"||name=="td")valid=kv.first=="bgcolor";std::string col;unsigned n;if(!valid){r.unsupported=true;bad=true;continue;}if(kv.first=="bgcolor"||kv.first=="bordercolor"){if(!cssColor(kv.second,col)){r.unsupported=true;bad=true;continue;}attr+=" "+(kv.first=="bgcolor"?std::string("bgcolor"):kv.first)+"=\""+col+"\"";}else if(kv.first=="border"||kv.first=="size"||kv.first=="id"){if(!decimal(kv.second,n)||n>1024){r.unsupported=true;bad=true;continue;}if(kv.first=="border")attr+=" border=\""+std::to_string(n)+"\"";}} if(bad&&structure)opening+=unsupportedTag(rawName);opening+="<"+name+attr+">";ending="</"+name+">"; if(name=="td"&&structure&&cellContexts.size()<32){CellContext context{extStyle,activeCss,indentBits,{indentRaw[0],indentRaw[1],indentRaw[2]},indentSegmentOpen};cellContexts.push_back(context);extStyle=0;activeCss.clear();indentBits=0;indentRaw[0]=defaultIndentDlu[0];indentRaw[1]=defaultIndentDlu[1];indentRaw[2]=defaultIndentDlu[2];indentSegmentOpen=false;}else if(name=="td"&&structure){r.unsupported=true;opening=unsupportedTag(rawName)+opening;} } }
            else if(name=="p" && !hasAttrs) { opening="<p>";ending="</p>"; }
            else if(name=="ul" && !hasAttrs) { opening="<ul>";ending="</ul>"; }
            else if(name=="ol" && !hasAttrs) { opening="<ol>";ending="</ol>"; }
            else if(name=="li" && !hasAttrs) { opening="<li>";ending="</li>"; }
            else if(name=="url"||name=="a") {
                std::string target;
                // The only accepted attribute form is exactly href="..." or href='...'.
                // Anything after the closing quote (an unknown attribute, for
                // example) is malformed and must remain a visible warning.
                const std::string attr=tag.substr(space==std::string::npos?tag.size():space+1);
                bool attributesGood=false;
                if(attr.rfind("href=\"",0)==0 || attr.rfind("href='",0)==0) {
                    const char quote=attr[5];
                    const auto valueEnd=attr.find(quote,6);
                    if(valueEnd!=std::string::npos && valueEnd+1==attr.size()) {
                        target=decodeEntitiesOnce(attr.substr(6,valueEnd-6));
                        attributesGood=true;
                    }
                }
                // A dictionary headword is literal search text, so it may keep
                // ASCII spaces, including trailing ones. External URLs stay
                // whitespace-free. Both reject C0 controls, DEL and backslash;
                // colon/slash remain forbidden syntax for internal targets.
                const bool hasControl=std::any_of(target.begin(),target.end(),[](unsigned char c){return c<0x20||c==0x7f||c=='\\';});
                bool good=attributesGood&&!target.empty()&&!hasControl;
                if(name=="url") {
                    good=good&&std::none_of(target.begin(),target.end(),[](unsigned char c){return c==0x20;})&&
                        (target.rfind("http://",0)==0||target.rfind("https://",0)==0);
                    if(good) {
                        const auto authorityStart=target.find("://")+3;
                        const auto authorityEnd=target.find_first_of("/?#",authorityStart);
                        const auto authority=target.substr(authorityStart,authorityEnd==std::string::npos?std::string::npos:authorityEnd-authorityStart);
                        good=!authority.empty()&&authority.find('@')==std::string::npos;
                    }
                }
                else {
                    const auto colon=target.find(':');
                    const bool classification=colon==std::string::npos ||
                        (colon==std::string("分類:").size()-1 &&
                         target.compare(0,colon+1,"分類:")==0 &&
                         colon+1<target.size() &&
                         target.find(':',colon+1)==std::string::npos);
                    const bool wireSafe=std::none_of(target.begin(),target.end(),[](unsigned char c) {
                        return c=='*'||c=='?'||c=='"'||c=='<'||c=='>'||c=='|';
                    });
                    good=good&&classification&&target.find('/')==std::string::npos&&wireSafe;
                }
                if(good) {
                    r.links.push_back({name=="url"?LinkKind::External:LinkKind::Dictionary,target});
                    opening="<a href=\"atok-link:"+std::to_string(r.links.size())+"\">";ending="</a>";
                }
            }
            if(!opening.empty()) {
                r.html+=opening;
                if(!selfClosing && (!ending.empty()||indentScoped)) {
                    if(stack.size()>=32) {
                        r.unsupported=true; r.html+=unsupportedTag("nesting-limit");
                        if(indentScoped){r.html+="</div>";indentSegmentOpen=false;indentBits&=~(1u<<(name[1]-'1'));}
                        else r.html+=ending;
                    }
                    else stack.push_back({name,ending});
                } else if(selfClosing) r.html+=ending;
            } else { r.unsupported=true; r.html+=unsupportedTag(rawName); }
        }
        p=e+1;
    }
    if(!stack.empty()) r.unsupported=true;
    while(!stack.empty()){r.html+=stack.back().close;stack.pop_back();}
    if(indentSegmentOpen){r.html+="</div>";indentSegmentOpen=false;}
    r.html += "</div>";
    return r;
}

void Controller::observe(const Identity &id,bool eligible,bool automatic,std::uint64_t now) {
    if (inFlight_) { inFlight_=false; since_=now; issued_=false; outstanding_.reset(); }
    if (!identity_ || *identity_ != id) { identity_=id; since_=now; issued_=false; outstanding_.reset(); }
    const bool resumed=eligible && (!eligible_ || (automatic && !automatic_));
    eligible_=eligible; automatic_=automatic;
    if(!eligible || resumed){since_=now;outstanding_.reset();issued_=false;}
}
void Controller::input(std::uint64_t now) { inFlight_=true; since_=now; issued_=false; outstanding_.reset(); }
std::optional<Ticket> Controller::due(std::uint64_t now) {
    if(!eligible_||!automatic_||inFlight_||issued_||outstanding_||!identity_||now<since_||now-since_<1000)return std::nullopt;
    issued_=true; outstanding_=Ticket{*identity_,++token_}; return outstanding_;
}
std::optional<Ticket> Controller::manual() {
    if(!eligible_||!identity_||inFlight_)return std::nullopt;
    outstanding_=Ticket{*identity_,++token_}; issued_=true; return outstanding_;
}
bool Controller::accept(const Ticket &t) {
    if(!outstanding_||outstanding_->token!=t.token||outstanding_->identity!=t.identity||!eligible_||!identity_||*identity_!=t.identity)return false;
    outstanding_.reset(); inFlight_=false; return true;
}
void Controller::invalidate() { identity_.reset(); eligible_=false; automatic_=false; inFlight_=false; issued_=false; outstanding_.reset(); ++token_; }
}
