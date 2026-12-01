#ifndef ATOK_FCITX_AUX_SERVICE_H
#define ATOK_FCITX_AUX_SERVICE_H
#include "protocol.h"
#include <fcitx-utils/event.h>
#include <deque>
#include <functional>
#include <map>
#include <sys/types.h>

namespace atok {
class AuxService {
    friend struct EngineQuarantineTestAccess;
public:
    struct Binding { uint32_t session; uint64_t epoch; };
    using Enqueue=std::function<bool(Request)>;
    using BindingGetter=std::function<std::optional<Binding>()>;
    using Allocate=std::function<uint32_t()>;
    using CancelQueued=std::function<bool(uint64_t)>;
    using SaveCallback=std::function<void(bool)>;
     AuxService(fcitx::EventLoop &, Enqueue, BindingGetter, Allocate, CancelQueued={}, bool allowKanaSave=false, SaveCallback={}, bool allowNativeSave=false, bool allowDicutInitialView=false, bool installed=false);
    ~AuxService();
    bool start(const std::string &path);
    void close();
    // Clear input-binding metadata without affecting the independent GUI peer/session.
    void invalidateBinding();
    // Returns true only when the worker completion belongs to an AUX service request.
    bool onReply(const Request &, const Reply &);
     bool savePending() const { return savePending_ || nativeSavePending_; }
private:
     struct Route { uint64_t generation; uint32_t guiRequest, guiSession; uint32_t workerSession; uint32_t type; uint32_t error=0; bool save=false, saveFinish=false, saveReply=false, saveNoop=false; uint32_t saveToken=0; bool nativeSave=false; uint32_t nativeCommand=0, nativeEcho=0; };
    void io(fcitx::IOEventFlags);
    void acceptPeer();
    void receive();
    void frames();
    void flush();
    void updateInterest();
    void rejectPeer(uint32_t request=0,uint32_t session=0,uint32_t code=1);
    bool queueDestroy(uint32_t workerSession,uint64_t generation,uint32_t request=0,uint32_t guiSession=0);
    bool allocateTag(uint64_t &tag);
    bool dispatch(uint32_t type,uint32_t id,uint32_t session,const Bytes &payload);
    bool sendFrame(uint32_t type,uint32_t id,uint32_t session,const Bytes &payload);
    fcitx::EventLoop &loop_;
    Enqueue enqueue_;
    BindingGetter bindingGetter_;
    Allocate allocate_;
    CancelQueued cancelQueued_;
      bool allowKanaSave_=false, allowNativeSave_=false, allowDicutInitialView_=false, dicutRole_=false, installed_=false;
    SaveCallback saveCallback_;
     bool savePending_=false;
     bool nativeSavePending_=false;
     bool nativePropertyPending_=false;
     uint32_t nativeSaveOwner_=0;
    int listener_=-1, peer_=-1;
    std::string path_;
    dev_t socketDev_=0;
    ino_t socketIno_=0;
    uint64_t generation_=0, nextTag_=1;
    std::optional<Binding> binding_;
    uint32_t guiWorkerSession_=0;
    bool guiCreatePending_=false, cleanupGuiContext_=false;
    bool bindingDeclared_=false;
    uint32_t deferredDestroyRequest_=0;
    uint32_t maxRequestId_=0;
    std::map<uint64_t,Route> routes_;
    Bytes incoming_, outgoing_;
    size_t sent_=0;
    std::unique_ptr<fcitx::EventSourceIO> listenerSource_, peerSource_;
};
} // namespace atok
#endif
