#define _GNU_SOURCE 1
#include "async_client.h"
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
bool diag() { const char *v=std::getenv("ATOK_IPC_DIAG"); return v && std::strcmp(v,"1")==0; }
const char *typeName(uint32_t type) {
    switch (type) {
    case Create: return "CREATE"; case CreateGui: return "CREATE_GUI"; case Focus: return "FOCUS"; case Key: return "KEY";
    case Lookup: return "LOOKUP"; case Destroy: return "DESTROY"; case State: return "STATE";
    case Stop: return "STOP"; case AuxGet: return "AUX_GET"; case NativeAuxSave: return "NATIVE_SAVE";
    case CreateDicut: return "CREATE_DICUT"; case DicutInitial: return "DICUT_INITIAL"; case DicutSet: return "DICUT_SET"; case Snapshot: return "SNAPSHOT";
    case QueryPrediction: return "QUERY_PREDICTION"; case SelectPrediction: return "SELECT_PREDICTION";
    case QueryExplain: return "QUERY_EXPLAIN"; case ExplainReply: return "EXPLAIN_REPLY";
    case Commit: return "COMMIT"; case Forward: return "FORWARD"; case Error: return "ERROR";
    case Done: return "DONE"; case AuxReply: return "AUX_REPLY"; case PredictionReply: return "PREDICTION_REPLY";
    default: return "UNKNOWN";
    }
}
void log(const char *event,uint32_t id=0,uint32_t session=0,uint32_t type=0,uint32_t code=0,size_t queue=0) {
    if (diag()) { std::fprintf(stderr,"ATOK_IPC_DIAG component=client event=%s id=%u session=%u type=%s errorcode=%u queue=%zu\n",event,id,session,typeName(type),code,queue); std::fflush(stderr); }
}
}
AsyncClient::AsyncClient(fcitx::EventLoop &loop, ReplyHandler reply, FailureHandler failure, uint64_t timeout)
    : loop_(loop), reply_(std::move(reply)), failure_(std::move(failure)), timeout_(timeout) {}
AsyncClient::~AsyncClient() { close(); }
void AsyncClient::close() {
    // Disable rather than destroy a source while its callback may be running.
    if (source_) source_->setEnabled(false);
    if (timer_) timer_->setEnabled(false);
    if (fd_>=0) ::close(fd_);
    fd_=-1; connecting_=false; queue_.clear(); decisionFollowups_.clear(); current_.reset();
    recoveryPriorityQueued_=false; lifecycleQueued_=0; readbackQueued_=0; decisionActive_=false;
    incoming_.clear(); outgoing_.clear(); sent_=0; error_=0;
    quarantineCapableSessions_.clear();
}
void AsyncClient::abort(const std::string &reason) {
    close(); failure_(reason); // Never replay requests, including a partial COMMIT transaction.
}
bool AsyncClient::connect(const std::string &path) {
    if (alive()) return true;
    try {
        sockaddr_un addr{}; addr.sun_family=AF_UNIX;
        auto slash=path.find_last_of('/'); struct stat parent{}, socketStat{};
        if (path.empty() || path[0]!='/' || path.size()>=sizeof(addr.sun_path) ||
            slash==std::string::npos || slash==0 ||
            lstat(path.substr(0, slash).c_str(), &parent)<0 || !S_ISDIR(parent.st_mode) ||
            parent.st_uid!=geteuid() || (parent.st_mode&077) ||
            lstat(path.c_str(), &socketStat)<0 || !S_ISSOCK(socketStat.st_mode) ||
            socketStat.st_uid!=geteuid() || (socketStat.st_mode&077))
            throw std::runtime_error("socket must be same-UID in a private directory");
        std::strcpy(addr.sun_path, path.c_str());
        fd_=socket(AF_UNIX, SOCK_STREAM|SOCK_NONBLOCK|SOCK_CLOEXEC, 0);
        if (fd_<0) throw std::runtime_error("socket failed");
        auto rc=::connect(fd_, reinterpret_cast<sockaddr *>(&addr), sizeof(addr));
        if (rc<0 && errno!=EINPROGRESS) throw std::runtime_error("connect failed");
        connecting_=rc<0;
        log("connect",0,0,0,0,queue_.size());
        source_=loop_.addIOEvent(fd_, {fcitx::IOEventFlag::In, fcitx::IOEventFlag::Out},
            [this](fcitx::EventSourceIO *, int, fcitx::IOEventFlags flags) {
                try { io(flags); } catch (const std::exception &e) { abort(e.what()); }
                return true;
            });
        timer_=loop_.addTimeEvent(CLOCK_MONOTONIC, fcitx::now(CLOCK_MONOTONIC)+timeout_, 0,
            [this](fcitx::EventSourceTime *, uint64_t) { abort("IPC deadline exceeded"); return true; });
        if (!connecting_) connected();
        interest(); return true;
    } catch (const std::exception &e) { abort(e.what()); return false; }
}
void AsyncClient::connected() {
    int err=0; socklen_t size=sizeof(err);
    if (getsockopt(fd_, SOL_SOCKET, SO_ERROR, &err, &size)<0 || err)
        throw std::runtime_error("asynchronous connect failed");
    ucred cred{}; size=sizeof(cred);
    if (getsockopt(fd_, SOL_SOCKET, SO_PEERCRED, &cred, &size)<0 || cred.uid!=geteuid())
        throw std::runtime_error("wrong peer UID");
    connecting_=false; timer_->setEnabled(false); log("connected",0,0,0,0,queue_.size()); pump();
}
bool AsyncClient::enqueue(Request r) {
    if (!alive()) return false;
    auto &destination=decisionActive_ ? decisionFollowups_ : queue_;
    if (queue_.size()+decisionFollowups_.size()>=256) {
        if (r.auxTag || r.detailSettingsProbe || r.detailSettingsQuery || r.candidateKeyQuery) return false;
        abort("IPC queue limit exceeded"); return false;
    }
    const auto session=r.session, type=static_cast<uint32_t>(r.type);
    destination.push_back({std::move(r), {}, {}}); log("request_enqueued",0,session,type,0,queue_.size());
    if (!decisionActive_) pump();
    return alive();
}
bool AsyncClient::enqueueAhead(Request r) {
    if (fd_<0) return false;
    if (queue_.size()+decisionFollowups_.size()>=256) { abort("IPC queue limit exceeded"); return false; }
    auto &destination=decisionActive_ ? decisionFollowups_ : queue_;
    destination.push_front({std::move(r),{}, {}});
    if (decisionActive_) return true;
    pump(); return alive();
}
bool AsyncClient::enqueueReadback(Request r, bool ahead) {
    if (!alive()) return false;
    const bool ordinaryFull=queue_.size()+decisionFollowups_.size()>=256;
    if (ordinaryFull && readbackQueued_>=ReadbackReservationLimit) return false;
    const auto session=r.session, type=static_cast<uint32_t>(r.type);
    auto &destination=decisionActive_ ? decisionFollowups_ : queue_;
    Work work{std::move(r),{},{}};
    work.readback=ordinaryFull;
    if (ordinaryFull) ++readbackQueued_;
    if (ahead) destination.push_front(std::move(work));
    else destination.push_back(std::move(work));
    log("request_enqueued",0,session,type,0,queue_.size());
    if (!decisionActive_) pump();
    return alive();
}
bool AsyncClient::enqueueAheadRecovery(Request r) {
    if (fd_<0 || recoveryPriorityQueued_) return false;
    recoveryPriorityQueued_=true;
    auto &destination=decisionActive_ ? decisionFollowups_ : queue_;
    Work work{std::move(r),{},{}};
    work.recoveryPriority=true;
    destination.push_front(std::move(work));
    if (decisionActive_) return true;
    pump(); return alive();
}
bool AsyncClient::enqueueLifecycleBatch(std::vector<Request> requests) {
    constexpr size_t limit=8;
    if (fd_<0 || requests.empty()) return false;
    if (requests.size()>limit-lifecycleQueued_) {
        abort("IPC lifecycle reservation limit exceeded");
        return false;
    }
    // Build a replacement first: an allocation failure must not leave only
    // part of an atomic Focus+State barrier in the live FIFO.
    std::deque<Work> replacement;
    try {
        replacement=queue_;
        for (auto &request : requests)
            replacement.push_back({std::move(request),{},{},false,true});
    } catch (const std::exception &) {
        abort("could not reserve IPC lifecycle batch");
        return false;
    }
    queue_.swap(replacement);
    lifecycleQueued_+=requests.size();
    if (diag()) std::fprintf(stderr,"ATOK_IPC_DIAG component=client event=lifecycle_reserved count=%zu queued=%zu\n",requests.size(),lifecycleQueued_);
    if (!decisionActive_) pump();
    return alive();
}
size_t AsyncClient::rewriteQueuedRecoveryKeys(
    uint32_t session,
    const std::function<void(Request &,std::function<void()> &)> &rewrite) {
    size_t count=0;
    auto update=[&](std::deque<Work> &queue) {
        for(auto &work:queue) {
            if(!work.request || work.request->type!=Key ||
               work.request->session!=session || !work.request->recoveryModeKey) continue;
            std::function<void()> local;
            rewrite(*work.request,local);
            if(local) {
                work.request.reset();
                work.local=std::move(local);
                work.decision={};
            }
            ++count;
        }
    };
    update(queue_);
    update(decisionFollowups_);
    return count;
}
bool AsyncClient::cancelQueuedAux(uint64_t tag) {
    if (!tag) return false;
    bool removed=false;
    auto cancel=[tag,&removed](std::deque<Work> &queue) {
        for (auto it=queue.begin();it!=queue.end();) {
            if (it->request && it->request->auxTag==tag) { it=queue.erase(it); removed=true; }
            else ++it;
        }
    };
    cancel(queue_); cancel(decisionFollowups_);
    if (removed && diag()) std::fprintf(stderr,"ATOK_IPC_DIAG component=client event=cancel auxTag=%llu queue=%zu\n",(unsigned long long)tag,queue_.size());
    return removed;
}
bool AsyncClient::enqueueLocal(std::function<void()> callback) {
    if (!alive()) return false;
    if (queue_.size()+decisionFollowups_.size()>=256) { abort("IPC queue limit exceeded"); return false; }
    auto &destination=decisionActive_ ? decisionFollowups_ : queue_;
    destination.push_back({{}, std::move(callback), {}});
    if (!decisionActive_) pump();
    return alive();
}
bool AsyncClient::enqueueDecision(std::function<std::optional<Request>()> decision) {
    if (!alive()) return false;
    if (queue_.size()+decisionFollowups_.size()>=256) { abort("IPC queue limit exceeded"); return false; }
    auto &destination=decisionActive_ ? decisionFollowups_ : queue_;
    destination.push_back({{}, {}, std::move(decision)});
    if (!decisionActive_) pump();
    return alive();
}
void AsyncClient::setLocalDrainHook(std::function<void()> hook) {
    localDrainHook_=std::move(hook);
    if (fd_>=0 && !connecting_ && !current_ && queue_.empty() &&
        decisionFollowups_.empty() && localDrainHook_ && !localDrainActive_) {
        localDrainActive_=true;
        try {
            localDrainHook_();
        } catch (...) {
            localDrainActive_=false;
            throw;
        }
        localDrainActive_=false;
    }
}
void AsyncClient::pump() {
    if (!alive() || connecting_ || current_) return;
    while (!queue_.empty()) {
        auto work=std::move(queue_.front()); queue_.pop_front();
        if (work.lifecycle) --lifecycleQueued_;
        if (work.readback) --readbackQueued_;
        if (work.recoveryPriority) recoveryPriorityQueued_=false;
        if (work.decision) {
            decisionActive_=true;
            work.request=work.decision();
            decisionActive_=false;
            if (!alive()) return;
            while (!decisionFollowups_.empty()) {
                queue_.push_front(std::move(decisionFollowups_.back()));
                decisionFollowups_.pop_back();
            }
        }
        if (!work.request) {
            if (work.local) work.local();
            if (!alive()) return;
            continue;
        }
        if (serial_==UINT32_MAX) { abort("request ID exhausted"); return; }
        current_=std::move(work.request); error_=0; sent_=0;
        if (current_->type==QueryCurrentSpanCache && current_->payload.size()==8 &&
            u32(current_->payload.data())==2 &&
            (u32(current_->payload.data()+4)&1u) &&
            !(u32(current_->payload.data()+4)&~1u))
            quarantineCapableSessions_.insert(current_->session);
        if (current_->type==QueryCurrentSpan && current_->payload.size()==8 &&
            u32(current_->payload.data())==2 &&
            (u32(current_->payload.data()+4)&1u) &&
            !(u32(current_->payload.data()+4)&~1u))
            quarantineCapableSessions_.insert(current_->session);
        outgoing_=encode(*current_, ++serial_); log("request_accepted",serial_,current_->session,static_cast<uint32_t>(current_->type),0,queue_.size()); deadline(); break;
    }
    if (alive() && !connecting_ && !current_ && queue_.empty() &&
        decisionFollowups_.empty() && localDrainHook_ && !localDrainActive_) {
        // The owner may enqueue work re-entrantly. Suppress nested idle-hook
        // calls while allowing the nested pump to start that work.
        localDrainActive_=true;
        try {
            localDrainHook_();
        } catch (...) {
            localDrainActive_=false;
            throw;
        }
        localDrainActive_=false;
    }
    interest();
}
void AsyncClient::deadline() {
    timer_->setTime(fcitx::now(CLOCK_MONOTONIC)+timeout_); timer_->setOneShot();
}
void AsyncClient::interest() {
    if (!alive()) return;
    auto flags=fcitx::IOEventFlags(fcitx::IOEventFlag::In);
    if (connecting_ || sent_<outgoing_.size()) flags|=fcitx::IOEventFlag::Out;
    source_->setEvents(flags);
}
void AsyncClient::io(fcitx::IOEventFlags flags) {
    if (connecting_) connected();
    if (flags.test(fcitx::IOEventFlag::Out)) flush();
    if (alive() && flags.testAny(fcitx::IOEventFlags{fcitx::IOEventFlag::In, fcitx::IOEventFlag::Hup, fcitx::IOEventFlag::Err})) receive();
    interest();
}
void AsyncClient::flush() {
    size_t budget=65536;
    while (sent_<outgoing_.size() && budget) {
        auto n=send(fd_, outgoing_.data()+sent_, std::min(budget, outgoing_.size()-sent_), MSG_NOSIGNAL);
        if (n<0 && errno==EINTR) continue;
        if (n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) return;
        if (n<=0) throw std::runtime_error("IPC send failed");
        sent_+=n; budget-=n;
    }
}
void AsyncClient::receive() {
    uint8_t buffer[4096]; size_t budget=65536;
    while (alive() && budget) {
        auto n=recv(fd_, buffer, std::min(budget, sizeof(buffer)), 0);
        if (n<0 && errno==EINTR) continue;
        if (n<0 && (errno==EAGAIN || errno==EWOULDBLOCK)) return;
        if (n<=0) { int err=n<0 ? errno : 0; if (diag()) { std::fprintf(stderr,"ATOK_IPC_DIAG component=client event=read_eof id=%u session=%u type=%s errno=%d\n",serial_,current_ ? current_->session : 0,current_ ? typeName(static_cast<uint32_t>(current_->type)) : "UNKNOWN",err); std::fflush(stderr); } throw std::runtime_error("worker disconnected; pending requests discarded"); }
        incoming_.insert(incoming_.end(), buffer, buffer+n); budget-=n; frames();
    }
}
void AsyncClient::frames() {
    while (alive() && incoming_.size()>=4) {
        auto length=u32(incoming_.data());
        if (length<16 || length>MaxFrame) throw std::runtime_error("invalid frame length");
        if (incoming_.size()<length+4) return;
        Bytes frame(incoming_.begin(), incoming_.begin()+length+4);
        incoming_.erase(incoming_.begin(), incoming_.begin()+length+4);
        if (!current_ || sent_!=outgoing_.size())
            throw std::runtime_error("unexpected request ID / unsolicited reply");
        // Validate correlation from the fixed header before decoding payloads.
        // QueryExplain treats a bounded malformed DONE as its transaction
        // boundary. Other queries keep strict DONE decoding.
        const auto wireType=u32(frame.data()+8), wireRequest=u32(frame.data()+12), wireSession=u32(frame.data()+16);
        // type 116 is optional to older/other transactions. Discard an
        // unsolicited instance locally rather than tearing down input IPC.
        if (wireType==SpanLinkReply && current_->type!=QuerySpanLink) continue;
        const bool quarantineCapableRequest=current_ &&
              ((current_->type==QueryCurrentSpanCache &&
                 current_->payload.size()==8 && u32(current_->payload.data())==2 &&
                 (u32(current_->payload.data()+4)&1u) &&
                 !(u32(current_->payload.data()+4)&~1u)) ||
               (current_->type==QueryCurrentSpan &&
                current_->payload.size()==8 && u32(current_->payload.data())==2 &&
                (u32(current_->payload.data()+4)&1u) &&
                !(u32(current_->payload.data()+4)&~1u)) ||
               (current_->type==QuerySpanLink &&
               quarantineCapableSessions_.count(current_->session)!=0) ||
              (current_->type==Key && current_->payload.size()==12 &&
               u32(current_->payload.data())==27 &&
               u32(current_->payload.data()+4)==0xff1b &&
               u32(current_->payload.data()+8)==0));
        if (wireRequest!=serial_)
            throw std::runtime_error("unexpected request correlation");
        if (((wireType==Done || wireType==Error) && wireSession!=current_->session) ||
            (wireType!=Done && wireType!=Error && !wireSession))
            throw std::runtime_error("unexpected request/session correlation");
        Reply r;
        try {
            r=((current_->detailSettingsQuery || current_->candidateKeyQuery) && u32(frame.data()+8)==AuxReply)
                ? (current_->candidateKeyQuery ? decodeCandidateKeyAuxReply(frame) : decodeDetailSettingsAuxReply(frame)) : decode(frame);
            if (current_->type==QueryCurrentSpanCache &&
                wireType==CurrentSpanCacheReply &&
                ((current_->payload.size()!=4&&current_->payload.size()!=8) ||
                 (current_->payload.size()==8&&
                  (u32(current_->payload.data()+4)&~1u)) ||
                 u32(current_->payload.data())!=r.dictionaries.schema))
                throw std::runtime_error("current-span cache schema mismatch");
        } catch (const std::exception &) {
            // The quarantine notice is advisory. A malformed notice must not
            // invalidate the query or its ERROR/SNAPSHOT/DONE transaction.
            if (quarantineCapableRequest && wireType==InputQuarantined) {
                if (diag()) { std::fprintf(stderr,"ATOK_IPC_DIAG component=client event=optional_notice_discard id=%u session=%u\n",serial_,current_->session); std::fflush(stderr); }
                continue;
            }
            // QueryExplain localizes malformed reply frames as before. The
            // current-span cache query localizes only its designated reply
            // type; malformed transaction-control/state/input frames stay fatal.
            if (((current_->type==QueryExplain || current_->type==QuerySpanLink) ||
                 (current_->candidateKeyQuery && wireType==AuxReply) ||
                 (current_->type==QueryCurrentSpanCache &&
                  wireType==CurrentSpanCacheReply) ||
                 (quarantineCapableRequest && wireType==InputQuarantined)) && optionalFault_) {
                if (diag()) { std::fprintf(stderr,"ATOK_IPC_DIAG component=client event=optional_malformed id=%u session=%u type=%s\n",serial_,current_->session,typeName(static_cast<uint32_t>(current_->type))); std::fflush(stderr); }
                optionalFault_(current_->type);
                if (wireType==Done) {
                    auto request=*current_;
                    current_.reset(); outgoing_.clear(); sent_=0; timer_->setEnabled(false);
                    Reply completion; completion.type=Done; completion.request=wireRequest;
                    completion.session=wireSession;
                    reply_(request,completion);
                    if (alive()) pump();
                }
                continue;
            }
            throw;
        }
        if ((r.type==InputQuarantined && !quarantineCapableRequest) ||
            (r.type==ExplainReply && current_->type!=QueryExplain) ||
            (r.type==CurrentSpanCacheReply &&
             current_->type!=QueryCurrentSpanCache) ||
            (r.type==SpanLinkReply && current_->type!=QuerySpanLink))
            throw std::runtime_error("unsolicited optional reply");
        if (r.type==Error) {
            if (error_) throw std::runtime_error("duplicate ERROR");
            error_=r.code;
        } else if (r.type==Done && r.code!=error_) throw std::runtime_error("ERROR/DONE mismatch");
        auto request=*current_;
        if (r.type==Done) {
            log("done",r.request,r.session,static_cast<uint32_t>(current_->type),r.code,queue_.size());
            if (current_->type==Destroy && r.code==0)
                quarantineCapableSessions_.erase(current_->session);
            current_.reset(); outgoing_.clear(); sent_=0; timer_->setEnabled(false);
        }
        reply_(request, r);
        if (!alive()) return;
        if (r.type==Done) pump();
    }
}
} // namespace atok
