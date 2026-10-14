#ifndef ATOK_FCITX_ASYNC_CLIENT_H
#define ATOK_FCITX_ASYNC_CLIENT_H
#include "protocol.h"
#include <fcitx-utils/event.h>
#include <deque>
#include <functional>
#include <optional>

namespace atok {
// All methods and callbacks run on the Fcitx event-loop thread.
class AsyncClient {
public:
    using ReplyHandler=std::function<void(const Request &, const Reply &)>;
    using FailureHandler=std::function<void(const std::string &)>;
    AsyncClient(fcitx::EventLoop &, ReplyHandler, FailureHandler, uint64_t timeout=3000000);
    ~AsyncClient();
    bool connect(const std::string &path);
    bool enqueue(Request request);
    bool cancelQueuedAux(uint64_t tag);
    bool enqueueLocal(std::function<void()> callback);
    void close();
    bool alive() const { return fd_>=0; }
    bool busy() const { return connecting_ || current_.has_value() || !queue_.empty(); }
    void abort(const std::string &reason);
private:
    struct Work { std::optional<Request> request; std::function<void()> local; };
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
    uint32_t serial_=0, error_=0;
    std::deque<Work> queue_;
    std::optional<Request> current_;
    Bytes outgoing_, incoming_;
    size_t sent_=0;
    std::unique_ptr<fcitx::EventSourceIO> source_;
    std::unique_ptr<fcitx::EventSourceTime> timer_;
};
} // namespace atok
#endif
