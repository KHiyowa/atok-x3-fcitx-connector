#define _GNU_SOURCE 1
#include "settings_broker.h"
#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace atok {
SettingsBroker::SettingsBroker(fcitx::EventLoop &loop,Submit submit)
    : loop_(loop),submit_(std::move(submit)) {}
SettingsBroker::~SettingsBroker() {
    closePeer();
    if (listenerSource_) listenerSource_->setEnabled(false);
    if (listener_>=0) { ::close(listener_); unlink(path_.c_str()); }
}
bool SettingsBroker::listen(const std::string &path) {
    sockaddr_un address{}; address.sun_family=AF_UNIX;
    auto slash=path.find_last_of('/'); struct stat st{};
    if (listener_>=0 || path.empty() || path[0]!='/' || path.size()>=sizeof(address.sun_path) ||
        slash==std::string::npos || slash==0 ||
        lstat(path.substr(0,slash).c_str(),&st)<0 || !S_ISDIR(st.st_mode) ||
        st.st_uid!=geteuid() || (st.st_mode&077)) return false;
    std::strcpy(address.sun_path,path.c_str());
    int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
    if (fd<0) return false;
    auto mask=umask(077);
    int bound=bind(fd,reinterpret_cast<sockaddr *>(&address),sizeof(address));
    umask(mask);
    if (bound<0) { ::close(fd); return false; } // Never remove an existing path.
    if (::listen(fd,1)<0) { ::close(fd); unlink(path.c_str()); return false; }
    listener_=fd; path_=path;
    listenerSource_=loop_.addIOEvent(fd,fcitx::IOEventFlag::In,
        [this](fcitx::EventSourceIO *,int,fcitx::IOEventFlags) { accept(); return true; });
    return true;
}
void SettingsBroker::accept() {
    int fd=accept4(listener_,nullptr,nullptr,SOCK_NONBLOCK|SOCK_CLOEXEC);
    if (fd<0) return;
    ucred cred{}; socklen_t n=sizeof(cred);
    if (peer_>=0 || pending_ || getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&cred,&n)<0 ||
        cred.uid!=geteuid()) { ::close(fd); return; }
    peer_=fd; request_=0; input_.clear(); output_.clear(); sent_=0;
    source_=loop_.addIOEvent(fd,fcitx::IOEventFlag::In,
        [this](fcitx::EventSourceIO *,int,fcitx::IOEventFlags flags) { io(flags); return true; });
    timer_=loop_.addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+10000000,0,
        [this](fcitx::EventSourceTime *,uint64_t) { closePeer(); return true; });
}
void SettingsBroker::closePeer() {
    if (source_) source_->setEnabled(false);
    if (timer_) timer_->setEnabled(false);
    if (peer_>=0) ::close(peer_);
    peer_=-1; input_.clear(); output_.clear(); sent_=0;
    // pending_ is retained until worker DONE: disconnected Save must not be replayed.
}
void SettingsBroker::interest() {
    if (peer_<0) return;
    auto flags=fcitx::IOEventFlags(fcitx::IOEventFlag::In);
    if (sent_<output_.size()) flags|=fcitx::IOEventFlag::Out;
    source_->setEvents(flags);
}
void SettingsBroker::io(fcitx::IOEventFlags flags) {
    if (flags.testAny(fcitx::IOEventFlags{fcitx::IOEventFlag::Hup,fcitx::IOEventFlag::Err})) {
        closePeer(); return;
    }
    if (flags.test(fcitx::IOEventFlag::In)) {
        uint8_t data[4096];
        auto n=recv(peer_,data,sizeof(data),0);
        if (n==0 || (n<0 && errno!=EINTR && errno!=EAGAIN && errno!=EWOULDBLOCK)) {
            closePeer(); return;
        }
        if (n>0) {
            if (pending_ || sent_<output_.size() || input_.size()+n>MaxFrame+4) { closePeer(); return; }
            timer_->setTime(fcitx::now(CLOCK_MONOTONIC)+10000000); timer_->setOneShot();
            input_.insert(input_.end(),data,data+n);
            if (input_.size()>=4) {
                auto length=u32(input_.data());
                if (length<20 || length>MaxFrame) { closePeer(); return; }
                if (input_.size()>=length+4) {
                    if (input_.size()!=length+4 || u32(input_.data()+4)!=3 ||
                        !u32(input_.data()+12) || u32(input_.data()+16)!=0) { closePeer(); return; }
                    auto type=u32(input_.data()+8);
                    if (type!=SettingsRead && type!=SettingsApply) { closePeer(); return; }
                    request_=u32(input_.data()+12);
                    Bytes payload(input_.begin()+20,input_.end()); input_.clear(); pending_=true;
                    timer_->setTime(fcitx::now(CLOCK_MONOTONIC)+10000000); timer_->setOneShot();
                    if (!submit_(type,payload)) {
                        Reply r; r.type=Error; r.code=3; reply(r); r.type=Done; reply(r);
                    }
                }
            }
        }
    }
    if (peer_>=0 && flags.test(fcitx::IOEventFlag::Out) && sent_<output_.size()) {
        auto n=send(peer_,output_.data()+sent_,output_.size()-sent_,MSG_NOSIGNAL);
        if (n<0 && (errno==EINTR || errno==EAGAIN || errno==EWOULDBLOCK)) return;
        if (n<=0) { closePeer(); return; }
        sent_+=n;
        if (sent_==output_.size()) {
            output_.clear(); sent_=0;
            if (!pending_ && input_.empty()) timer_->setEnabled(false);
        }
    }
    interest();
}
void SettingsBroker::reply(const Reply &r) {
    if (!pending_) return;
    if (r.type!=SettingsSnapshot && r.type!=Error && r.type!=Done) return;
    if (peer_>=0) {
        Bytes payload=r.payload;
        if (r.type==Error || r.type==Done) payload=integers({r.code});
        auto frame=encode({r.type,0,std::move(payload)},request_);
        if (output_.size()+frame.size()>2*MaxFrame) closePeer();
        else { output_.insert(output_.end(),frame.begin(),frame.end()); interest(); }
    }
    if (r.type==Done) pending_=false;
}
void SettingsBroker::failure() { pending_=false; closePeer(); }
}
