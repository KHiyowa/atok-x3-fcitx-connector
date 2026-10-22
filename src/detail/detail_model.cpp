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

using Attributes = std::map<std::string, std::string>;
bool parseAttributes(const std::string &tag, std::size_t pos, Attributes &attrs) {
    while (pos < tag.size()) {
        while (pos < tag.size() && std::isspace(static_cast<unsigned char>(tag[pos]))) ++pos;
        if (pos == tag.size() || tag[pos] == '/') return true;
        const auto start = pos;
        while (pos < tag.size() && (std::isalnum(static_cast<unsigned char>(tag[pos])) || tag[pos]=='-' || tag[pos]=='_')) ++pos;
        if (start == pos) return false;
        auto key = lower(tag.substr(start, pos-start));
        while (pos < tag.size() && std::isspace(static_cast<unsigned char>(tag[pos]))) ++pos;
        if (pos == tag.size() || tag[pos++] != '=') return false;
        while (pos < tag.size() && std::isspace(static_cast<unsigned char>(tag[pos]))) ++pos;
        if (pos == tag.size()) return false;
        std::string value;
        if (tag[pos] == '\'' || tag[pos] == '"') {
            const char q = tag[pos++];
            const auto end = tag.find(q, pos);
            if (end == std::string::npos) return false;
            value = tag.substr(pos, end-pos); pos = end+1;
        } else {
            const auto startValue=pos;
            while (pos<tag.size()&&!std::isspace(static_cast<unsigned char>(tag[pos]))&&tag[pos]!='/') ++pos;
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
bool cssColor(std::string value, std::string &out) {
    value=lower(value);
    static const std::set<std::string> colors={"black","silver","gray","white","maroon","red","purple","fuchsia","green","lime","olive","yellow","navy","blue","teal","aqua"};
    if(colors.count(value)){out=value;return true;}
    if(value.size()==7&&value[0]=='#'&&std::all_of(value.begin()+1,value.end(),[](unsigned char c){return std::isxdigit(c);})) {out=value;return true;}
    return false;
}
bool styleCss(const Attributes &a, std::string &css) {
    static const std::set<std::string> allowed={"color","background-color","font-size","font-weight","font-style","text-decoration","vertical-align","text-indent","font-family"};
    for(const auto &kv:a) if(!allowed.count(kv.first))return false;
    for(const auto &kv:a) {
        const auto &k=kv.first; const auto &v=kv.second; std::string val;
        if(k=="color"||k=="background-color") {if(!cssColor(v,val))return false;}
        else if(k=="font-size") {auto size=v; if(size.size()>2&&size.substr(size.size()-2)=="pt")size.resize(size.size()-2); unsigned n;if(!decimal(size,n)||n==0||n>256)return false;val=std::to_string(n)+"pt";}
        else if(k=="font-weight") {auto l=lower(v); if(l=="normal")val="400";else if(l=="bold")val="700";else {unsigned n;if(!decimal(v,n)||n<100||n>900||n%100)return false;val=std::to_string(n);}}
        else if(k=="font-style") {val=lower(v);if(val!="italic"&&val!="normal")return false;}
        else if(k=="text-decoration") {val=lower(v);if(val!="underline"&&val!="none")return false;}
        else if(k=="vertical-align") {val=lower(v);if(val!="super"&&val!="sub")return false;}
        else if(k=="text-indent") {unsigned n;if(!decimal(v,n)||n>256)return false;val=std::to_string(n)+"px";}
        else if(k=="font-family") {
            if(v.empty()||v.size()>128)return false;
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

RenderResult renderMarkup(const std::string &s) {
    return renderMarkup(s, {});
}

RenderResult renderMarkup(const std::string &s, const std::vector<MarkupResource> &resources) {
    if (s.size() > maxMarkup) throw std::length_error("markup too large");
    validateUtf8(s);
    RenderResult r; r.html = "<div style=\"white-space: pre-wrap\">";
    std::map<std::pair<std::uint32_t,std::uint32_t>,const MarkupResource*> resourceMap;
    for(const auto &resource:resources) {
        if(resource.text.size()>4096 || resource.data.size()>16*1024*1024) { r.unsupported=true; continue; }
        if(!resourceMap.emplace(std::make_pair(resource.type,resource.key),&resource).second) r.unsupported=true;
    }
    auto base=resourceMap.find({4,0});
    if(base!=resourceMap.end()&&!base->second->text.empty()) {
        Attributes a; std::string css;
        auto t=lower(base->second->text); auto p=t.find("<base"); auto q=base->second->text.find('>',p);
        if(p==std::string::npos||q==std::string::npos||!parseAttributes(base->second->text,p+5,a)||!styleCss(a,css)){r.unsupported=true;r.html+=unsupportedTag("BASE");}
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
                    Attributes a;std::string css; auto def=lower(it->second->text); auto bp=def.find('<');auto ep=def.find('>',bp);
                    const auto defNameEnd=def.find_first_of(" \t\r\n/>",bp+1);
                    const char hexDigits[]="0123456789abcdef";
                    const auto expected=extStyle==0?std::string("base"):std::string("ext")+hexDigits[(extStyle>>4)&15]+hexDigits[extStyle&15];
                    if(bp==std::string::npos||ep==std::string::npos||defNameEnd==std::string::npos||def.substr(bp+1,defNameEnd-bp-1)!=expected||!parseAttributes(it->second->text,defNameEnd+1,a)||!styleCss(a,css)){r.unsupported=true;opening=unsupportedTag(rawName);ending="</span>";}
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
                    const auto bp=d.find_first_of(" \t\r\n"),ep=d.find('>');
                    Attributes attrs;
                    if(bp==std::string::npos||ep==std::string::npos||d.substr(1,bp-1)!=name||!parseAttributes(it->second->text,bp+1,attrs)) valid=false;
                    else {
                        auto indent=attrs.find("text-indent");
                        if(indent!=attrs.end()) {
                            unsigned n=0;
                            // Native truncates the parsed value into u16 storage.
                            if(!decimal(indent->second,n)) valid=false;
                            else raw=n&0xffffu;
                            attrs.erase(indent);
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
                bool copyRestricted=false,copyControlUnknown=false;
                static const std::set<std::string> known={"source","xsource1","xsource2","vsource","xvsource1","xvsource2","fold","color","turn","subst","copycontrol"};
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
                    } else if(attribute.first=="fold"||attribute.first=="color"||attribute.first=="turn") {
                        if(attribute.second!="true"&&attribute.second!="false") { good=false; break; }
                        // The baseline asset is safe to render only when these
                        // flags do not request a transformation we implement.
                        if((attribute.first=="fold"||attribute.first=="turn")&&attribute.second=="true") { good=false; break; }
                        if(attribute.first=="color"&&attribute.second!="true") { good=false; break; }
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
                     opening=(copyControlUnknown?unsupportedTag(rawName):std::string())+"<img src=\"atok-image:"+std::to_string(r.images.size())+"\" alt=\""+
                        (subst==a.end()?std::string():escape(subst->second))+"\">";
                } else {
                    r.unsupported=true;
                    const auto subst=a.find("subst");
                    if(subst!=a.end()) emitText(subst->second);
                    opening=unsupportedTag(rawName);
                }
            }
             else if(name=="sound" && hasAttrs) {
                 Attributes a; std::uint32_t source=0; bool good=parseAttributes(tag,space+1,a)&&a.count("source")&&resourceDecimal(a["source"],source);
                 for(const auto &kv:a) if(kv.first!="source"&&kv.first!="subst") good=false;
                 auto it=good?resourceMap.find({3,source}):resourceMap.end();
                 good=good&&it!=resourceMap.end()&&it->second->format==17&&it->second->data.size()>=3&&it->second->data[0]==0xff&&(it->second->data[1]&0xe0)==0xe0;
                 if(!good){r.unsupported=true;auto sub=a.find("subst");if(sub!=a.end())emitText(decodeEntitiesOnce(sub->second));opening=unsupportedTag(rawName);}
                 else {auto sub=a.find("subst");opening="<span>[音声"+(sub==a.end()?std::string():" "+escape(decodeEntitiesOnce(sub->second)))+"]</span>";}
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
                const std::string attr=tag.substr(space==std::string::npos?tag.size():space+1);
                if(attr.rfind("href=\"",0)==0 || attr.rfind("href='",0)==0) {
                    const char quote=attr[5];
                    if(attr.size()>=7 && attr.back()==quote) target=decodeEntitiesOnce(attr.substr(6,attr.size()-7));
                }
                const bool hasControl=std::any_of(target.begin(),target.end(),[](unsigned char c){return c<=0x20||c==0x7f||c=='\\';});
                bool good=!target.empty()&&!hasControl;
                if(name=="url") {
                    good=good&&(target.rfind("http://",0)==0||target.rfind("https://",0)==0);
                    if(good) {
                        const auto authorityStart=target.find("://")+3;
                        const auto authorityEnd=target.find_first_of("/?#",authorityStart);
                        const auto authority=target.substr(authorityStart,authorityEnd==std::string::npos?std::string::npos:authorityEnd-authorityStart);
                        good=!authority.empty()&&authority.find('@')==std::string::npos;
                    }
                }
                else good=good&&target.find(':')==std::string::npos&&target.find('/')==std::string::npos;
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
