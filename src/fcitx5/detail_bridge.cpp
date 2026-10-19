#define _GNU_SOURCE 1
#include "detail_bridge.h"
#include <algorithm>
#include <cerrno>
#include <csignal>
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
        if (!safeExecutable(path)) return false;
        int pair[2]; if (socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,pair)<0) return false;
        posix_spawn_file_actions_t actions; posix_spawn_file_actions_init(&actions);
        posix_spawn_file_actions_adddup2(&actions,pair[1],STDIN_FILENO);
        posix_spawn_file_actions_addclose(&actions,pair[0]);
        posix_spawn_file_actions_addclose(&actions,pair[1]);
        posix_spawn_file_actions_addclosefrom_np(&actions,3);
        char *argv[]={const_cast<char *>(path.c_str()),nullptr}; pid_t child=-1;
        int rc=posix_spawn(&child,path.c_str(),&actions,nullptr,argv,environ);
        posix_spawn_file_actions_destroy(&actions); close(pair[1]);
        if (rc || child<=0) { close(pair[0]); return false; }
        int flags=fcntl(pair[0],F_GETFL); if (flags<0 || fcntl(pair[0],F_SETFL,flags|O_NONBLOCK)<0) {
            close(pair[0]); pid=child; disable(); return false;
        }
        fd=pair[0]; pid=child;
        io=loop.addIOEvent(fd,{fcitx::IOEventFlag::Out,fcitx::IOEventFlag::Hup,fcitx::IOEventFlag::Err},
            [this](fcitx::EventSourceIO *,int,fcitx::IOEventFlags flags) {
                if (flags.testAny(fcitx::IOEventFlags{fcitx::IOEventFlag::Hup,fcitx::IOEventFlag::Err})) { disable(); return true; }
                flush(); return true;
            });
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
        if (pending.size()-sent+value.size()>MaxQueued) { disable(); return; }
        if (sent) { pending.erase(0,sent); sent=0; }
        pending+=value; refresh(); flush();
    }
    void flush() {
        size_t budget=65536;
        while (fd>=0 && sent<pending.size() && budget) {
            auto n=::send(fd,pending.data()+sent,std::min(budget,pending.size()-sent),MSG_NOSIGNAL);
            if (n<0 && errno==EINTR) continue;
            if (n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) break;
            if (n<=0) { disable(); return; }
            sent+=size_t(n); budget-=size_t(n);
        }
        if (sent==pending.size()) { pending.clear(); sent=0; }
        refresh();
    }
    void display(uint32_t session,uint64_t cg,uint64_t gen,uint32_t ordinal,const std::string &title,const std::string &body) {
        auto t=jsonString(title), b=jsonString(body); if (t.empty()||b.empty()) { disable(); return; }
        std::string json="{\"version\":1,\"action\":\"display\",\"token\":\""+std::to_string(gen)+"\",\"identity\":{\"session\":"+
            std::to_string(session)+",\"contextGeneration\":"+std::to_string(cg)+",\"compositionGeneration\":"+
            std::to_string(gen)+",\"ordinal\":"+std::to_string(ordinal)+",\"dictionaryId\":\"homonym\"},\"format\":\"plain\",\"kind\":\"同音語用例\""+
            ",\"heading\":"+t+",\"dictionaries\":[{\"id\":\"homonym\",\"name\":\"同音語用例\",\"body\":"+b+"}]}";
        send(frame(json));
    }
    void hide(uint32_t session,uint64_t cg,uint64_t gen) {
        send(frame("{\"version\":1,\"action\":\"hide\",\"identity\":{\"session\":"+std::to_string(session)+
            ",\"contextGeneration\":"+std::to_string(cg)+",\"compositionGeneration\":"+std::to_string(gen)+
            ",\"ordinal\":0,\"dictionaryId\":\"homonym\"}}"));
    }
    void disable() {
        if (io) io->setEnabled(false);
        if (fd>=0) close(fd);
        fd=-1; pending.clear(); sent=0;
        if (pid>0) { auto child=pid; pid=-1; reapLater(child); }
    }
    ~Impl() {
        if (fd>=0) close(fd);
        if (pid>0) { auto child=pid; pid=-1; reapLater(child); }
    }
};
DetailBridge::DetailBridge(fcitx::EventLoop &loop):impl_(std::make_unique<Impl>(loop)){}
DetailBridge::~DetailBridge()=default;
bool DetailBridge::start(const std::string &path) { return impl_->start(path); }
bool DetailBridge::enabled() const { return impl_->fd>=0; }
void DetailBridge::display(uint32_t s,uint64_t c,uint64_t g,uint32_t o,const std::string &t,const std::string &b) { impl_->display(s,c,g,o,t,b); }
void DetailBridge::hide(uint32_t s,uint64_t c,uint64_t g) { impl_->hide(s,c,g); }
void DetailBridge::disable() { impl_->disable(); }
}
