#define _GNU_SOURCE 1
#include "detail_bridge.h"
#include "../ipc/detail_limits.h"
#include "trace_flags.h"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cmath>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <dlfcn.h>
#include <fcntl.h>
#include <limits>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <utility>

extern char **environ;
namespace atok {
namespace {
constexpr size_t MaxQueued = 512 * 1024;
constexpr size_t MaxReverseFrame = 262144;
// Opt-in, metadata-only transport diagnostics.  This is independent of the
// engine's display/reason trace and never includes frame JSON, title, body,
// paths or queued payload.
bool detailTraceEnabled() {
    return diagnosticTraceFlags(std::getenv("ATOK_FCITX_TRACE_DETAIL"), nullptr).detail;
}
void traceBridge(const char *event, const char *reason, int error=0, int flags=0) {
    if (!detailTraceEnabled()) return;
    std::fprintf(stderr,
        "ATOK detail component=bridge event=%s reason=%s errno=%d flags=%d\n",
        event,reason,error,flags);
    std::fflush(stderr);
}
}
using PidfdSpawn = int (*)(int *, const char *,
    const posix_spawn_file_actions_t *, const posix_spawnattr_t *,
    char *const [], char *const []);
PidfdSpawn resolvePidfdSpawn() {
#if defined(ATOK_DETAIL_TEST_NO_PIDFD_SPAWN)
    return nullptr;
#else
    return reinterpret_cast<PidfdSpawn>(dlsym(RTLD_DEFAULT,"pidfd_spawn"));
#endif
}
bool pidfdOperationsAvailable() {
#if defined(ATOK_DETAIL_TEST_PIDFD_PROBE_FAILURE)
    return false;
#elif defined(SYS_pidfd_open) && defined(SYS_pidfd_send_signal)
    const int selfPidfd=static_cast<int>(syscall(SYS_pidfd_open,getpid(),0));
    if (selfPidfd<0) return false;
    bool available=false;
    long sent;
    do { sent=syscall(SYS_pidfd_send_signal,selfPidfd,0,nullptr,0); }
    while (sent<0 && errno==EINTR);
    if (sent==0) {
        siginfo_t info{};
        int result;
        do {
            result=waitid(P_PIDFD,static_cast<id_t>(selfPidfd),&info,
                          WEXITED|WNOHANG|WNOWAIT);
        } while (result<0 && errno==EINTR);
        // This process is not its own child; ECHILD is the expected result
        // when the kernel accepts P_PIDFD and the operation is permitted.
        available=result<0 && errno==ECHILD;
    }
    close(selfPidfd);
    return available;
#else
    return false;
#endif
}
void signalPidfd(int pidfd,int signal) {
#if defined(SYS_pidfd_send_signal)
    if (pidfd<0) return;
    long sent;
    do { sent=syscall(SYS_pidfd_send_signal,pidfd,signal,nullptr,0); }
    while (sent<0 && errno==EINTR);
#else
    (void)pidfd;
    (void)signal;
#endif
}
class ChildReclaimer {
public:
    ChildReclaimer(fcitx::EventLoop &loop, int pidfd):loop_(loop),pidfd_(pidfd) {
        if (pidfd_<0) { done_=true; return; }
        timer_=loop_.addTimeEvent(CLOCK_MONOTONIC,
            fcitx::now(CLOCK_MONOTONIC)+25000,1,
            [this](fcitx::EventSourceTime *timer,uint64_t) {
                ++attempts_;
                if (pollExit()) {
                    done_=true;
                    closePidfd();
                    return false;
                }
                if (attempts_==12) signalChild(SIGTERM);
                if (attempts_==24) signalChild(SIGKILL);
                timer->setNextInterval(attempts_<1200 ? 25000 : 1000000);
                timer->setOneShot();
                return true;
            });
    }
    ~ChildReclaimer() {
        if (!done_) {
            timer_.reset();
            signalChild(SIGKILL);
        }
        closePidfd();
    }
    ChildReclaimer(const ChildReclaimer &)=delete;
    ChildReclaimer &operator=(const ChildReclaimer &)=delete;
    bool done() const { return done_; }
private:
    bool pollExit() {
        siginfo_t info{};
        int result;
        do { result=waitid(P_PIDFD,static_cast<id_t>(pidfd_),&info,WEXITED|WNOHANG); }
        while (result<0 && errno==EINTR);
        return (result==0 && info.si_pid!=0) || (result<0 && errno==ECHILD);
    }
    void signalChild(int signal) {
        signalPidfd(pidfd_,signal);
    }
    void closePidfd() {
        if (pidfd_>=0) { close(pidfd_); pidfd_=-1; }
    }
    fcitx::EventLoop &loop_;
    int pidfd_=-1;
    uint64_t attempts_=0;
    bool done_=false;
    std::unique_ptr<fcitx::EventSourceTime> timer_;
};
std::unique_ptr<ChildReclaimer> reapLaterFd(fcitx::EventLoop &loop,int pidfd) {
    try {
        return std::make_unique<ChildReclaimer>(loop,pidfd);
    } catch (...) {
        if (pidfd>=0) {
            signalPidfd(pidfd,SIGKILL);
            close(pidfd);
        }
        return nullptr;
    }
}
class ChildReclaimerSet {
public:
    void add(fcitx::EventLoop &loop,int pidfd) {
        reclaimers_.erase(std::remove_if(reclaimers_.begin(),reclaimers_.end(),
            [](const auto &reclaimer) { return !reclaimer || reclaimer->done(); }),
            reclaimers_.end());
        auto reclaimer=reapLaterFd(loop,pidfd);
        if (reclaimer) {
            try { reclaimers_.push_back(std::move(reclaimer)); }
            catch (...) { reclaimer.reset(); }
        }
    }
    void shutdown() { reclaimers_.clear(); }
    size_t size() const { return reclaimers_.size(); }
private:
    std::vector<std::unique_ptr<ChildReclaimer>> reclaimers_;
};
struct DetailChildReaper::Impl {
    explicit Impl(fcitx::EventLoop &eventLoop):loop(eventLoop){}
    fcitx::EventLoop &loop;
    ChildReclaimerSet reclaimers;
    bool stopped=false;
    void add(int pidfd) {
        if (stopped) {
            signalPidfd(pidfd,SIGKILL);
            close(pidfd);
            return;
        }
        reclaimers.add(loop,pidfd);
    }
    void shutdown() {
        if (stopped) return;
        stopped=true;
        // Engine/event-loop teardown is a hard boundary: cancel timers and
        // target only the retained child identities, without waiting.
        reclaimers.shutdown();
    }
};
DetailChildReaper::DetailChildReaper(fcitx::EventLoop &loop)
    :impl_(std::make_unique<Impl>(loop)){}
DetailChildReaper::~DetailChildReaper() { shutdown(); }
void DetailChildReaper::shutdown() { if (impl_) impl_->shutdown(); }
namespace {
bool safeExecutable(const std::string &path) {
    if (path.empty() || path.front()!='/') return false;
    struct stat st{};
    if (lstat(path.c_str(),&st)<0 || !S_ISREG(st.st_mode) || (st.st_uid!=0 && st.st_uid!=geteuid()) ||
        (st.st_mode&0022) || !(st.st_mode&0111) || access(path.c_str(),X_OK)<0) return false;
    // Walk every parent with lstat: no writable-by-others component and no
    // owner other than root/current user. Symlinked directory components are
    // rejected for this opt-in helper, unlike distro launcher paths.
    size_t end=path.size();
    while (end>1) {
        auto slash=path.rfind('/',end-1);
        if (slash==std::string::npos || slash==0) break;
        std::string parent=path.substr(0,slash);
        struct stat p{};
        if (lstat(parent.c_str(),&p)<0 || !S_ISDIR(p.st_mode) ||
            (p.st_uid!=0 && p.st_uid!=geteuid()) || ((p.st_mode&0022) && !(p.st_uid==0 && (p.st_mode&S_ISVTX)))) return false;
        end=slash;
    }
    return true;
}
std::string jsonString(const std::string &s) {
    std::string out; out.reserve(s.size()+8); out.push_back('"');
    static const char hex[]="0123456789abcdef";
    for (unsigned char c:s) {
        switch(c) {
        case '"': out+="\\\""; break; case '\\': out+="\\\\"; break;
        case '\b': out+="\\b"; break; case '\f': out+="\\f"; break;
        case '\n': out+="\\n"; break; case '\r': out+="\\r"; break; case '\t': out+="\\t"; break;
        default: if (c<0x20) { out+="\\u00"; out.push_back(hex[c>>4]); out.push_back(hex[c&15]); }
                 else out.push_back(char(c));
        }
        if (out.size()>262144) return {};
    }
    out.push_back('"'); return out;
}
std::string frame(const std::string &json) {
    if (json.empty() || json.size()>262144) return {};
    uint32_t n=json.size();
    std::string out; out.reserve(json.size()+4);
    out.push_back(char(n>>24)); out.push_back(char(n>>16)); out.push_back(char(n>>8)); out.push_back(char(n));
    out+=json; return out;
}
// Append a JSON string containing base64 of the given bytes. base64 output is
// pure ASCII with no quote/backslash/control characters, so escaping is not
// needed; writing straight into the reserved destination avoids the per-byte
// escaping scan and per-character push_back that dominated large audio
// framing. The 262144-byte JSON string bound matches the previous
// jsonString(base64(...)) helper exactly.
bool appendJsonBase64(std::string &out,const uint8_t *data,size_t size) {
    static constexpr char alphabet[]="ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const size_t encoded=(size+2)/3*4;
    if(encoded+1>262144) return false;
    const size_t start=out.size();
    out.resize(start+encoded+2);
    out[start]='"';
    size_t o=start+1,i=0;
    for(;i+3<=size;i+=3) {
        const uint32_t v=(uint32_t(data[i])<<16)|(uint32_t(data[i+1])<<8)|data[i+2];
        out[o++]=alphabet[(v>>18)&63]; out[o++]=alphabet[(v>>12)&63];
        out[o++]=alphabet[(v>>6)&63]; out[o++]=alphabet[v&63];
    }
    if(i<size) {
        const bool two=i+1<size;
        uint32_t v=uint32_t(data[i])<<16;
        if(two) v|=uint32_t(data[i+1])<<8;
        out[o++]=alphabet[(v>>18)&63]; out[o++]=alphabet[(v>>12)&63];
        out[o++]=two?alphabet[(v>>6)&63]:'=';
        out[o++]='=';
    }
    out[o]='"';
    return true;
}
std::string jsonBase64(const Bytes &bytes) {
    std::string out;
    if(!appendJsonBase64(out,bytes.data(),bytes.size())) return {};
    return out;
}
std::string resourceJson(const std::vector<DictionaryResource> &resources, bool omitBinary=false) {
    std::string out="["; bool first=true;
    for(const auto &r:resources) {
        // Images may be omitted under the frame budget, but audio declarations
        // must remain so preceding chunk frames can be authenticated and joined.
        if(r.type==3 && !r.data.empty() && r.format!=16 && r.format!=17 && omitBinary) continue;
        if(!first) out+=",";
        first=false;
        auto text=jsonString(r.text.utf8);
        const Bytes noInlineAudio;
        const auto data=jsonBase64(r.type==3 && (r.format==16 || r.format==17) ? noInlineAudio : r.data);
        if(text.empty()||data.empty()) return {};
        out+="{\"type\":"+std::to_string(r.type)+",\"key\":"+std::to_string(r.key)+
            ",\"format\":"+std::to_string(r.format)+",\"text\":"+text+",\"data\":"+data+"}";
    }
    out+="]"; return out;
}

// ---- Bounded strict JSON reader for viewer->engine navigation requests ----
// fcitx-utils does not ship a JSON parser and the addon must not depend on Qt.
// This reader supports exactly the JSON grammar needed by the flat navigate
// object (including one nested identity object), rejects invalid UTF-8,
// duplicate keys, trailing data, excessive nesting and NUL; every failure is
// fail-closed by the caller.
struct JsonValue {
    enum class Type { Null, Bool, Number, String, Object, Array } type=Type::Null;
    bool boolean=false;
    double number=0;
    // Original numeric lexeme. Identity fields must be exact nonnegative
    // integer digits, never a fraction/exponent rounded to an integer.
    std::string lexeme;
    std::string text;
    std::vector<std::pair<std::string,JsonValue>> members;
    std::vector<JsonValue> elements;
    const JsonValue *find(const std::string &key) const {
        for (const auto &member : members) if (member.first==key) return &member.second;
        return nullptr;
    }
};
bool validUtf8(const std::string &s) {
    for (std::size_t i=0;i<s.size();) {
        const unsigned char c=static_cast<unsigned char>(s[i]);
        const int n = c<0x80 ? 1 : (c>=0xc2&&c<=0xdf ? 2 : (c>=0xe0&&c<=0xef ? 3 : (c>=0xf0&&c<=0xf4 ? 4 : 0)));
        if (!n || i+std::size_t(n)>s.size()) return false;
        if (n>1) {
            const unsigned char c1=static_cast<unsigned char>(s[i+1]);
            if ((c1&0xc0)!=0x80) return false;
            if (n==3 && c==0xe0 && c1<0xa0) return false;
            if (n==3 && c==0xed && c1>=0xa0) return false;
            if (n==4 && c==0xf0 && c1<0x90) return false;
            if (n==4 && c==0xf4 && c1>=0x90) return false;
            for (int j=2;j<n;++j)
                if ((static_cast<unsigned char>(s[i+j])&0xc0)!=0x80) return false;
        }
        i+=std::size_t(n);
    }
    return true;
}
class JsonParser {
public:
    explicit JsonParser(const std::string &input) : in_(input) {}
    bool parse(JsonValue &out) {
        skip();
        if (!value(out,0)) return false;
        skip();
        return pos_==in_.size();
    }
private:
    // Work is bounded before any schema check: the navigate request needs only
    // two small objects, strings and exact integers, so unknown fields cannot
    // buy an unbounded tree or a quadratic duplicate-key scan inside a valid
    // 262 KiB frame.
    static constexpr std::size_t maxNodes=128;
    static constexpr std::size_t maxMembers=16;
    static constexpr std::size_t maxArrayElements=32;
    std::size_t nodes_=0;
    void skip() {
        while (pos_<in_.size()) {
            const char c=in_[pos_];
            if (c==' '||c=='\t'||c=='\r'||c=='\n') ++pos_;
            else break;
        }
    }
    static void appendUtf8(std::string &out,std::uint32_t cp) {
        if (cp<0x80) out.push_back(char(cp));
        else if (cp<0x800) { out.push_back(char(0xc0|(cp>>6))); out.push_back(char(0x80|(cp&0x3f))); }
        else if (cp<0x10000) { out.push_back(char(0xe0|(cp>>12))); out.push_back(char(0x80|((cp>>6)&0x3f))); out.push_back(char(0x80|(cp&0x3f))); }
        else { out.push_back(char(0xf0|(cp>>18))); out.push_back(char(0x80|((cp>>12)&0x3f))); out.push_back(char(0x80|((cp>>6)&0x3f))); out.push_back(char(0x80|(cp&0x3f))); }
    }
    bool hex4(std::uint32_t &value) {
        if (pos_+4>in_.size()) return false;
        value=0;
        for (int i=0;i<4;++i) {
            const char c=in_[pos_++];
            value<<=4;
            if (c>='0'&&c<='9') value|=std::uint32_t(c-'0');
            else if (c>='a'&&c<='f') value|=std::uint32_t(c-'a'+10);
            else if (c>='A'&&c<='F') value|=std::uint32_t(c-'A'+10);
            else return false;
        }
        return true;
    }
    bool string(std::string &out) {
        if (pos_>=in_.size() || in_[pos_]!='"') return false;
        ++pos_; out.clear();
        while (pos_<in_.size()) {
            const unsigned char c=static_cast<unsigned char>(in_[pos_]);
            if (c=='"') { ++pos_; return true; }
            if (c<0x20) return false;
            if (c=='\\') {
                ++pos_;
                if (pos_>=in_.size()) return false;
                const char e=in_[pos_++];
                switch (e) {
                case '"': out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/': out.push_back('/'); break;
                case 'b': out.push_back('\b'); break;
                case 'f': out.push_back('\f'); break;
                case 'n': out.push_back('\n'); break;
                case 'r': out.push_back('\r'); break;
                case 't': out.push_back('\t'); break;
                case 'u': {
                    std::uint32_t cp=0;
                    if (!hex4(cp)) return false;
                    if (cp>=0xd800 && cp<=0xdbff) {
                        if (pos_+6>in_.size() || in_[pos_]!='\\' || in_[pos_+1]!='u') return false;
                        pos_+=2;
                        std::uint32_t low=0;
                        if (!hex4(low) || low<0xdc00 || low>0xdfff) return false;
                        cp=0x10000+((cp-0xd800)<<10)+(low-0xdc00);
                    } else if (cp>=0xdc00 && cp<=0xdfff) return false;
                    if (cp==0) return false;
                    appendUtf8(out,cp);
                    break;
                }
                default: return false;
                }
                continue;
            }
            const int n = c<0x80 ? 1 : (c>=0xc2&&c<=0xdf ? 2 : (c>=0xe0&&c<=0xef ? 3 : (c>=0xf0&&c<=0xf4 ? 4 : 0)));
            if (!n || pos_+std::size_t(n)>in_.size()) return false;
            if (n>1) {
                const unsigned char c1=static_cast<unsigned char>(in_[pos_+1]);
                if ((c1&0xc0)!=0x80) return false;
                if (n==3 && c==0xe0 && c1<0xa0) return false;
                if (n==3 && c==0xed && c1>=0xa0) return false;
                if (n==4 && c==0xf0 && c1<0x90) return false;
                if (n==4 && c==0xf4 && c1>=0x90) return false;
                for (int j=2;j<n;++j)
                    if ((static_cast<unsigned char>(in_[pos_+j])&0xc0)!=0x80) return false;
            }
            out.append(in_,pos_,std::size_t(n));
            pos_+=std::size_t(n);
        }
        return false;
    }
    bool number(JsonValue &out) {
        const auto start=pos_;
        if (pos_<in_.size() && in_[pos_]=='-') ++pos_;
        if (pos_>=in_.size()) return false;
        if (in_[pos_]=='0') ++pos_;
        else if (in_[pos_]>='1' && in_[pos_]<='9') { while (pos_<in_.size() && std::isdigit(static_cast<unsigned char>(in_[pos_]))) ++pos_; }
        else return false;
        if (pos_<in_.size() && in_[pos_]=='.') {
            ++pos_;
            if (pos_>=in_.size() || !std::isdigit(static_cast<unsigned char>(in_[pos_]))) return false;
            while (pos_<in_.size() && std::isdigit(static_cast<unsigned char>(in_[pos_]))) ++pos_;
        }
        if (pos_<in_.size() && (in_[pos_]=='e' || in_[pos_]=='E')) {
            ++pos_;
            if (pos_<in_.size() && (in_[pos_]=='+' || in_[pos_]=='-')) ++pos_;
            if (pos_>=in_.size() || !std::isdigit(static_cast<unsigned char>(in_[pos_]))) return false;
            while (pos_<in_.size() && std::isdigit(static_cast<unsigned char>(in_[pos_]))) ++pos_;
        }
        if (pos_-start>32) return false;
        const auto token=in_.substr(start,pos_-start);
        char *end=nullptr;
        const double parsed=std::strtod(token.c_str(),&end);
        if (!end || *end!='\0' || !std::isfinite(parsed)) return false;
        out.type=JsonValue::Type::Number; out.number=parsed; out.lexeme=token;
        return true;
    }
    bool array(JsonValue &out,int depth) {
        out.type=JsonValue::Type::Array; ++pos_; skip();
        if (pos_<in_.size() && in_[pos_]==']') { ++pos_; return true; }
        for (;;) {
            if (out.elements.size()>=maxArrayElements) return false;
            JsonValue element;
            if (!value(element,depth+1)) return false;
            out.elements.push_back(std::move(element));
            skip();
            if (pos_>=in_.size()) return false;
            if (in_[pos_]==',') { ++pos_; continue; }
            if (in_[pos_]==']') { ++pos_; return true; }
            return false;
        }
    }
    bool object(JsonValue &out,int depth) {
        out.type=JsonValue::Type::Object; ++pos_; skip();
        if (pos_<in_.size() && in_[pos_]=='}') { ++pos_; return true; }
        for (;;) {
            if (out.members.size()>=maxMembers) return false;
            skip();
            std::string key;
            if (!string(key)) return false;
            for (const auto &member : out.members) if (member.first==key) return false;
            skip();
            if (pos_>=in_.size() || in_[pos_]!=':') return false;
            ++pos_;
            JsonValue member;
            if (!value(member,depth+1)) return false;
            out.members.emplace_back(std::move(key),std::move(member));
            skip();
            if (pos_>=in_.size()) return false;
            if (in_[pos_]==',') { ++pos_; continue; }
            if (in_[pos_]=='}') { ++pos_; return true; }
            return false;
        }
    }
    bool value(JsonValue &out,int depth) {
        if (depth>8 || ++nodes_>maxNodes) return false;
        skip();
        if (pos_>=in_.size()) return false;
        const char c=in_[pos_];
        if (c=='{') return object(out,depth);
        if (c=='[') return array(out,depth);
        if (c=='"') { out.type=JsonValue::Type::String; return string(out.text); }
        if (in_.compare(pos_,4,"true")==0) { pos_+=4; out.type=JsonValue::Type::Bool; out.boolean=true; return true; }
        if (in_.compare(pos_,5,"false")==0) { pos_+=5; out.type=JsonValue::Type::Bool; out.boolean=false; return true; }
        if (in_.compare(pos_,4,"null")==0) { pos_+=4; out.type=JsonValue::Type::Null; return true; }
        return number(out);
    }
    const std::string &in_;
    std::size_t pos_=0;
};

constexpr std::uint64_t exactJsonIntegerMax=9007199254740991ULL; // 2^53-1
// Identity numbers must be exact nonnegative integer lexemes. A fraction or
// exponent is never rounded to an integer; a sign or leading zero is not
// canonical. Overflow is rejected before conversion.
bool jsonInteger(const JsonValue &object,const char *key,std::uint64_t maximum,std::uint64_t &out) {
    const auto *member=object.find(key);
    if (!member || member->type!=JsonValue::Type::Number) return false;
    const auto &text=member->lexeme;
    if (text.empty() || text.size()>16) return false;
    if (text.size()>1 && text.front()=='0') return false;
    std::uint64_t value=0;
    for(char c:text) {
        if (c<'0' || c>'9') return false;
        const auto digit=std::uint64_t(c-'0');
        if (value>(maximum-digit)/10) return false;
        value=value*10+digit;
    }
    out=value;
    return true;
}
bool jsonStringField(const JsonValue &object,const char *key,std::size_t maxBytes,std::string &out) {
    const auto *member=object.find(key);
    if (!member || member->type!=JsonValue::Type::String || member->text.size()>maxBytes) return false;
    out=member->text; return true;
}
// The target is the href payload verbatim: 1..256 UTF-16 code units, no trim,
// but no C0 ASCII, DEL, backslash or slash. Colon is reserved for the exact
// nonempty "分類:" namespace; ASCII space and trailing U+3000 are preserved.
bool navigationWord(const std::string &word,std::uint32_t &units) {
    units=0;
    for (std::size_t i=0;i<word.size();) {
        const unsigned char c=static_cast<unsigned char>(word[i]);
        std::uint32_t cp=0; int n=0;
        if (c<0x80) { cp=c; n=1; }
        else if (c>=0xc2&&c<=0xdf) { cp=c&0x1f; n=2; }
        else if (c>=0xe0&&c<=0xef) { cp=c&0x0f; n=3; }
        else if (c>=0xf0&&c<=0xf4) { cp=c&0x07; n=4; }
        else return false;
        if (i+std::size_t(n)>word.size()) return false;
        for (int j=1;j<n;++j) {
            const unsigned char cc=static_cast<unsigned char>(word[i+std::size_t(j)]);
            if ((cc&0xc0)!=0x80) return false;
            cp=(cp<<6)|(cc&0x3f);
        }
        i+=std::size_t(n);
        if (cp<0x20 || cp==0x7f || cp=='\\' ||
            (cp==':' && !(units==2 && word.compare(0,std::string("分類").size(),"分類")==0 &&
                          i<word.size())) || cp=='/') return false;
        units+=cp>=0x10000 ? 2u : 1u;
        if (units>256) return false;
    }
    return units>=1;
}
bool canonicalElectronicDictionaryId(const std::string &id) {
    static const std::string prefix="electronic:";
    if (id.size()!=prefix.size()+1 || id.rfind(prefix,0)!=0) return false;
    const char digit=id.back();
    return digit>='0' && digit<='9';
}
bool canonicalSpanOnlyDictionaryId(const std::string &id) {
    return id.size()==11 && id.compare(0,10,"span-only:")==0 && id[10]>='0' && id[10]<='9';
}
bool decodeNavigation(const JsonValue &root,DetailNavigationAction &out) {
    if (root.type!=JsonValue::Type::Object) return false;
    const auto *version=root.find("version");
    const auto *action=root.find("action");
    if (!version || version->type!=JsonValue::Type::Number || version->number!=1) return false;
    if (!action || action->type!=JsonValue::Type::String || action->text!="navigate") return false;
    if (!jsonStringField(root,"token",1024,out.token) || out.token.empty()) return false;
    if (!jsonStringField(root,"requestToken",1024,out.requestToken) || out.requestToken.empty()) return false;
    const bool hasPageToken=root.find("pageToken")!=nullptr;
    const bool hasRevision=root.find("revision")!=nullptr;
    if(hasPageToken!=hasRevision) return false;
    if(hasPageToken && (!jsonStringField(root,"pageToken",1024,out.pageToken) ||
                       out.pageToken.empty())) return false;
    if (!jsonStringField(root,"word",16384,out.word) || out.word.empty()) return false;
    std::uint32_t units=0;
    if (!navigationWord(out.word,units)) return false;
    const auto *identity=root.find("identity");
    if (!identity || identity->type!=JsonValue::Type::Object) return false;
    std::uint64_t session=0,context=0,generation=0,ordinal=0;
    if (!jsonInteger(*identity,"session",std::numeric_limits<std::uint32_t>::max(),session) ||
        !jsonInteger(*identity,"contextGeneration",exactJsonIntegerMax,context) ||
        !jsonInteger(*identity,"compositionGeneration",exactJsonIntegerMax,generation) ||
        !jsonInteger(*identity,"ordinal",std::numeric_limits<std::uint32_t>::max(),ordinal)) return false;
    if (!jsonStringField(*identity,"dictionaryId",1024,out.dictionaryId) || out.dictionaryId.empty()) return false;
    if(hasRevision) {
        std::uint64_t revision=0;
        if (!jsonInteger(root,"revision",exactJsonIntegerMax,revision) || !revision) return false;
        out.revision=revision;
    }
    const bool spanOnly=canonicalSpanOnlyDictionaryId(out.dictionaryId);
    if (!spanOnly && !canonicalElectronicDictionaryId(out.dictionaryId)) return false;
    // A zero session or an out-of-range ordinal cannot address a real displayed
    // candidate. Ordinal 0 is the legitimate identity of a current-span page,
    // so it must parse without disabling the helper; the dispatcher answers it
    // as an unsupported traversal instead of forwarding a candidate click.
    if (session==0 || ordinal>65535) return false;
    out.session=static_cast<std::uint32_t>(session);
    out.contextGeneration=static_cast<std::uint64_t>(context);
    out.compositionGeneration=static_cast<std::uint64_t>(generation);
    out.ordinal=static_cast<std::uint32_t>(ordinal);
    return true;
}
bool decodeNavigationApplied(const JsonValue &root,DetailNavigationApplied &out) {
    if (root.type!=JsonValue::Type::Object) return false;
    const auto *version=root.find("version"), *action=root.find("action");
    if (!version || version->type!=JsonValue::Type::Number || version->number!=1 ||
        !action || action->type!=JsonValue::Type::String || action->text!="navigation-applied") return false;
    if (!jsonStringField(root,"token",1024,out.token) || out.token.empty() ||
        !jsonStringField(root,"requestToken",1024,out.requestToken) || out.requestToken.empty() ||
        !jsonStringField(root,"pageToken",1024,out.pageToken) || out.pageToken.empty() ||
        !jsonStringField(root,"word",16384,out.word)) return false;
    if(out.word.empty() && out.requestToken!="root") return false;
    std::uint64_t revision=0;
    if (!jsonInteger(root,"revision",exactJsonIntegerMax,revision) || !revision) return false;
    out.revision=revision;
    const auto *identity=root.find("identity");
    if (!identity || identity->type!=JsonValue::Type::Object) return false;
    std::uint64_t session=0,context=0,generation=0,ordinal=0;
    if (!jsonInteger(*identity,"session",UINT32_MAX,session) ||
        !jsonInteger(*identity,"contextGeneration",exactJsonIntegerMax,context) ||
        !jsonInteger(*identity,"compositionGeneration",exactJsonIntegerMax,generation) ||
        !jsonInteger(*identity,"ordinal",UINT32_MAX,ordinal) ||
        !jsonStringField(*identity,"dictionaryId",1024,out.dictionaryId) || out.dictionaryId.empty() ||
        !session || ordinal>65535) return false;
    out.session=static_cast<uint32_t>(session); out.contextGeneration=context;
    out.compositionGeneration=generation; out.ordinal=static_cast<uint32_t>(ordinal);
    if (!ordinal && !canonicalSpanOnlyDictionaryId(out.dictionaryId) &&
        !canonicalElectronicDictionaryId(out.dictionaryId)) return false;
    if (ordinal && !canonicalElectronicDictionaryId(out.dictionaryId)) return false;
    return true;
}
bool decodeInsert(const JsonValue &root,DetailInsertAction &out) {
    if (root.type!=JsonValue::Type::Object) return false;
    const auto *version=root.find("version"), *action=root.find("action");
    if (!version || version->type!=JsonValue::Type::Number || version->number!=1 ||
        !action || action->type!=JsonValue::Type::String || action->text!="insert") return false;
    if (!jsonStringField(root,"token",1024,out.token) || out.token.empty() ||
        !jsonStringField(root,"requestToken",1024,out.requestToken) || out.requestToken.empty() ||
        !jsonStringField(root,"text",16384,out.text) ||
        !validInsertText(out.text)) return false;
    const auto *identity=root.find("identity");
    if (!identity || identity->type!=JsonValue::Type::Object) return false;
    std::uint64_t session=0,context=0,generation=0,ordinal=0,activeTab=0;
    if (!jsonInteger(*identity,"session",UINT32_MAX,session) || !session ||
        !jsonInteger(*identity,"contextGeneration",exactJsonIntegerMax,context) ||
        !jsonInteger(*identity,"compositionGeneration",exactJsonIntegerMax,generation) || !generation ||
        !jsonInteger(*identity,"ordinal",65535,ordinal) ||
        !jsonInteger(*identity,"activeTab",UINT32_MAX,activeTab) ||
        !jsonStringField(*identity,"dictionaryId",64,out.dictionaryId)) return false;
    const auto *kind=identity->find("targetKind");
    if (kind) {
        if (kind->type!=JsonValue::Type::String ||
            (kind->text!="candidate" && kind->text!="span")) return false;
        out.targetKind=kind->text;
    }
    const bool span=ordinal==0;
    if ((span && !out.targetKind.empty() && out.targetKind!="span") ||
        (!span && out.targetKind=="span") ||
        (!canonicalElectronicDictionaryId(out.dictionaryId) &&
         !canonicalSpanOnlyDictionaryId(out.dictionaryId)) ||
        (!span && !canonicalElectronicDictionaryId(out.dictionaryId))) return false;
    out.session=static_cast<uint32_t>(session);
    out.contextGeneration=context; out.compositionGeneration=generation;
    out.ordinal=static_cast<uint32_t>(ordinal);
    out.activeTab=static_cast<uint32_t>(activeTab);
    return true;
}
}
bool validInsertText(const std::string &text,std::size_t *units,std::size_t *bytes) {
    if (units) *units=0;
    if (bytes) *bytes=0;
    if (text.empty() || text.size()>16384 || !validUtf8(text) ||
        text.find("atok-image:")!=std::string::npos ||
        text.find("atok-copy:")!=std::string::npos) return false;
    std::size_t count=0;
    for (std::size_t i=0;i<text.size();) {
        const auto c=static_cast<unsigned char>(text[i]);
        std::uint32_t cp=0; std::size_t n=0;
        if (c<0x80) { cp=c; n=1; }
        else if (c<0xe0) { cp=c&0x1f; n=2; }
        else if (c<0xf0) { cp=c&0x0f; n=3; }
        else { cp=c&0x07; n=4; }
        for (std::size_t j=1;j<n;++j)
            cp=(cp<<6)|(static_cast<unsigned char>(text[i+j])&0x3f);
        if (cp<=0x1f || (cp>=0x7f && cp<=0x9f) ||
            cp==0x2028 || cp==0x2029 ||
            (cp>=0xe000 && cp<=0xf8ff) ||
            (cp>=0xfff9 && cp<=0xfffb)) return false;
        count+=cp>=0x10000?2:1;
        if (count>4096) return false;
        i+=n;
    }
    if (units) *units=count;
    if (bytes) *bytes=text.size();
    return true;
}
struct DetailBridge::Impl {
    fcitx::EventLoop &loop; int fd=-1; int pidfd=-1; size_t sent=0; std::string pending;
    DetailChildReaper *ownerReaper=nullptr;
    ChildReclaimerSet reclaimers;
    bool destroying=false;
    bool recoverableFailure=false;
    struct QueuedFrame {
        std::string bytes; size_t sent=0; bool audio=false; size_t rawBytes=0;
        uint32_t session=0, ordinal=0; uint64_t context=0, generation=0;
        std::string dictionaryId; bool span=false, display=false, hasAudio=false;
    };
    std::deque<QueuedFrame> frames;
    size_t ordinaryQueued=0, audioQueuedRaw=0;
    struct AudioIdentity { uint32_t session=0,ordinal=0; uint64_t context=0,generation=0; std::string dictionaryId; bool span=false; };
    std::optional<AudioIdentity> activeAudioDisplay;
    std::string readPending;
    NavigationHandler navigationHandler;
    NavigationAppliedHandler navigationAppliedHandler;
    InsertHandler insertHandler;
    bool insertCandidateCapability=false,insertSpanCapability=false;
    std::unique_ptr<fcitx::EventSourceIO> io;
    explicit Impl(fcitx::EventLoop &l,DetailChildReaper *reaper):loop(l),ownerReaper(reaper){}
    bool start(const std::string &path,const std::string &pane={}) {
        recoverableFailure=false;
        if (!safeExecutable(path)) { traceBridge("launch","unsafe"); return false; }
        auto spawnPidfd=resolvePidfdSpawn();
        if (!spawnPidfd) { traceBridge("launch","pidfd_spawn_unavailable"); return false; }
        if (!pidfdOperationsAvailable()) {
            traceBridge("launch","pidfd_operations_unavailable",errno);
            return false;
        }
        int pair[2]; if (socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair)<0) {
            traceBridge("launch","socket_failed",errno); return false;
        }
        posix_spawn_file_actions_t actions;
        int rc=posix_spawn_file_actions_init(&actions);
        if (rc) {
            close(pair[0]); close(pair[1]);
            traceBridge("launch","spawn_actions_failed",rc);
            return false;
        }
        rc=posix_spawn_file_actions_adddup2(&actions,pair[1],STDIN_FILENO);
        if (!rc) rc=posix_spawn_file_actions_addclose(&actions,pair[0]);
        if (!rc) rc=posix_spawn_file_actions_addclose(&actions,pair[1]);
        if (!rc) rc=posix_spawn_file_actions_addclosefrom_np(&actions,3);
        if (rc) {
            posix_spawn_file_actions_destroy(&actions);
            close(pair[0]); close(pair[1]);
            traceBridge("launch","spawn_actions_failed",rc);
            return false;
        }
        // A pane name selects a separate viewer instance of the same binary
        // (independent process, window and identity space). The default keeps
        // the historical single-argument spawn.
        std::vector<std::string> arguments{path};
        if (!pane.empty()) { arguments.push_back("--pane"); arguments.push_back(pane); }
        std::vector<char *> argv;
        argv.reserve(arguments.size()+1);
        for (auto &argument:arguments) argv.push_back(argument.data());
        argv.push_back(nullptr);
        int childPidfd=-1;
        rc=spawnPidfd(&childPidfd,path.c_str(),&actions,nullptr,argv.data(),environ);
        posix_spawn_file_actions_destroy(&actions); close(pair[1]);
        if (rc || childPidfd<0) {
            traceBridge("launch","spawn_failed",rc);
            if (childPidfd>=0) close(childPidfd);
            close(pair[0]); return false;
        }
        int flags=fcntl(pair[0],F_GETFL); if (flags<0 || fcntl(pair[0],F_SETFL,flags|O_NONBLOCK)<0) {
            traceBridge("launch","nonblock_failed",errno);
            close(pair[0]); pidfd=childPidfd; disable("nonblock_failed",errno); return false;
        }
        fd=pair[0]; pidfd=childPidfd; readPending.clear();
        io=loop.addIOEvent(fd,{fcitx::IOEventFlag::In,fcitx::IOEventFlag::Out,fcitx::IOEventFlag::Hup,fcitx::IOEventFlag::Err},
            [this](fcitx::EventSourceIO *,int,fcitx::IOEventFlags flags) {
                const bool in=flags.testAny(fcitx::IOEventFlags{fcitx::IOEventFlag::In});
                const bool hup=flags.testAny(fcitx::IOEventFlags{fcitx::IOEventFlag::Hup});
                const bool err=flags.testAny(fcitx::IOEventFlags{fcitx::IOEventFlag::Err});
                if (in && !readAvailable()) return true;
                if (fd<0) return true;
                if (hup || err) {
                    disable(err ? "err" : "hup",0,(hup ? 1 : 0)|(err ? 2 : 0));
                    return true;
                }
                flush(); return true;
            });
        refresh();
        traceBridge("launch","started");
        return true;
    }
    void refresh() {
        if (!io || fd<0) return;
        // The socket is duplex: the parent always mirrors the child's stdin.
        auto flags=fcitx::IOEventFlags{fcitx::IOEventFlag::In,fcitx::IOEventFlag::Hup,fcitx::IOEventFlag::Err};
        if (!pending.empty() || !frames.empty()) flags|=fcitx::IOEventFlag::Out;
        io->setEvents(flags);
    }
    bool matches(const QueuedFrame &f,uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &id,bool span) const {
        return f.session==s && f.context==c && f.generation==g && f.ordinal==o && f.dictionaryId==id && f.span==span;
    }
    bool matches(const AudioIdentity &f,uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &id,bool span) const {
        return f.session==s && f.context==c && f.generation==g && f.ordinal==o && f.dictionaryId==id && f.span==span;
    }
    bool samePage(const AudioIdentity &f,uint32_t s,uint64_t c,uint64_t g,uint32_t o,bool span) const {
        return f.session==s && f.context==c && f.generation==g && f.ordinal==o && f.span==span;
    }
    void discardQueued(uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &id,bool span,bool hideAll) {
        for (auto it=frames.begin();it!=frames.end();) {
            const bool same=it->session==s && it->context==c &&
                (hideAll ? it->generation<=g : it->span==span && matches(*it,s,c,g,o,id,span));
            if (same && it->sent==0 && (it->audio || it->display)) {
                if(it->audio) audioQueuedRaw-=std::min(audioQueuedRaw,it->rawBytes);
                else ordinaryQueued-=std::min(ordinaryQueued,it->bytes.size());
                it=frames.erase(it);
            } else ++it;
        }
        if(hideAll) activeAudioDisplay.reset();
    }
    void enqueueFrame(std::string value, bool audio=false, size_t raw=0,
                      uint32_t s=0,uint64_t c=0,uint64_t g=0,uint32_t o=0,
                      std::string id={},bool span=false,bool display=false,bool hasAudio=false) {
        frames.push_back({std::move(value),0,audio,raw,s,o,c,g,std::move(id),span,display,hasAudio});
    }
    void send(std::string value) {
        if (fd<0 || value.empty()) return;
        const size_t queued=pending.size()-sent+ordinaryQueued;
        if (queued+value.size()>MaxQueued) {
            traceBridge("send","queue_overflow",0,int(pending.size()-sent+value.size()));
            disable("queue_overflow");
            return;
        }
        if (sent) { pending.erase(0,sent); sent=0; }
        if (!pending.empty()) { enqueueFrame(std::move(pending)); ordinaryQueued+=frames.back().bytes.size(); pending.clear(); }
        enqueueFrame(std::move(value)); ordinaryQueued+=frames.back().bytes.size();
        refresh(); flush();
    }
    void sendDisplay(std::string value,uint32_t s,uint64_t c,uint64_t g,uint32_t o,
                     const std::string &id,bool span,bool hasAudio) {
        if(fd<0 || value.empty()) return;
        if(pending.size()-sent+ordinaryQueued+value.size()>MaxQueued) { disable("queue_overflow"); return; }
        QueuedFrame frameValue{std::move(value),0,false,0,s,o,c,g,id,span,true,hasAudio};
        ordinaryQueued+=frameValue.bytes.size(); frames.push_back(std::move(frameValue));
        refresh(); flush();
    }
    void sendControl(std::string value,uint32_t s,uint64_t c,uint64_t g,uint32_t o,
                     const std::string &id,bool span,bool hideAll) {
        if(fd<0 || value.empty()) return;
        bool transmittedAudio=false;
        for(auto it=frames.begin();it!=frames.end();) {
            const bool same=it->session==s && it->context==c &&
                (hideAll ? it->generation<=g : it->span==span && matches(*it,s,c,g,o,id,span));
            if(same && (it->audio || it->display)) {
                transmittedAudio|=it->audio && it->sent>0;
                if(it->sent==0) {
                    if(it->audio) audioQueuedRaw-=std::min(audioQueuedRaw,it->rawBytes);
                    else ordinaryQueued-=std::min(ordinaryQueued,it->bytes.size());
                    it=frames.erase(it); continue;
                }
            }
            ++it;
        }
        const bool wasActive=activeAudioDisplay && (hideAll ? activeAudioDisplay->session==s &&
            activeAudioDisplay->context==c && activeAudioDisplay->generation<=g :
            matches(*activeAudioDisplay,s,c,g,o,id,span));
        // A stop request terminates playback, not the retained page's ability
        // to replay its asset. Only a hide/new display clears that availability.
        if(hideAll && wasActive) activeAudioDisplay.reset();
        if(!hideAll && !wasActive && !transmittedAudio) { refresh(); flush(); return; }
        if(pending.size()-sent+ordinaryQueued+value.size()>MaxQueued) { disable("queue_overflow"); return; }
        QueuedFrame control{std::move(value),0,false,0,s,o,c,g,id,span,false,false};
        ordinaryQueued+=control.bytes.size();
        auto where=frames.begin();
        if(where!=frames.end() && where->sent>0) ++where;
        frames.insert(where,std::move(control));
        refresh(); flush();
    }
    void flush() {
        // Bound work per event-loop turn, but let a large audio transaction
        // make meaningful progress within the existing detail-display window.
        size_t budget=1024*1024;
        while (fd>=0 && budget && (!frames.empty() || sent<pending.size())) {
            if (frames.empty() && sent<pending.size()) { enqueueFrame(std::move(pending),false,0,0,0,0,0,{},false,false,false); frames.back().sent=sent; ordinaryQueued+=frames.back().bytes.size()-sent; pending.clear(); sent=0; }
            auto &current=frames.front();
            auto n=::send(fd,current.bytes.data()+current.sent,std::min(budget,current.bytes.size()-current.sent),MSG_NOSIGNAL);
            if (n<0 && errno==EINTR) continue;
            if (n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) break;
            if (n<=0) {
                traceBridge("send","send_failed",n<0 ? errno : 0,0);
                disable("send_failed");
                return;
            }
            current.sent+=size_t(n); budget-=size_t(n);
            if(current.sent==current.bytes.size()) {
                if(current.audio) audioQueuedRaw-=std::min(audioQueuedRaw,current.rawBytes);
                else ordinaryQueued-=std::min(ordinaryQueued,current.bytes.size());
                if(current.display) {
                    if(current.hasAudio)
                        activeAudioDisplay=AudioIdentity{current.session,current.ordinal,current.context,current.generation,current.dictionaryId,current.span};
                    else
                        activeAudioDisplay.reset();
                }
                frames.pop_front();
            }
        }
        if (sent==pending.size()) { pending.clear(); sent=0; }
        refresh();
    }
    bool queueAudio(const DictionaryEntry &entry, const DictionaryResource &r,uint32_t session,uint64_t cg,uint64_t gen,uint32_t ordinal,bool span,const std::string &displayId,const std::string &requestToken={},const std::string &lifecycleId={}) {
        if(r.data.empty() || (r.format!=16 && r.format!=17) || r.data.size()>4*1024*1024 || audioQueuedRaw+r.data.size()>8*1024*1024) return false;
        const std::string id=entry.id.utf8;
        const auto token=std::to_string(gen), dict=jsonString(id), identityId=jsonString(displayId);
        const auto requestField=requestToken.empty() ? std::string{} : ",\"requestToken\":"+jsonString(requestToken);
        for(size_t off=0;off<r.data.size();off+=65536) {
            const size_t end=std::min(r.data.size(),off+65536);
            std::string framed(4,'\0');
            framed.reserve((end-off+2)/3*4+512+id.size()+displayId.size());
            framed+="{\"version\":1,\"action\":\"audio-chunk\",\"token\":\""+token+"\"";
            framed+=requestField;
            framed+=",\"identity\":{\"session\":"+std::to_string(session)+",\"contextGeneration\":"+std::to_string(cg)+",\"compositionGeneration\":"+std::to_string(gen)+",\"ordinal\":"+std::to_string(ordinal)+",\"dictionaryId\":"+identityId+(span?",\"targetKind\":\"span\"":"")+"},\"dictionaryId\":"+dict+",\"key\":"+std::to_string(r.key)+",\"format\":"+std::to_string(r.format)+",\"total\":"+std::to_string(r.data.size())+",\"offset\":"+std::to_string(off)+",\"data\":";
            if(!appendJsonBase64(framed,r.data.data()+off,end-off)) { disable("audio_frame_invalid"); return false; }
            framed+="}";
            const size_t jsonBytes=framed.size()-4;
            if(jsonBytes==0 || jsonBytes>262144) { disable("audio_frame_invalid"); return false; }
            framed[0]=char(jsonBytes>>24); framed[1]=char(jsonBytes>>16);
            framed[2]=char(jsonBytes>>8); framed[3]=char(jsonBytes);
            enqueueFrame(std::move(framed),true,off+65536>=r.data.size() ? r.data.size() : 0,
                         session,cg,gen,ordinal,lifecycleId.empty()?displayId:lifecycleId,span,false,false);
        }
        audioQueuedRaw+=r.data.size();
        refresh(); flush();
        return fd>=0;
    }
    // Read bounded reverse frames from the same duplex socket. The caller (the
    // parent) is the only writer of display frames; the child writes at most
    // one small navigate request per display. Each frame is strictly validated
    // before the handler runs. Any malformed or oversized input disables only
    // the optional detail feature.
    bool readAvailable() {
        std::size_t budget=65536;
        char buffer[4096];
        while (fd>=0 && budget) {
            const auto n=::read(fd,buffer,sizeof buffer);
            if (n>0) {
                if (readPending.size()+std::size_t(n)>MaxReverseFrame+4) {
                    disable("read_overflow"); return false;
                }
                readPending.append(buffer,std::size_t(n));
                budget-=std::min<std::size_t>(budget,std::size_t(n));
                if (!drainFrames()) return false;
                continue;
            }
            if (n==0) {
                if (!readPending.empty()) { disable("read_eof_partial"); return false; }
                disable("read_eof"); return false;
            }
            if (errno==EINTR) continue;
            if (errno==EAGAIN || errno==EWOULDBLOCK) break;
            disable("read_failed",errno); return false;
        }
        return fd>=0;
    }
    bool drainFrames() {
        while (readPending.size()>=4) {
            const auto *p=reinterpret_cast<const unsigned char *>(readPending.data());
            const std::uint32_t length=(std::uint32_t(p[0])<<24)|(std::uint32_t(p[1])<<16)|
                (std::uint32_t(p[2])<<8)|p[3];
            if (length==0 || length>MaxReverseFrame) { disable("read_frame_length"); return false; }
            if (readPending.size()<std::size_t(length)+4) break;
            const auto payload=readPending.substr(4,length);
            readPending.erase(0,std::size_t(length)+4);
            if (!validUtf8(payload)) { disable("read_utf8"); return false; }
            JsonValue root;
            JsonParser parser(payload);
            if (!parser.parse(root)) { disable("read_json"); return false; }
             const auto *actionValue=root.find("action");
             if(actionValue && actionValue->type==JsonValue::Type::String &&
                actionValue->text=="navigation-applied") {
                 DetailNavigationApplied applied;
                 if(!decodeNavigationApplied(root,applied)) { disable("read_schema"); return false; }
                 if(navigationAppliedHandler) navigationAppliedHandler(applied);
                 if(fd<0) return false;
                  continue;
              }
              if(actionValue && actionValue->type==JsonValue::Type::String &&
                 actionValue->text=="insert") {
                  DetailInsertAction insert;
                  if(!decodeInsert(root,insert)) { disable("read_schema"); return false; }
                  if(insertHandler) insertHandler(insert);
                  if(fd<0) return false;
                  continue;
              }
             DetailNavigationAction action;
             if (!decodeNavigation(root,action)) { disable("read_schema"); return false; }
            // Current-span links are admitted to the Engine's provenance gate.
            // The viewer supersedes pending request tokens locally; the Engine
            // must mirror cancellation and reject replies for abandoned tokens.
            if (navigationHandler) navigationHandler(action);
            if (fd<0) return false;
        }
        return true;
    }
    bool navigationResult(const DetailNavigationResult &result) {
        if (fd<0) return false;
        const auto token=jsonString(result.token), request=jsonString(result.requestToken);
        const auto word=jsonString(result.word), dictionaryId=jsonString(result.dictionaryId);
        const auto id=jsonString(result.id), name=jsonString(result.name), body=jsonString(result.body);
        if (token.empty() || request.empty() || word.empty() || dictionaryId.empty() ||
            (!result.cancel && (id.empty() || name.empty() || body.empty()))) {
            traceBridge("frame","invalid"); return false;
        }
        auto makeJson=[&](bool omitBinary) {
        auto resources=resourceJson(result.resources,omitBinary);
        if(resources.empty()) resources="[]";
        return std::string("{\"version\":1,\"action\":\"navigation\",\"token\":")+token+
            ",\"requestToken\":"+request+",\"identity\":{\"session\":"+std::to_string(result.session)+
            ",\"contextGeneration\":"+std::to_string(result.contextGeneration)+
            ",\"compositionGeneration\":"+std::to_string(result.compositionGeneration)+
            ",\"ordinal\":"+std::to_string(result.ordinal)+",\"dictionaryId\":"+dictionaryId+
            "},\"word\":"+word+",\"miss\":"+(result.miss ? "true" : "false")+
            (result.pageToken.empty() ? "" : ",\"pageToken\":"+jsonString(result.pageToken)+
             ",\"revision\":"+std::to_string(result.revision)+",\"applyAck\":true")+
            (result.cancel ? ",\"cancel\":true" : "")+
            ",\"dictionary\":{\"id\":"+id+",\"name\":"+name+",\"format\":\"atok\",\"body\":"+body+",\"resources\":"+resources+"}}";
        };
        auto json=makeJson(false); auto framed=frame(json);
        if(framed.empty()) { json=makeJson(true); framed=frame(json); }
        if (framed.empty()) { traceBridge("frame","invalid"); return false; }
        const bool retainedAudio=activeAudioDisplay &&
            samePage(*activeAudioDisplay,result.session,result.contextGeneration,
                     result.compositionGeneration,result.ordinal,false);
        bool hasAudio=false;
        if(!result.miss && !result.cancel) {
            DictionaryEntry entry;
            entry.id.utf8=result.id;
            for(const auto &resource:result.resources)
                if(resource.type==3 && !resource.data.empty() && (resource.format==16 || resource.format==17))
                    hasAudio|=queueAudio(entry,resource,result.session,result.contextGeneration,
                                        result.compositionGeneration,result.ordinal,false,result.dictionaryId,
                                        result.requestToken,result.id);
        }
        if(!result.miss && !result.cancel)
            sendDisplay(std::move(framed),result.session,result.contextGeneration,
                        result.compositionGeneration,result.ordinal,result.id,false,
                        hasAudio || retainedAudio);
        else
            send(std::move(framed));
        return fd>=0;
    }
    void display(uint32_t session,uint64_t cg,uint64_t gen,uint32_t ordinal,const std::string &title,const std::string &body) {
        auto t=jsonString(title), b=jsonString(body);
        if (t.empty()||b.empty()) { traceBridge("frame","invalid"); disable("frame_invalid"); return; }
        std::string json="{\"version\":1,\"action\":\"display\",\"scope\":\"detail\",\"token\":\""+std::to_string(gen)+"\",\"identity\":{\"session\":"+
            std::to_string(session)+",\"contextGeneration\":"+std::to_string(cg)+",\"compositionGeneration\":"+
            std::to_string(gen)+",\"ordinal\":"+std::to_string(ordinal)+",\"dictionaryId\":\"homonym\"},\"format\":\"plain\",\"kind\":\"同音語情報\""+
            ",\"heading\":"+t+(insertCandidateCapability?",\"insertCapability\":1":"")+
            ",\"dictionaries\":[{\"id\":\"homonym\",\"name\":\"同音語情報\",\"body\":"+b+"}]}";
        auto framed=frame(json);
        if (framed.empty()) { traceBridge("frame","invalid"); disable("frame_invalid"); return; }
        sendDisplay(std::move(framed),session,cg,gen,ordinal,"homonym",false,false);
    }
    void display(uint32_t session,uint64_t cg,uint64_t gen,uint32_t ordinal,const std::string &title,
                 const std::string &body,const std::vector<DictionaryEntry> &entries,bool includeHomonym,const std::vector<HomonymEntry> &homonyms={},bool currentSpan=false,const std::string &preferredDictionaryId={},bool forceSelectIdentity=false) {
        if(homonyms.size()>ATOK_HOMONYM_MAX) {
            traceBridge("frame","homonym_count");
            /* Do not truncate or disable the optional helper. A newer request
             * generation suppresses the complete stale detail while preserving
             * the bridge and ordinary input. */
            hide(session,cg,gen,currentSpan);
            return;
        }
        if(entries.empty() && !includeHomonym) { traceBridge("frame","empty_dictionary_display"); return; }
        const bool preferredFound=!preferredDictionaryId.empty()&&std::any_of(entries.begin(),entries.end(),[&](const auto &e){return e.id.utf8==preferredDictionaryId;});
        const std::string displayId=preferredFound ? preferredDictionaryId :
            (includeHomonym ? "homonym" : entries.front().id.utf8);
        bool hasAudio=false;
        for(const auto &entry:entries) for(const auto &resource:entry.resources)
            if(resource.type==3 && !resource.data.empty() && (resource.format==16 || resource.format==17)) {
                hasAudio|=queueAudio(entry,resource,session,cg,gen,ordinal,currentSpan,displayId);
            }
        auto t=jsonString(title),b=jsonString(body);
        if(t.empty()||b.empty()) { traceBridge("frame","invalid"); return; }
        auto makeJson=[&](bool omitBinary) {
        std::string list="[";
        if(includeHomonym) {
            list+="{\"id\":\"homonym\",\"name\":\"同音語情報\",\"format\":\"plain\",\"body\":"+b;
            if(!homonyms.empty()) { list+=",\"sections\":["; bool first=true; for(const auto &h:homonyms) { auto heading=jsonString(h.title.utf8),text=jsonString(h.body.utf8); if(heading.empty()||text.empty()) { traceBridge("frame","invalid"); return std::string{}; } if(!first)list+=","; first=false; list+="{\"heading\":"+heading+",\"body\":"+text+"}"; } list+="]"; }
            list+="}";
        }
        for(const auto &entry:entries) {
            auto id=jsonString(entry.id.utf8),name=jsonString(entry.name.utf8),text=jsonString(entry.body.utf8);
            if(id.empty()||name.empty()||text.empty()) continue;
            if(list.size()>1) list+=",";
             auto resources=resourceJson(entry.resources,omitBinary); if(resources.empty()) resources="[]";
             list+="{\"id\":"+id+",\"name\":"+name+",\"format\":\"atok\",\"body\":"+text+",\"resources\":"+resources+"}";
        }
        list+="]";
        const std::string pageToken="span-page-"+std::to_string(session)+"-"+std::to_string(cg)+"-"+
            std::to_string(gen);
        return std::string("{\"version\":1,\"action\":\"display\",\"scope\":\"detail\",\"token\":\"")+std::to_string(gen)+
            "\",\"identity\":{\"session\":"+std::to_string(session)+",\"contextGeneration\":"+std::to_string(cg)+
            ",\"compositionGeneration\":"+std::to_string(gen)+",\"ordinal\":"+std::to_string(ordinal)+
              ",\"dictionaryId\":"+jsonString(displayId)+
              (currentSpan?",\"targetKind\":\"span\"":"")+
            "}"+
             (currentSpan?",\"applyAck\":true,\"pageToken\":"+jsonString(pageToken)+
             ",\"revision\":"+std::to_string(gen):"")+
             (forceSelectIdentity?",\"forceSelectIdentity\":true":"")+
             ",\"format\":\"plain\",\"kind\":"+(includeHomonym?"\"同音語情報\"":"\"電子辞典\"")+",\"heading\":"+t+
             ((currentSpan?insertSpanCapability:insertCandidateCapability)?",\"insertCapability\":1":"")+
             ",\"dictionaries\":"+list+"}";
        };
        auto json=makeJson(false); auto framed=frame(json);
        if(framed.empty()) { json=makeJson(true); framed=frame(json); }
        if(!framed.empty()) sendDisplay(std::move(framed),session,cg,gen,ordinal,displayId,currentSpan,hasAudio);
        else { traceBridge("frame","invalid"); disable("frame_invalid"); }
    }
    void hide(uint32_t session,uint64_t cg,uint64_t gen,bool currentSpan=false) {
        auto framed=frame("{\"version\":1,\"action\":\"hide\",\"scope\":\"detail\",\"identity\":{\"session\":"+std::to_string(session)+
            ",\"contextGeneration\":"+std::to_string(cg)+",\"compositionGeneration\":"+std::to_string(gen)+
            ",\"ordinal\":0,\"dictionaryId\":\"homonym\""+(currentSpan?",\"targetKind\":\"span\"":"")+"}}");
        if (framed.empty()) { traceBridge("frame","invalid"); return; }
        sendControl(std::move(framed),session,cg,gen,0,"homonym",currentSpan,true);
    }
    void stopAudio(uint32_t session,uint64_t cg,uint64_t gen,uint32_t ordinal,const std::string &dictionaryId,bool span=false) {
        auto id=jsonString(dictionaryId); if(id.empty()) return;
        const auto json="{\"version\":1,\"action\":\"stop-audio\",\"identity\":{\"session\":"+std::to_string(session)+",\"contextGeneration\":"+std::to_string(cg)+",\"compositionGeneration\":"+std::to_string(gen)+",\"ordinal\":"+std::to_string(ordinal)+",\"dictionaryId\":"+id+(span?",\"targetKind\":\"span\"":"")+"}}";
        auto f=frame(json); if(!f.empty()) sendControl(std::move(f),session,cg,gen,ordinal,dictionaryId,span,false);
    }
    void next(uint32_t session,uint64_t cg,uint64_t gen,uint32_t ordinal,const std::string &dictionaryId,bool currentSpan=false) {
        auto id=jsonString(dictionaryId); if(id.empty()) return;
        auto framed=frame("{\"version\":1,\"action\":\"next\",\"identity\":{\"session\":"+std::to_string(session)+
            ",\"contextGeneration\":"+std::to_string(cg)+",\"compositionGeneration\":"+std::to_string(gen)+
            ",\"ordinal\":"+std::to_string(ordinal)+",\"dictionaryId\":"+id+(currentSpan?",\"targetKind\":\"span\"":"")+"}}");
        if (!framed.empty()) send(std::move(framed));
    }
    void selectExplain(uint32_t session,uint64_t cg,uint64_t gen) {
        auto framed=frame("{\"version\":1,\"action\":\"select\",\"scope\":\"explain\",\"identity\":{\"session\":"+std::to_string(session)+
            ",\"contextGeneration\":"+std::to_string(cg)+",\"compositionGeneration\":"+std::to_string(gen)+
            ",\"ordinal\":0,\"dictionaryId\":\"explain\",\"targetKind\":\"explain\"}}");
        if (!framed.empty()) send(std::move(framed));
    }
    void selectDetail(uint32_t session,uint64_t cg,uint64_t gen,uint32_t ordinal,
                      const std::string &dictionaryId,bool currentSpan,uint32_t family,
                      const std::string &targetDictionaryId) {
        auto id=jsonString(dictionaryId); if(id.empty()) return;
        std::string json="{\"version\":1,\"action\":\"select\",\"scope\":\"detail\",\"identity\":{\"session\":"+
            std::to_string(session)+",\"contextGeneration\":"+std::to_string(cg)+
            ",\"compositionGeneration\":"+std::to_string(gen)+",\"ordinal\":"+std::to_string(ordinal)+
            ",\"dictionaryId\":"+id+(currentSpan?",\"targetKind\":\"span\"":"")+"}";
        if(family>=1 && family<=2) json+=",\"family\":"+std::to_string(family);
        if(!targetDictionaryId.empty()) {
            auto target=jsonString(targetDictionaryId);
            if(target.empty()) return;
            json+=",\"targetDictionaryId\":"+target;
        }
        json+="}";
        auto framed=frame(json);
        if (!framed.empty()) send(std::move(framed));
    }
    void explainDisplay(uint32_t session,uint64_t cg,uint64_t gen,const std::string &heading,
                        const std::vector<ExplainLine> &lines) {
        if(fd<0) return;
        if(lines.empty() || lines.size()>16) { traceBridge("frame","explain_lines"); return; }
        const auto name=jsonString(heading.empty() ? std::string("校正解説") : heading);
        const auto kind=jsonString(std::string("校正解説"));
        if(name.empty() || kind.empty()) { traceBridge("frame","explain_invalid"); return; }
        std::string body;
        std::string list="[";
        for(std::size_t i=0;i<lines.size();++i) {
            const auto &line=lines[i];
            if(line.type!=0 && line.type!=2 && line.type!=3 && line.type!=4) { traceBridge("frame","explain_type"); return; }
            const auto text=jsonString(line.text.utf8);
            const auto spans=jsonString(line.spans);
            if(text.empty() || spans.empty() || line.spans.size()!=std::size_t(line.text.offsets.size()-1) ||
               line.text.utf8.empty()) { traceBridge("frame","explain_invalid"); return; }
            for(char c:line.spans) if(c!='0' && c!='1') { traceBridge("frame","explain_spans"); return; }
            if(i) { list+=","; body+="\n"; }
            list+="{\"type\":"+std::to_string(line.type)+",\"text\":"+text+",\"spans\":"+spans+"}";
            body+=line.text.utf8;
        }
        list+="]";
        const auto bodyJson=jsonString(body);
        if(bodyJson.empty()) { traceBridge("frame","explain_invalid"); return; }
        const auto json=std::string("{\"version\":1,\"action\":\"display\",\"scope\":\"explain\",\"token\":\"")+std::to_string(gen)+
            "\",\"identity\":{\"session\":"+std::to_string(session)+",\"contextGeneration\":"+std::to_string(cg)+
            ",\"compositionGeneration\":"+std::to_string(gen)+",\"ordinal\":0,\"dictionaryId\":\"explain\""+
            ",\"targetKind\":\"explain\"},\"format\":\"explain\",\"kind\":"+kind+",\"heading\":"+name+
            ",\"dictionaries\":[{\"id\":\"explain\",\"name\":"+name+
            ",\"format\":\"explain\",\"body\":"+bodyJson+",\"lines\":"+list+"}]}";
        auto framed=frame(json);
        // Never truncate an explanation. An oversize frame is dropped whole so
        // the viewer keeps its previous content.
        if(framed.empty()) { traceBridge("frame","explain_oversize"); return; }
        sendDisplay(std::move(framed),session,cg,gen,0,"explain",false,false);
    }
    void explainHide(uint32_t session,uint64_t cg,uint64_t gen) {
        auto framed=frame("{\"version\":1,\"action\":\"hide\",\"scope\":\"explain\",\"identity\":{\"session\":"+std::to_string(session)+
            ",\"contextGeneration\":"+std::to_string(cg)+",\"compositionGeneration\":"+std::to_string(gen)+
            ",\"ordinal\":0,\"dictionaryId\":\"explain\",\"targetKind\":\"explain\"}}");
        if (framed.empty()) { traceBridge("frame","invalid"); return; }
        sendControl(std::move(framed),session,cg,gen,0,"explain",false,true);
    }
    void disable(const char *reason, int error=0, int flags=0) {
        traceBridge("stop",reason,error,flags);
        recoverableFailure=std::strcmp(reason,"hup")==0 || std::strcmp(reason,"err")==0 ||
            std::strcmp(reason,"read_eof")==0 || std::strcmp(reason,"read_failed")==0 ||
            std::strcmp(reason,"send_failed")==0;
        if (io) io->setEnabled(false);
        if (fd>=0) close(fd);
        fd=-1; pending.clear(); sent=0; readPending.clear(); frames.clear(); ordinaryQueued=audioQueuedRaw=0;
        activeAudioDisplay.reset();
        if (pidfd>=0) {
            auto childPidfd=pidfd; pidfd=-1;
            if (ownerReaper) {
                ownerReaper->impl_->add(childPidfd);
            } else if (destroying) {
                signalPidfd(childPidfd,SIGKILL);
                close(childPidfd);
            } else {
                reclaimers.add(loop,childPidfd);
            }
        }
    }
    ~Impl() {
        destroying=true;
        if (fd>=0 || pidfd>=0) disable("destructor");
        // Engine teardown destroys the reclaimer owners below. They cancel
        // timers, send a pidfd-targeted SIGKILL, and abandon waiting; a later
        // child exit is not guaranteed to be reaped after this point.
    }
};
DetailBridge::DetailBridge(fcitx::EventLoop &loop,DetailChildReaper *reaper):impl_(std::make_unique<Impl>(loop,reaper)){}
DetailBridge::~DetailBridge()=default;
bool DetailBridge::start(const std::string &path,const std::string &pane) { return impl_->start(path,pane); }
bool DetailBridge::enabled() const { return impl_->fd>=0; }
bool DetailBridge::recoverableFailure() const { return impl_->recoverableFailure; }
void DetailBridge::setNavigationHandler(NavigationHandler handler) { impl_->navigationHandler=std::move(handler); }
void DetailBridge::setNavigationAppliedHandler(NavigationAppliedHandler handler) { impl_->navigationAppliedHandler=std::move(handler); }
void DetailBridge::setInsertHandler(InsertHandler handler) { impl_->insertHandler=std::move(handler); }
void DetailBridge::setInsertCapability(bool candidates,bool spans) {
    impl_->insertCandidateCapability=candidates;
    impl_->insertSpanCapability=spans;
}
bool DetailBridge::navigationResult(const DetailNavigationResult &result) { return impl_->navigationResult(result); }
void DetailBridge::display(uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &t,const std::string &b) { impl_->display(s,c,g,o,t,b); }
void DetailBridge::display(uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &t,const std::string &b,const std::vector<DictionaryEntry> &d,bool h) { impl_->display(s,c,g,o,t,b,d,h); }
void DetailBridge::display(uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &t,const std::string &b,const std::vector<DictionaryEntry> &d,bool h,const std::vector<HomonymEntry> &v,bool span,const std::string &preferred,bool forceSelectIdentity) { impl_->display(s,c,g,o,t,b,d,h,v,span,preferred,forceSelectIdentity); }
void DetailBridge::hide(uint32_t s,uint64_t c,uint64_t g,bool span) { impl_->hide(s,c,g,span); }
void DetailBridge::explainDisplay(uint32_t s,uint64_t c,uint64_t g,const std::string &heading,const std::vector<ExplainLine> &lines) { impl_->explainDisplay(s,c,g,heading,lines); }
void DetailBridge::explainHide(uint32_t s,uint64_t c,uint64_t g) { impl_->explainHide(s,c,g); }
void DetailBridge::stopAudio(uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &id,bool span) { impl_->stopAudio(s,c,g,o,id,span); }
void DetailBridge::next(uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &d,bool span) { impl_->next(s,c,g,o,d,span); }
void DetailBridge::selectExplain(uint32_t s,uint64_t c,uint64_t g) { impl_->selectExplain(s,c,g); }
void DetailBridge::selectDetail(uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &d,bool span,uint32_t family,const std::string &target) { impl_->selectDetail(s,c,g,o,d,span,family,target); }
void DetailBridge::disable() { impl_->disable("requested"); }
}
