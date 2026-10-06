#ifndef ATOK_SETTINGS_BROKER_H
#define ATOK_SETTINGS_BROKER_H
#include "protocol.h"
#include <fcitx-utils/event.h>
#include <functional>
#include <memory>

namespace atok {
// One same-UID management peer, one pending request. Never opens another worker.
class SettingsBroker {
public:
    using Submit=std::function<bool(uint32_t,const Bytes &)>;
    SettingsBroker(fcitx::EventLoop &,Submit);
    ~SettingsBroker();
    bool listen(const std::string &path);
    void reply(const Reply &);
    void failure();
private:
    void accept();
    void io(fcitx::IOEventFlags);
    void closePeer();
    void interest();
    fcitx::EventLoop &loop_;
    Submit submit_;
    int listener_=-1,peer_=-1;
    std::string path_;
    uint32_t request_=0;
    bool pending_=false;
    Bytes input_,output_;
    size_t sent_=0;
    std::unique_ptr<fcitx::EventSourceIO> listenerSource_,source_;
    std::unique_ptr<fcitx::EventSourceTime> timer_;
};
}
#endif
