#define _GNU_SOURCE 1
#include "aux_service.h"
#include "kana_save_policy.h"
#include "native_save_policy.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <stdexcept>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

namespace atok {
namespace {
constexpr uint32_t WireError=104, WireDone=105;
// Installed settings role: the wire type that creates a native-store GUI
// context. Kept local so the shared client protocol header stays untouched.
constexpr uint32_t wireCreateNativeGui=15;
bool diag() { const char *v=std::getenv("ATOK_IPC_DIAG"); return v && std::strcmp(v,"1")==0; }
void log(const char *event,uint32_t id=0,uint32_t sid=0,uint32_t type=0,uint64_t tag=0,uint64_t generation=0) {
    if (diag()) std::fprintf(stderr,"ATOK_IPC_DIAG component=gui event=%s id=%u session=%u type=%u auxTag=%llu generation=%llu\n",event,id,sid,type,(unsigned long long)tag,(unsigned long long)generation);
}
Bytes word(uint32_t value) { return integers({value}); }
bool validAuxPayload(const Bytes &p, uint32_t &command) {
    if (p.size()<12 || u32(p.data())!=4) return false;
    const uint32_t ni=u32(p.data()+4), ns=u32(p.data()+8);
    if (ni>4096 || ns>4096 || uint64_t(12)+uint64_t(ni)*4>p.size() || ni<3) return false;
    command=u32(p.data()+12+8);
    size_t off=12+size_t(ni)*4;
    for (uint32_t i=0;i<ns;++i) {
        if (off+4>p.size()) return false;
        uint32_t n=u32(p.data()+off); off+=4;
        if (n>4096 || uint64_t(n)*2>p.size()-off) return false;
        bool high=false;
        for (uint32_t j=0;j<n;++j) {
            uint32_t c=uint32_t(p[off])<<8|p[off+1]; off+=2;
            if (!c || (high && (c<0xdc00 || c>0xdfff)) || (!high && c>=0xdc00 && c<=0xdfff)) return false;
            high=c>=0xd800 && c<=0xdbff;
        }
        if (high) return false;
    }
    if (off!=p.size()) return false;
    const uint32_t first=u32(p.data()+12), second=u32(p.data()+16);
    if (command==0x04200005 || command==0x04200006)
        return ni==4 && ns==1 && first==4 && second==1;
    if (command==0x04200004)
        return (ni==5 && ns==3 && first==5 && second==3) ||
               (ni==5 && ns==1 && first==5 && second==1);
    if (command==0x04200003) return ni==5 && ns>=2;
    if (command==0x0420000a) return ni==4 && ns==0 && first==4 && second==0;
    if (command==0xff200000) return ni==7 && ns==0 && first==ni && second==ns;
    if (command==0xff200001) return ni==5 && ns==3;
    if (command==0xff200004 || command==0xff200006 || command==0xff200007 ||
        command==0xff200009 || command==0xff200012 || command==0xff200013)
        return ni>=2 && first==ni && second==ns;
    return false;
}
bool validSaveReply(const Bytes &p,uint32_t command,uint32_t token) {
    if(p.size()<36||u32(p.data())!=4||u32(p.data()+4)!=6||u32(p.data()+8)!=0||p.size()!=36)return false;
    return u32(p.data()+12)==6&&u32(p.data()+16)==0&&u32(p.data()+20)==command+0x00100000u&&u32(p.data()+24)==token&&u32(p.data()+28)==1&&u32(p.data()+32)==0;
}
bool validNativeReply(const Bytes &p,uint32_t command,uint32_t echo) {
    return p.size()==36 && u32(p.data())==4 && u32(p.data()+4)==6 && u32(p.data()+8)==0 &&
        u32(p.data()+12)==6 && u32(p.data()+16)==0 && u32(p.data()+20)==command+0x00100000u &&
        u32(p.data()+24)==echo && u32(p.data()+28)==1 && u32(p.data()+32)==0;
}
bool validNativeSavePayload(const Bytes &p, uint32_t &command) {
    if (p.size()<12 || u32(p.data())!=4) return false;
    const uint32_t ni=u32(p.data()+4), ns=u32(p.data()+8);
    if (!ni || ni>4096 || ns>4096 || uint64_t(12)+uint64_t(ni)*4>p.size()) return false;
    std::vector<uint32_t> ints(ni);
    for (uint32_t i=0;i<ni;++i) ints[i]=u32(p.data()+12+4*i);
    command=ni>=3?ints[2]:0;
    size_t off=12+size_t(ni)*4;
    std::vector<aux_value> values(ns);
    for (uint32_t i=0;i<ns;++i) {
        if (off+4>p.size()) return false;
        uint32_t n=u32(p.data()+off); off+=4;
        if (n>32768 || uint64_t(n)*2>p.size()-off) return false;
        values[i].length=n;
        values[i].units=static_cast<uint16_t *>(std::malloc(size_t(n)*sizeof(uint16_t)));
        if (n && !values[i].units) { for (uint32_t j=0;j<i;++j) std::free(values[j].units); return false; }
        for (uint32_t j=0;j<n;++j) { values[i].units[j]=uint16_t(p[off])<<8|p[off+1]; off+=2; }
    }
    bool valid=off==p.size() && native_save_payload_allowed(4,ints.data(),ni,values.data(),ns);
    for (auto &v:values) std::free(v.units);
    return valid;
}
bool validDicutPayload(const Bytes &p) {
    if (p.size()<24 || u32(p.data())!=5) return false;
    const uint32_t ni=u32(p.data()+4), ns=u32(p.data()+8);
    if (ni<3 || ni>4096 || ns>4096 || uint64_t(12)+uint64_t(ni)*4>p.size()) return false;
    if (u32(p.data()+12)!=ni || u32(p.data()+16)!=ns) return false;
    const uint32_t command=u32(p.data()+20);
    if ((command&0xff000000u)!=0xff000000u && (command&0xffff0000u)!=0x05200000u) return false;
    size_t off=12+size_t(ni)*4;
    for (uint32_t i=0;i<ns;++i) {
        if (off+4>p.size()) return false;
        const uint32_t n=u32(p.data()+off); off+=4;
        if (n>32768 || uint64_t(n)*2>p.size()-off) return false;
        bool high=false;
        for (uint32_t j=0;j<n;++j) {
            const uint32_t c=uint32_t(p[off])<<8|p[off+1]; off+=2;
            if (!c || (high && (c<0xdc00 || c>0xdfff)) || (!high && c>=0xdc00 && c<=0xdfff)) return false;
            high=c>=0xd800 && c<=0xdbff;
        }
        if (high) return false;
    }
    return off==p.size();
}
}
AuxService::AuxService(fcitx::EventLoop &loop, Enqueue enqueue, BindingGetter binding, Allocate allocate, CancelQueued cancel, bool allowKanaSave, SaveCallback saveCallback, bool allowNativeSave, bool allowDicutInitialView, bool installed)
    : loop_(loop), enqueue_(std::move(enqueue)), bindingGetter_(std::move(binding)), allocate_(std::move(allocate)), cancelQueued_(std::move(cancel)), allowKanaSave_(allowKanaSave), allowNativeSave_(allowNativeSave), allowDicutInitialView_(allowDicutInitialView), installed_(installed), saveCallback_(std::move(saveCallback)) {}
AuxService::~AuxService() { close(); }
bool AuxService::start(const std::string &path) {
    if (listener_>=0 || path.empty() || path[0]!='/' || path.size()>=sizeof(sockaddr_un::sun_path)) return false;
    auto slash=path.find_last_of('/');
    if (slash==std::string::npos || slash==0) return false;
    struct stat parent{}, existing{};
    if (lstat(path.substr(0,slash).c_str(),&parent)<0 || !S_ISDIR(parent.st_mode) ||
        parent.st_uid!=geteuid() || (parent.st_mode&077) || lstat(path.c_str(),&existing)==0 || errno!=ENOENT) return false;
    int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC,0);
    if (fd<0) return false;
    sockaddr_un addr{}; addr.sun_family=AF_UNIX; std::memcpy(addr.sun_path,path.c_str(),path.size()+1);
    mode_t old=umask(077);
    int rc=bind(fd,reinterpret_cast<sockaddr *>(&addr),sizeof(addr)); umask(old);
    if (rc<0) { ::close(fd); return false; }
    struct stat bound{};
    if (lstat(path.c_str(),&bound)<0 || !S_ISSOCK(bound.st_mode) || bound.st_uid!=geteuid()) { ::close(fd); return false; }
    if (chmod(path.c_str(),0600)<0 || listen(fd,1)<0) {
        struct stat current{};
        if (lstat(path.c_str(),&current)==0 && current.st_dev==bound.st_dev && current.st_ino==bound.st_ino) unlink(path.c_str());
        ::close(fd); return false;
    }
    listener_=fd; path_=path; socketDev_=bound.st_dev; socketIno_=bound.st_ino;
    listenerSource_=loop_.addIOEvent(fd,{fcitx::IOEventFlag::In},[this](fcitx::EventSourceIO *,int,fcitx::IOEventFlags f) { try { if (f.testAny(fcitx::IOEventFlags{fcitx::IOEventFlag::In,fcitx::IOEventFlag::Hup,fcitx::IOEventFlag::Err})) acceptPeer(); } catch (...) { rejectPeer(); } return true; });
    return true;
}
void AuxService::close() {
    if (listenerSource_) listenerSource_->setEnabled(false);
    if (peerSource_) peerSource_->setEnabled(false);
    if (peer_>=0) ::close(peer_);
    if (listener_>=0) ::close(listener_);
    peer_=-1; listener_=-1; listenerSource_.reset(); peerSource_.reset();
    if (!path_.empty()) { struct stat st{}; if (lstat(path_.c_str(),&st)==0 && S_ISSOCK(st.st_mode) && st.st_uid==geteuid() && st.st_dev==socketDev_ && st.st_ino==socketIno_) unlink(path_.c_str()); path_.clear(); }
    incoming_.clear(); outgoing_.clear(); routes_.clear(); seenIds_.clear(); binding_.reset(); guiWorkerSession_=0; dicutRole_=false;
}
void AuxService::invalidateBinding() {
    // Input focus/binding lifetime is independent of the GUI AUX transport.
    binding_.reset();
}
void AuxService::acceptPeer() {
    int fd=accept4(listener_,nullptr,nullptr,SOCK_NONBLOCK|SOCK_CLOEXEC);
    if (fd<0) { if (errno==EAGAIN || errno==EWOULDBLOCK || errno==EINTR) return; throw std::runtime_error("AUX accept failed"); }
    ucred cred{}; socklen_t n=sizeof(cred);
    if (peer_>=0 || getsockopt(fd,SOL_SOCKET,SO_PEERCRED,&cred,&n)<0 || cred.uid!=geteuid()) { ::close(fd); return; }
    if (generation_==UINT64_MAX) { ::close(fd); return; }
    peer_=fd; ++generation_; binding_=bindingGetter_ ? bindingGetter_() : std::nullopt;
    log("accept",0,0,0,0,generation_);
    incoming_.clear(); outgoing_.clear(); sent_=0; seenIds_.clear(); bindingDeclared_=false;
    if (!guiCreatePending_ && !guiWorkerSession_) cleanupGuiContext_=false;
    peerSource_=loop_.addIOEvent(fd,{fcitx::IOEventFlag::In},[this](fcitx::EventSourceIO *,int,fcitx::IOEventFlags f) { try { io(f); } catch (...) { rejectPeer(); } return true; });
}
void AuxService::io(fcitx::IOEventFlags flags) {
    if (flags.test(fcitx::IOEventFlag::Out)) flush();
    if (peer_>=0 && flags.testAny(fcitx::IOEventFlags{fcitx::IOEventFlag::In,fcitx::IOEventFlag::Hup,fcitx::IOEventFlag::Err})) receive();
    updateInterest();
}
void AuxService::receive() {
    uint8_t buf[4096]; size_t budget=65536;
    while (peer_>=0 && budget) {
        size_t want=std::min(sizeof(buf),budget);
        if (incoming_.size()<4) want=std::min(want,4-incoming_.size());
        else {
            const size_t expected=size_t(u32(incoming_.data()))+4;
            if (incoming_.size()<expected) want=std::min(want,expected-incoming_.size());
        }
        auto n=recv(peer_,buf,want,0);
        if (n<0 && errno==EINTR) continue;
        if (n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) return;
        if (n<=0) { log(n==0 ? "read_eof" : (errno==ECONNRESET ? "read_econnreset" : "read_error"),0,0,0,0,generation_); rejectPeer(); return; }
        if (incoming_.size()+size_t(n)>MaxFrame+4) { rejectPeer(); return; }
        incoming_.insert(incoming_.end(),buf,buf+n); budget-=n; frames();
    }
}
void AuxService::frames() {
    while (peer_>=0 && incoming_.size()>=4) {
        uint32_t len=u32(incoming_.data());
        if (len<16 || len>MaxFrame) { log("framing_reject",0,0,0,0,generation_); rejectPeer(); return; }
        if (incoming_.size()<size_t(len)+4) return;
        Bytes frame(incoming_.begin(),incoming_.begin()+len+4);
        incoming_.erase(incoming_.begin(),incoming_.begin()+len+4);
        if (u32(frame.data()+4)!=3 || !u32(frame.data()+12)) { rejectPeer(); return; }
        uint32_t type=u32(frame.data()+8), id=u32(frame.data()+12), sid=u32(frame.data()+16);
        log("frame",id,sid,type,0,generation_);
        if (seenIds_.size()>=4096 || !seenIds_.emplace(id,true).second) { rejectPeer(id,sid); return; }
        Bytes payload(frame.begin()+20,frame.end());
        if (!dispatch(type,id,sid,payload)) {
            if (peer_>=0) { sendFrame(WireError,id,sid,word(1)); sendFrame(WireDone,id,sid,word(1)); }
        }
    }
}
bool AuxService::dispatch(uint32_t type,uint32_t id,uint32_t sid,const Bytes &payload) {
    if (routes_.size()>=16) return false;
    if (type==CreateDicut && sid==2 && payload.empty() && allowDicutInitialView_ && dicutRole_) {
        if (bindingDeclared_) return false;
        bindingDeclared_=true;
        return sendFrame(WireDone,id,sid,word(0));
    }
    if (type==CreateDicut && sid==1 && payload.empty() && allowDicutInitialView_ && !guiWorkerSession_ && !guiCreatePending_) {
        uint32_t worker=allocate_ ? allocate_() : 0;
        if (!worker) return false;
        guiWorkerSession_=worker; guiCreatePending_=true; dicutRole_=true;
        uint64_t tag=0; if (!allocateTag(tag)) return false;
        routes_[tag]={generation_,id,sid,worker,type,0};
        // Installed settings need the native-store disposable dictionary role;
        // the fresh trial path keeps the historical attestation-gated role.
        const uint32_t create=installed_ ? CreateNativeDicut : CreateDicut;
        Request q{create,worker,{}}; q.auxTag=tag;
        if (!enqueue_(std::move(q))) { routes_.erase(tag); guiWorkerSession_=0; guiCreatePending_=false; dicutRole_=false; return false; }
        return true;
    }
    if (type==Create && sid==2 && payload.empty()) {
        if (bindingDeclared_) return false;
        bindingDeclared_=true;
        return sendFrame(WireDone,id,sid,word(0));
    }
    // A DicUT-enabled endpoint may also serve PropertyAux, but only after the
    // previous GUI role has been destroyed; guiWorkerSession_ serializes roles.
    if (type==Create && sid==1 && payload.empty() && !guiWorkerSession_ && !guiCreatePending_) {
        uint32_t worker=allocate_ ? allocate_() : 0;
        if (!worker) return false;
        guiWorkerSession_=worker; guiCreatePending_=true;
        uint64_t tag=0; if (!allocateTag(tag)) return false;
        routes_[tag]={generation_,id,sid,worker,type,0};
        log("lifecycle_create",id,sid,type,tag,generation_);
        // Installed settings must request the explicit native-store GUI role;
        // fresh trial kana/native opt-ins never imply that capability.
        const uint32_t create=installed_ ? wireCreateNativeGui :
            ((allowKanaSave_ || allowNativeSave_) ? CreateGui : Create);
        Request q{create,worker,{}}; q.auxTag=tag;
        if (!enqueue_(std::move(q))) { routes_.erase(tag); guiWorkerSession_=0; guiCreatePending_=false; return false; }
        return true;
    }
    if (type==Focus && (sid==1 || sid==2) && payload.size()==4 && u32(payload.data())<=1)
        return sendFrame(WireDone,id,sid,word(0)); // GUI focus metadata only; never FOCUS the LE.
    if (type==AuxGet && !dicutRole_ && (sid==1 || sid==2) && guiWorkerSession_ && !guiCreatePending_ && payload.size()<=MaxFrame-16) {
        uint32_t command=0;
        if (!validAuxPayload(payload,command)) return false;
        Binding target{guiWorkerSession_,0};
        uint64_t tag=0; if (!allocateTag(tag)) return false;
        routes_[tag]={generation_,id,sid,target.session,type,0};
        if (sid==2) log("route_alias",id,sid,type,tag,generation_);
        log("request_enqueued",id,sid,type,tag,generation_);
        Request q{AuxGet,target.session,payload,target.epoch}; q.auxTag=tag;
        if (!enqueue_(std::move(q))) { routes_.erase(tag); return false; }
        return true;
    }
    if (type==DicutInitial && allowDicutInitialView_ && dicutRole_ && (sid==1 || sid==2) &&
        guiWorkerSession_ && !guiCreatePending_ && validDicutPayload(payload)) {
        uint64_t tag=0; if (!allocateTag(tag)) return false;
        routes_[tag]={generation_,id,sid,guiWorkerSession_,type,0};
        Request q{DicutInitial,guiWorkerSession_,payload,0}; q.auxTag=tag;
        if (!enqueue_(std::move(q))) { routes_.erase(tag); return false; }
        return true;
    }
    if (type==DicutSet && allowDicutInitialView_ && dicutRole_ && (sid==1 || sid==2) &&
        guiWorkerSession_ && !guiCreatePending_ && validDicutPayload(payload)) {
        uint64_t tag=0; if (!allocateTag(tag)) return false;
        routes_[tag]={generation_,id,sid,guiWorkerSession_,type,0};
        Request q{DicutSet,guiWorkerSession_,payload,0}; q.auxTag=tag;
        if (!enqueue_(std::move(q))) { routes_.erase(tag); return false; }
        return true;
    }
    if (type==AuxSave && !dicutRole_ && allowKanaSave_ && (sid==1 || sid==2) && guiWorkerSession_ && !guiCreatePending_) {
        uint32_t command=0;
        if (!validAuxPayload(payload,command) || (command!=0x04200004 && command!=0x0420000a)) return false;
        const auto ni=u32(payload.data()+4), ns=u32(payload.data()+8);
        if (payload.size()<12+size_t(ni)*4) return false;
        std::vector<uint32_t> ints; ints.reserve(ni);
        for (uint32_t i=0;i<ni;++i) ints.push_back(u32(payload.data()+12+4*i));
        std::vector<aux_value> strings(ns); size_t off=12+size_t(ni)*4;
        for (uint32_t i=0;i<ns;++i) {
            auto n=u32(payload.data()+off); off+=4; strings[i].length=n;
            auto *units=static_cast<uint16_t *>(std::malloc(size_t(n)*sizeof(uint16_t)));
            if (n && !units) { for (uint32_t j=0;j<i;++j) std::free(strings[j].units); return false; }
            strings[i].units=units;
            for (uint32_t j=0;j<n;++j) { units[j]=uint16_t(payload[off])<<8|payload[off+1]; off+=2; }
        }
        bool finish=command==0x0420000a;
        bool noop=!finish && ns==1;
        bool valid=finish ? kana_finish_allowed(ints.data(),ni,ns,1,savePending_) :
            (noop ? kana_noop_save_allowed(ints.data(),ni,strings.data(),ns,1) : (!savePending_ && kana_save_allowed(ints.data(),ni,strings.data(),ns,1)));
        for (auto &v:strings) std::free(v.units);
        if (!valid) return false;
        uint64_t tag=0; if (!allocateTag(tag)) return false;
        routes_[tag]={generation_,id,sid,guiWorkerSession_,type,0,true,finish,false,noop,u32(payload.data()+24)};
        Request q{AuxSave,guiWorkerSession_,payload,0}; q.auxTag=tag;
        if (!enqueue_(std::move(q))) { routes_.erase(tag); return false; }
        if (!finish) savePending_=true;
        return true;
    }
    if (type==NativeAuxSave && !dicutRole_ && allowNativeSave_ && (sid==1 || sid==2) && guiWorkerSession_ && !guiCreatePending_) {
        uint32_t command=0;
        if (!validNativeSavePayload(payload,command) || (command!=0x04200004 && command!=0x04200008 &&
            command!=0x04200009 && command!=0x0420000a && command!=0x0420000b)) return false;
        bool finish=command==0x0420000a || command==0x0420000b;
        if (finish ? (!nativeSavePending_ || nativeSaveOwner_!=sid) :
                     (nativeSavePending_ && nativeSaveOwner_!=sid)) return false;
        uint64_t tag=0; if (!allocateTag(tag)) return false;
        routes_[tag]={generation_,id,sid,guiWorkerSession_,type,0,true,finish,false,false,0,true,command,u32(payload.data()+24)};
        Request q{NativeAuxSave,guiWorkerSession_,payload,0}; q.auxTag=tag;
        if (!enqueue_(std::move(q))) { routes_.erase(tag); return false; }
        if (!finish) { nativeSavePending_=true; nativeSaveOwner_=sid; if(command==0x04200004) nativePropertyPending_=true; }
        return true;
    }
    if (type==Destroy && (sid==1 || sid==2) && payload.empty()) {
        if (sid==2) { binding_.reset(); return sendFrame(WireDone,id,sid,word(0)); }
        if (!guiWorkerSession_) return sendFrame(WireDone,id,sid,word(0));
        if (guiCreatePending_) { deferredDestroyRequest_=id; return true; }
        uint64_t tag=0; if (!allocateTag(tag)) return false;
        routes_[tag]={generation_,id,sid,guiWorkerSession_,type,0};
        Request q{Destroy,guiWorkerSession_,{}}; q.auxTag=tag;
        if (!enqueue_(std::move(q))) { routes_.erase(tag); return false; }
        return true;
    }
    // KEY, LOOKUP, STOP and all unrecognized/control-mutating requests are GUI-local errors.
    return false;
}
bool AuxService::onReply(const Request &q,const Reply &r) {
    if (!q.auxTag) return false;
    auto it=routes_.find(q.auxTag); if (it==routes_.end()) return true;
    auto &route=it->second;
    if (r.session!=route.workerSession) return false;
    if (route.type==DicutInitial && r.type==AuxReply) {
        uint32_t command=0, sequence=0;
        const auto &payload=r.opaqueBytes;
        if (payload.size()>=28 && u32(payload.data())==5 && u32(payload.data()+4)>=4) {
            const auto ni=u32(payload.data()+4);
            if (payload.size()>=12+size_t(ni)*4) {
                command=u32(payload.data()+20)-0x00100000u;
                sequence=u32(payload.data()+24);
            }
        }
        std::fprintf(stderr,
            "AUX_SERVICE_RELAY event=map gui_request=%u gui_session=%u worker_request=%u worker_session=%u tag=%llu command=0x%08x reply_sequence=%u\n",
            route.guiRequest,route.guiSession,r.request,r.session,
            static_cast<unsigned long long>(q.auxTag),command,sequence);
        std::fflush(stderr);
    }
    if (r.type==Snapshot || r.type==Commit || r.type==Forward) return false;
    if (r.type==Error) { route.error=r.code; return true; }
    if (r.type==AuxReply && (route.type==AuxGet || route.type==DicutInitial || route.save)) {
        if (route.type==DicutInitial && (r.opaqueBytes.size()<4 || u32(r.opaqueBytes.data())!=5)) return false;
        if (route.save) {
            if(route.saveReply || (route.nativeSave ? (route.type!=NativeAuxSave ||
                !validNativeReply(r.opaqueBytes,route.nativeCommand,route.nativeEcho)) :
                (route.type!=AuxSave || !validSaveReply(r.opaqueBytes,route.saveFinish?0x0420000a:0x04200004,route.saveToken))))return false;
            route.saveReply=true;
        }
        if (route.generation==generation_ && peer_>=0)
            sendFrame(AuxReply,route.guiRequest,route.guiSession,r.opaqueBytes);
        return true;
    }
    if (r.type!=Done) return false;
    if (route.type==Create || route.type==CreateDicut) guiCreatePending_=false;
    if (route.generation==generation_ && peer_>=0 && route.guiRequest) {
        if (route.error || r.code || (route.save && (!route.saveReply ||
            (route.saveFinish && (route.nativeSave ? (nativeSaveOwner_!=route.guiSession || (route.nativeCommand==0x0420000a && !nativePropertyPending_)) : !savePending_))))) {
            const auto code=route.error ? route.error : (r.code ? r.code : 1u);
            sendFrame(WireError,route.guiRequest,route.guiSession,word(code));
            sendFrame(WireDone,route.guiRequest,route.guiSession,word(code));
        } else sendFrame(WireDone,route.guiRequest,route.guiSession,word(0));
    }
    const auto completed=route;
    const bool completionBad=completed.save && (!completed.saveReply || (completed.saveFinish &&
        (completed.nativeSave ? (nativeSaveOwner_!=completed.guiSession || (completed.nativeCommand==0x0420000a && !nativePropertyPending_)) : !savePending_)));
    const bool saveFailed=completed.save && !completed.saveFinish && (completed.error || r.code || completionBad);
    const bool saveFinished=completed.save && !completed.nativeSave && completed.saveFinish;
    const bool nativeSaveFinished=completed.nativeSave && completed.saveFinish &&
        (completed.nativeCommand==0x0420000a || !nativePropertyPending_);
    if (completed.nativeSave && !completed.error && !r.code && !completionBad) {
        if (completed.saveFinish && completed.nativeCommand==0x0420000a) { nativeSavePending_=false; nativePropertyPending_=false; nativeSaveOwner_=0; }
        else if (completed.saveFinish && completed.nativeCommand==0x0420000b && !nativePropertyPending_) { nativeSavePending_=false; nativeSaveOwner_=0; }
        else { nativeSavePending_=true; nativeSaveOwner_=completed.guiSession; }
    }
    if (completed.nativeSave && (completed.error || r.code)) { nativeSavePending_=false; nativePropertyPending_=false; nativeSaveOwner_=0; }
    const bool createOk=(completed.type==Create || completed.type==CreateDicut) && !completed.error && !r.code;
    if (route.type==Destroy || ((route.type==Create || route.type==CreateDicut) && !createOk)) { guiWorkerSession_=0; dicutRole_=false; }
    routes_.erase(it);
    if (saveFailed || saveFinished || nativeSaveFinished || (completed.nativeSave && (completed.error || r.code))) {
        savePending_=false;
        if (saveCallback_) saveCallback_((saveFinished || nativeSaveFinished) && completed.saveReply && !completed.error && !r.code && !completionBad);
    }
    if (createOk && (completed.generation!=generation_ || peer_<0 || cleanupGuiContext_ || deferredDestroyRequest_)) {
        const auto destroyRequest=deferredDestroyRequest_; deferredDestroyRequest_=0;
        cleanupGuiContext_=false;
        queueDestroy(completed.workerSession,completed.generation,destroyRequest,destroyRequest ? 1u : 0u);
        guiWorkerSession_=0;
    }
    return true;
}
bool AuxService::queueDestroy(uint32_t workerSession,uint64_t generation,uint32_t request,uint32_t guiSession) {
    if (!workerSession) return false;
    uint64_t tag=0; if (!allocateTag(tag)) return false;
    Request q{Destroy,workerSession,{}}; q.auxTag=tag;
    if (!enqueue_(std::move(q))) return false;
    routes_[tag]={generation,request,guiSession,workerSession,Destroy,0};
    return true;
}
bool AuxService::allocateTag(uint64_t &tag) {
    if (!nextTag_) return false;
    tag=nextTag_;
    nextTag_=(nextTag_==UINT64_MAX) ? 0 : nextTag_+1;
    return true;
}
bool AuxService::sendFrame(uint32_t type,uint32_t id,uint32_t sid,const Bytes &payload) {
    if (peer_<0 || payload.size()>MaxFrame-16 || outgoing_.size()+payload.size()+20>MaxFrame+4) return false;
    if (type==WireDone || type==WireError || type==AuxReply) log("reply",id);
    auto frame=encode({type,sid,payload},id);
    outgoing_.insert(outgoing_.end(),frame.begin(),frame.end()); updateInterest(); return true;
}
void AuxService::flush() {
    size_t budget=65536;
    while (peer_>=0 && sent_<outgoing_.size() && budget) {
        auto n=send(peer_,outgoing_.data()+sent_,std::min(budget,outgoing_.size()-sent_),MSG_NOSIGNAL);
        if (n<0 && errno==EINTR) continue;
        if (n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) return;
        if (n<=0) { rejectPeer(); return; }
        sent_+=n; budget-=n;
    }
    if (sent_==outgoing_.size()) { outgoing_.clear(); sent_=0; }
}
void AuxService::updateInterest() {
    if (!peerSource_) return;
    auto flags=fcitx::IOEventFlags(fcitx::IOEventFlag::In);
    if (sent_<outgoing_.size()) flags|=fcitx::IOEventFlag::Out;
    peerSource_->setEvents(flags);
}
void AuxService::rejectPeer(uint32_t id,uint32_t sid,uint32_t code) {
    if (peer_<0) return;
    const bool saveWasPending=savePending_ || nativeSavePending_;
    savePending_=false; nativeSavePending_=false; nativePropertyPending_=false; nativeSaveOwner_=0;
    log(code ? "peer_reject" : "peer_disconnect",id,sid,0,0,generation_);
    const auto oldGeneration=generation_;
    for (auto it=routes_.begin();it!=routes_.end();) {
        if (it->second.generation==oldGeneration && it->second.type==AuxGet && cancelQueued_ && cancelQueued_(it->first))
            it=routes_.erase(it);
        else ++it;
    }
    if (id && sid) sendFrame(WireError,id,sid,word(code));
    if (peerSource_) peerSource_->setEnabled(false);
    ::close(peer_); peer_=-1; peerSource_.reset(); if (generation_!=UINT64_MAX) ++generation_;
    incoming_.clear(); outgoing_.clear(); sent_=0; seenIds_.clear(); binding_.reset();
    if (guiCreatePending_) cleanupGuiContext_=true;
    else if (guiWorkerSession_) {
        const bool destroying=std::any_of(routes_.begin(),routes_.end(),[this](const auto &entry) {
            return entry.second.type==Destroy && entry.second.workerSession==guiWorkerSession_;
        });
        if (!destroying) queueDestroy(guiWorkerSession_,generation_);
        guiWorkerSession_=0;
    }
    if (saveWasPending && saveCallback_) saveCallback_(false);
}
} // namespace atok
