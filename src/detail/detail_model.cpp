#include "detail_model.h"

#include <algorithm>
#include <cctype>
#include <limits>
#include <stdexcept>

namespace atok::detail {
namespace {
constexpr std::size_t maxMarkup = 262144;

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
}

RenderResult renderMarkup(const std::string &s) {
    if (s.size() > maxMarkup) throw std::length_error("markup too large");
    validateUtf8(s);
    RenderResult r; r.html = "<div style=\"white-space: pre-wrap\">";
    struct OpenTag { std::string name; std::string close; };
    std::vector<OpenTag> stack;
    auto emitText=[&](const std::string &v){r.html += escape(v);};
    for (std::size_t p=0;p<s.size();) {
        if (s[p] != '<') { auto e=s.find('<',p); if(e==std::string::npos)e=s.size(); emitText(decodeEntitiesOnce(s.substr(p,e-p))); p=e; continue; }
        auto e=s.find('>',p+1);
        if(e==std::string::npos){emitText(s.substr(p)); r.unsupported=true; break;}
        std::string tag=s.substr(p+1,e-p-1); bool close=!tag.empty()&&tag[0]=='/'; if(close)tag.erase(0,1);
        auto space=tag.find_first_of(" \t\r\n"); std::string rawName=tag.substr(0,space); std::string name=lower(rawName);
        const bool hasAttrs=space!=std::string::npos;
        if(tag.size()>4096 || name.empty()) { r.unsupported=true; r.html+=unsupportedTag("malformed"); p=e+1; continue; }
        if(close) {
            if(!hasAttrs && !stack.empty() && stack.back().name==name) { r.html+=stack.back().close; stack.pop_back(); }
            else { r.unsupported=true; r.html+=unsupportedTag("/"+rawName); }
        } else {
            std::string opening,ending;
            // CONTENTS is the attribute-free record frame the electronic
            // dictionary emits only when several records are returned. It is
            // structure, not visible text: balanced top-level blocks map to
            // plain record containers so sibling records stay distinct.
            if(name=="contents" && !hasAttrs && stack.empty()) { opening="<div>";ending="</div>"; }
            else if(name=="ext01" && !hasAttrs) { opening="<div style=\"font-weight: bold; margin-top: 0.35em\">";ending="</div>"; }
            else if(name=="ext02" && !hasAttrs) { opening="<div style=\"font-weight: bold; margin-left: 0.5em\">";ending="</div>"; }
            else if(name=="i1" && !hasAttrs) { opening="<div style=\"margin-left: 1em\">";ending="</div>"; }
            else if(name=="i2" && !hasAttrs) { opening="<div style=\"margin-left: 2em\">";ending="</div>"; }
            else if((name=="kwic"||name=="b"||name=="strong") && !hasAttrs) { opening="<strong>";ending="</strong>"; }
            else if((name=="i"||name=="em") && !hasAttrs) { opening="<em>";ending="</em>"; }
            else if(name=="br" && !hasAttrs) { opening="<br>";ending=""; }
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
                if(!ending.empty()) {
                    if(stack.size()>=32) { r.unsupported=true; r.html+=unsupportedTag("nesting-limit"); r.html+=ending; }
                    else stack.push_back({name,ending});
                }
            } else { r.unsupported=true; r.html+=unsupportedTag(rawName); }
        }
        p=e+1;
    }
    if(!stack.empty()) r.unsupported=true;
    while(!stack.empty()){r.html+=stack.back().close;stack.pop_back();}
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
