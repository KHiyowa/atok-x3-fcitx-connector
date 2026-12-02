#ifndef ATOK_FCITX_ASYNC_CLIENT_H
#define ATOK_FCITX_ASYNC_CLIENT_H
#include "protocol.h"
#include <fcitx-utils/event.h>
#include <deque>
#include <functional>
#include <optional>
#include <unordered_set>
#include <vector>

namespace atok {
// All methods and callbacks run on the Fcitx event-loop thread.
class AsyncClient {
public:
    using ReplyHandler=std::function<void(const Request &, const Reply &)>;
    using FailureHandler=std::function<void(const std::string &)>;
    // A malformed frame for an optional, cache-only query (currently the
    // proofreading explanation reply) must close only that feature. The client
    // discards the frame, reports the fault, and keeps reading the remainder of
    // the transaction (SNAPSHOT/DONE) so ordinary input is never aborted.
    using OptionalFaultHandler=std::function<void(uint32_t requestType)>;
    AsyncClient(fcitx::EventLoop &, ReplyHandler, FailureHandler, uint64_t timeout=3000000);
    ~AsyncClient();
    bool connect(const std::string &path);
    bool enqueue(Request request);
    bool enqueueAhead(Request request);
    // Mode/character readbacks must survive a saturated ordinary queue. They
    // use a small independent reservation and keep the caller's intended
    // position (ahead for character type, behind for mode).
    bool enqueueReadback(Request request, bool ahead);
    // One bounded emergency slot preserves the recovery readback barrier even
    // when ordinary work has filled the 256-request queue.
    bool enqueueAheadRecovery(Request request);
    // Lifecycle controls have a small independent reservation budget. They
    // remain FIFO behind all work already accepted by the ordinary queue.
    bool enqueueLifecycleBatch(std::vector<Request> requests);
    size_t rewriteQueuedRecoveryKeys(uint32_t session,
                                     const std::function<void(Request &,std::function<void()> &)> &rewrite);
    bool cancelQueuedAux(uint64_t tag);
    bool enqueueLocal(std::function<void()> callback);
    // Place a state-dependent request decision at this exact queue position.
    // A null result means the work was handled locally and the pump continues.
    bool enqueueDecision(std::function<std::optional<Request>()> decision);
    // Event-loop callback run when the client is fully idle (no current
    // request, no queued work): once at registration if already idle, and at
    // each idle boundary crossed by pump(). The owner re-checks its own state
    // and may enqueue; a hook enqueue nests a new pump without re-entry.
    void setLocalDrainHook(std::function<void()> hook);
    void setOptionalFaultHandler(OptionalFaultHandler handler) { optionalFault_=std::move(handler); }
    void close();
    bool alive() const { return fd_>=0; }
    bool recoveryPriorityQueued() const { return recoveryPriorityQueued_; }
    bool busy() const { return connecting_ || current_.has_value() || decisionActive_ ||
                               !queue_.empty() || !decisionFollowups_.empty(); }
    bool hasQueueCapacity() const {
        return queue_.size()+decisionFollowups_.size()<256;
    }
    // Ordinary work is capped at 256. Readback barriers get a separate,
    // bounded reservation so a full queue cannot abort the input session.
    static constexpr size_t ReadbackReservationLimit=2;
    size_t readbackReservationCount() const { return readbackQueued_; }
    // Request currently being sent, if any; 0 while wire-idle.
    uint32_t currentRequestType() const { return current_ ? current_->type : 0; }
    void abort(const std::string &reason);
private:
    struct Work {
        std::optional<Request> request;
        std::function<void()> local;
        std::function<std::optional<Request>()> decision;
        bool recoveryPriority=false;
        bool lifecycle=false;
        bool readback=false;
    };
    void pump();
    void interest();
    void deadline();
    void io(fcitx::IOEventFlags);
    void receive();
    void flush();
    void frames();
    void connected();
    fcitx::EventLoop &loop_;
    ReplyHandler reply_;
    FailureHandler failure_;
    uint64_t timeout_;
    int fd_=-1;
    bool connecting_=false;
    bool localDrainActive_=false;
    std::function<void()> localDrainHook_;
    OptionalFaultHandler optionalFault_;
    std::unordered_set<uint32_t> quarantineCapableSessions_;
    uint32_t serial_=0, error_=0;
    std::deque<Work> queue_;
    // Work enqueued re-entrantly by an ordered decision is placed immediately
    // after that decision, ahead of later already-queued input.
    std::deque<Work> decisionFollowups_;
    bool decisionActive_=false;
    bool recoveryPriorityQueued_=false;
    size_t lifecycleQueued_=0;
    size_t readbackQueued_=0;
    std::optional<Request> current_;
    Bytes outgoing_, incoming_;
    size_t sent_=0;
    std::unique_ptr<fcitx::EventSourceIO> source_;
    std::unique_ptr<fcitx::EventSourceTime> timer_;
};
} // namespace atok
#endif
