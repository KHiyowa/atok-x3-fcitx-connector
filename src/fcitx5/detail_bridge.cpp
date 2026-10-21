#define _GNU_SOURCE 1
#include "detail_bridge.h"
#include "trace_flags.h"
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <spawn.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <thread>
#include <chrono>
#include <unistd.h>

extern char **environ;
namespace atok {
namespace {
constexpr size_t MaxQueued = 512 * 1024;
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
void reapLater(pid_t pid) {
    if (pid<=0) return;
    // The waiter is detached from Fcitx's event thread. It polls with WNOHANG
    // and never blocks input, and its lifetime is independent of the bridge.
    try {
        std::thread([pid] {
            int status=0;
            for (;;) {
                auto result=waitpid(pid,&status,WNOHANG);
                if (result==pid || (result<0 && errno==ECHILD)) return;
                if (result<0 && errno!=EINTR) return;
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
        }).detach();
    } catch (...) { /* Never turn an optional helper reap failure into input failure. */ }
}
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
}
struct DetailBridge::Impl {
    fcitx::EventLoop &loop; int fd=-1; pid_t pid=-1; size_t sent=0; std::string pending;
    std::unique_ptr<fcitx::EventSourceIO> io;
    explicit Impl(fcitx::EventLoop &l):loop(l){}
    bool start(const std::string &path) {
        if (!safeExecutable(path)) { traceBridge("launch","unsafe"); return false; }
        int pair[2]; if (socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair)<0) {
            traceBridge("launch","socket_failed",errno); return false;
        }
        posix_spawn_file_actions_t actions; posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions,pair[1],STDIN_FILENO);
        posix_spawn_file_actions_addclose(&actions,pair[0]);
        posix_spawn_file_actions_addclose(&actions,pair[1]);
        posix_spawn_file_actions_addclosefrom_np(&actions,3);
        char *argv[]={const_cast<char *>(path.c_str()),nullptr}; pid_t child=-1;
        int rc=posix_spawn(&child,path.c_str(),&actions,nullptr,argv,environ);
        posix_spawn_file_actions_destroy(&actions); close(pair[1]);
        if (rc || child<=0) {
            traceBridge("launch","spawn_failed",rc);
            close(pair[0]); return false;
        }
        int flags=fcntl(pair[0],F_GETFL); if (flags<0 || fcntl(pair[0],F_SETFL,flags|O_NONBLOCK)<0) {
            traceBridge("launch","nonblock_failed",errno);
            close(pair[0]); pid=child; disable("nonblock_failed",errno); return false;
        }
        fd=pair[0]; pid=child;
        io=loop.addIOEvent(fd,{fcitx::IOEventFlag::Out,fcitx::IOEventFlag::Hup,fcitx::IOEventFlag::Err},
            [this](fcitx::EventSourceIO *,int,fcitx::IOEventFlags flags) {
                const bool hup=flags.testAny(fcitx::IOEventFlags{fcitx::IOEventFlag::Hup});
                const bool err=flags.testAny(fcitx::IOEventFlags{fcitx::IOEventFlag::Err});
                if (hup || err) {
                    disable(err ? "err" : "hup",0,(hup ? 1 : 0)|(err ? 2 : 0));
                    return true;
                }
                flush(); return true;
            });
        traceBridge("launch","started");
        return true;
    }
    void refresh() {
        if (!io || fd<0) return;
        auto flags=fcitx::IOEventFlags{fcitx::IOEventFlag::Hup,fcitx::IOEventFlag::Err};
        if (!pending.empty()) flags|=fcitx::IOEventFlag::Out;
        io->setEvents(flags);
    }
    void send(std::string value) {
        if (fd<0 || value.empty()) return;
        if (pending.size()-sent+value.size()>MaxQueued) {
            traceBridge("send","queue_overflow",0,int(pending.size()-sent+value.size()));
            disable("queue_overflow");
            return;
        }
        if (sent) { pending.erase(0,sent); sent=0; }
        pending+=value; refresh(); flush();
    }
    void flush() {
        size_t budget=65536;
        while (fd>=0 && sent<pending.size() && budget) {
            auto n=::send(fd,pending.data()+sent,std::min(budget,pending.size()-sent),MSG_NOSIGNAL);
            if (n<0 && errno==EINTR) continue;
            if (n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) break;
            if (n<=0) {
                traceBridge("send","send_failed",n<0 ? errno : 0,0);
                disable("send_failed");
                return;
            }
            sent+=size_t(n); budget-=size_t(n);
        }
        if (sent==pending.size()) { pending.clear(); sent=0; }
        refresh();
    }
    void display(uint32_t session,uint64_t cg,uint64_t gen,uint32_t ordinal,const std::string &title,const std::string &body) {
        auto t=jsonString(title), b=jsonString(body);
        if (t.empty()||b.empty()) { traceBridge("frame","invalid"); disable("frame_invalid"); return; }
        std::string json="{\"version\":1,\"action\":\"display\",\"token\":\""+std::to_string(gen)+"\",\"identity\":{\"session\":"+
            std::to_string(session)+",\"contextGeneration\":"+std::to_string(cg)+",\"compositionGeneration\":"+
            std::to_string(gen)+",\"ordinal\":"+std::to_string(ordinal)+",\"dictionaryId\":\"homonym\"},\"format\":\"plain\",\"kind\":\"同音語情報\""+
            ",\"heading\":"+t+",\"dictionaries\":[{\"id\":\"homonym\",\"name\":\"同音語情報\",\"body\":"+b+"}]}";
        auto framed=frame(json);
        if (framed.empty()) { traceBridge("frame","invalid"); disable("frame_invalid"); return; }
        send(std::move(framed));
    }
    void display(uint32_t session,uint64_t cg,uint64_t gen,uint32_t ordinal,const std::string &title,
                 const std::string &body,const std::vector<DictionaryEntry> &entries,bool includeHomonym,const std::vector<HomonymEntry> &homonyms={}) {
        if(homonyms.size()>9) { traceBridge("frame","homonym_count"); disable("frame_invalid"); return; }
        auto t=jsonString(title),b=jsonString(body);
        if(t.empty()||b.empty()) { traceBridge("frame","invalid"); return; }
        std::string list="[";
        if(includeHomonym) {
            list+="{\"id\":\"homonym\",\"name\":\"同音語情報\",\"format\":\"plain\",\"body\":"+b;
            if(!homonyms.empty()) { list+=",\"sections\":["; bool first=true; for(const auto &h:homonyms) { auto heading=jsonString(h.title.utf8),text=jsonString(h.body.utf8); if(heading.empty()||text.empty()) { traceBridge("frame","invalid"); return; } if(!first)list+=","; first=false; list+="{\"heading\":"+heading+",\"body\":"+text+"}"; } list+="]"; }
            list+="}";
        }
        for(const auto &entry:entries) {
            auto id=jsonString(entry.id.utf8),name=jsonString(entry.name.utf8),text=jsonString(entry.body.utf8);
            if(id.empty()||name.empty()||text.empty()) continue;
            if(list.size()>1) list+=",";
            list+="{\"id\":"+id+",\"name\":"+name+",\"format\":\"atok\",\"body\":"+text+"}";
        }
        list+="]";
        std::string json="{\"version\":1,\"action\":\"display\",\"token\":\""+std::to_string(gen)+
            "\",\"identity\":{\"session\":"+std::to_string(session)+",\"contextGeneration\":"+std::to_string(cg)+
            ",\"compositionGeneration\":"+std::to_string(gen)+",\"ordinal\":"+std::to_string(ordinal)+
            ",\"dictionaryId\":"+(includeHomonym?"\"homonym\"":jsonString(entries.front().id.utf8))+
            "},\"format\":\"plain\",\"kind\":"+(includeHomonym?"\"同音語情報\"":"\"電子辞典\"")+",\"heading\":"+t+
            ",\"dictionaries\":"+list+"}";
        auto framed=frame(json); if(!framed.empty()) send(std::move(framed)); else { traceBridge("frame","invalid"); disable("frame_invalid"); }
    }
    void hide(uint32_t session,uint64_t cg,uint64_t gen) {
        auto framed=frame("{\"version\":1,\"action\":\"hide\",\"identity\":{\"session\":"+std::to_string(session)+
            ",\"contextGeneration\":"+std::to_string(cg)+",\"compositionGeneration\":"+std::to_string(gen)+
            ",\"ordinal\":0,\"dictionaryId\":\"homonym\"}}");
        if (framed.empty()) { traceBridge("frame","invalid"); return; }
        send(std::move(framed));
    }
    void next(uint32_t session,uint64_t cg,uint64_t gen,uint32_t ordinal,const std::string &dictionaryId) {
        auto id=jsonString(dictionaryId); if(id.empty()) return;
        auto framed=frame("{\"version\":1,\"action\":\"next\",\"identity\":{\"session\":"+std::to_string(session)+
            ",\"contextGeneration\":"+std::to_string(cg)+",\"compositionGeneration\":"+std::to_string(gen)+
            ",\"ordinal\":"+std::to_string(ordinal)+",\"dictionaryId\":"+id+"}}");
        if (!framed.empty()) send(std::move(framed));
    }
    void disable(const char *reason, int error=0, int flags=0) {
        traceBridge("stop",reason,error,flags);
        if (io) io->setEnabled(false);
        if (fd>=0) close(fd);
        fd=-1; pending.clear(); sent=0;
        if (pid>0) { auto child=pid; pid=-1; reapLater(child); }
    }
    ~Impl() {
        if (fd>=0 || pid>0) disable("destructor");
    }
};
DetailBridge::DetailBridge(fcitx::EventLoop &loop):impl_(std::make_unique<Impl>(loop)){}
DetailBridge::~DetailBridge()=default;
bool DetailBridge::start(const std::string &path) { return impl_->start(path); }
bool DetailBridge::enabled() const { return impl_->fd>=0; }
void DetailBridge::display(uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &t,const std::string &b) { impl_->display(s,c,g,o,t,b); }
void DetailBridge::display(uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &t,const std::string &b,const std::vector<DictionaryEntry> &d,bool h) { impl_->display(s,c,g,o,t,b,d,h); }
void DetailBridge::display(uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &t,const std::string &b,const std::vector<DictionaryEntry> &d,bool h,const std::vector<HomonymEntry> &v) { impl_->display(s,c,g,o,t,b,d,h,v); }
void DetailBridge::hide(uint32_t s,uint64_t c,uint64_t g) { impl_->hide(s,c,g); }
void DetailBridge::next(uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &d) { impl_->next(s,c,g,o,d); }
void DetailBridge::disable() { impl_->disable("requested"); }
}
