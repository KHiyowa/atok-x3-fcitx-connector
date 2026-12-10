#include "async_client.h"
#include "keymap.h"
#include "engine.h"
#include <fcitx/addonfactory.h>
#include <fcitx/addonloader.h>
#include <fcitx/addonmanager.h>
#include <fcitx/inputmethodgroup.h>
#include <fcitx/inputmethodmanager.h>
#include <fcitx/inputpanel.h>
#include <fcitx/userinterfacemanager.h>
#include <fcitx/statusarea.h>
#include <fcitx-utils/event.h>
#include <array>
#include <cstdlib>
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <cerrno>
#include <iostream>
#include <fstream>
#include <iterator>
#include <sstream>
#include <string_view>
#include <filesystem>
#include <fcitx-config/iniparser.h>
#include <stdexcept>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <sys/wait.h>

namespace atok {
struct EngineQuarantineTestAccess {
    static void failWorkerForRetryTest(Engine &engine) {
        engine.client_.abort("synthetic transport loss");
    }
    static bool failedForRetryTest(const Engine &engine) { return engine.failed_; }
    static bool createdForRetryTest(const Engine &engine) { return engine.created_; }
    static void primeStaleReadbacksForRetryTest(Engine &engine) {
        engine.modeQueryPending_=true;
        engine.modeQueryEpoch_=engine.epoch_;
        engine.characterTypeQueryPending_=true;
        engine.characterTypeQueryEpoch_=engine.epoch_;
        engine.detailSettings_.pending=true;
    }
    static bool staleReadbacksForRetryTest(const Engine &engine) {
        return engine.modeQueryPending_ || engine.characterTypeQueryPending_ ||
            engine.detailSettings_.pending;
    }
    static uint32_t session(const Engine &engine) { return engine.session_; }
    static size_t deferredCount(const Engine &engine) { return engine.deferredKeys_.size(); }
    static bool drainingDeferred(const Engine &engine) { return engine.drainingDeferredKeys_; }
    static size_t conversionBarriers(const Engine &engine) { return engine.conversionBarrierPending_; }
    static void routeConversionForTest(Engine &engine,fcitx::KeyEvent &event) {
        engine.routeConversionTrigger(event);
    }
    static void routeFrontendForTest(Engine &engine,fcitx::KeyEvent &event) {
        engine.routeQueuedFrontendKey(event);
    }
    static bool fillClientQueueForTest(Engine &engine,unsigned count=257) {
        for (unsigned i=0;i<count;++i)
            if (!engine.client_.enqueue({State,engine.session_,{},engine.epoch_})) return false;
        return !engine.client_.hasQueueCapacity();
    }
    static bool fillClientQueueToLimitForTest(Engine &engine) {
        while (engine.client_.hasQueueCapacity())
            if (!engine.client_.enqueue({State,engine.session_,{},engine.epoch_})) return false;
        return engine.client_.alive() && !engine.client_.hasQueueCapacity();
    }
    static bool clientBusyForLifecycleTest(const Engine &engine) { return engine.client_.busy(); }
    static bool clientAliveForLifecycleTest(const Engine &engine) { return engine.client_.alive(); }
    static bool resetCheckingForLifecycleTest(const Engine &engine) { return engine.resetChecking_; }
    static size_t barriersForTest(const Engine &engine) { return engine.conversionBarrierPending_; }
    static void enableExplainForQueueTest(Engine &engine) {
        engine.detailSettings_.available=true;
    }
    static bool explainDisabledForTest(const Engine &engine) { return engine.explainDisabled_; }
    static bool clientAliveForTest(const Engine &engine) { return engine.client_.alive(); }
    static bool freshFrontendAppendsForTest(Engine &engine,fcitx::InputContext &ic) {
        const bool oldPressure=engine.queuePressureDeferred_;
        engine.deferredKeys_.push_back({fcitx::Key(FcitxKey_y),false,0,engine.epoch_});
        engine.queuePressureDeferred_=true;
        const fcitx::Key raw(FcitxKey_x,fcitx::KeyStates(),56);
        fcitx::KeyEvent fresh(&ic,raw);
        engine.routeQueuedFrontendKey(fresh);
        const bool ordered=fresh.accepted() && engine.deferredKeys_.size()>=2 &&
            engine.deferredKeys_[engine.deferredKeys_.size()-2].raw.sym()==FcitxKey_y &&
            engine.deferredKeys_.back().raw.code()==56;
        if (fresh.accepted() && engine.conversionBarrierPending_)
            --engine.conversionBarrierPending_;
        engine.deferredKeys_.pop_back();
        engine.deferredKeys_.pop_back();
        engine.queuePressureDeferred_=oldPressure;
        return ordered;
    }
    static bool droppedEntriesRetireBarriersForTest(Engine &engine) {
        const size_t baseline=engine.conversionBarrierPending_;
        const uint64_t staleEpoch=engine.epoch_ ? engine.epoch_-1 : engine.epoch_+1;
        engine.deferredKeys_.push_back({fcitx::Key(FcitxKey_Henkan),false,0,staleEpoch,
                                        true,false,engine.focusGeneration_});
        engine.deferredKeys_.push_back({fcitx::Key(FcitxKey_x),false,0,staleEpoch,
                                        false,true,engine.focusGeneration_});
        engine.conversionBarrierPending_+=2;
        engine.drainDeferredKeysIfReady();
        if (engine.conversionBarrierPending_!=baseline) return false;

        const bool wasActive=engine.active_;
        engine.active_=false;
        engine.deferredKeys_.push_back({fcitx::Key(FcitxKey_Henkan),false,0,engine.epoch_,
                                        true,false,engine.focusGeneration_});
        engine.deferredKeys_.push_back({fcitx::Key(FcitxKey_x),false,0,engine.epoch_,
                                        false,true,engine.focusGeneration_});
        engine.conversionBarrierPending_+=2;
        engine.drainDeferredKeysIfReady();
        engine.active_=wasActive;
        return engine.conversionBarrierPending_==baseline;
    }
    static bool deferredFrontendPairFifoForTest(const Engine &engine,uint32_t code) {
        std::vector<const Engine::DeferredKey *> pair;
        for (const auto &key : engine.deferredKeys_)
            if (key.frontendReplay && static_cast<uint32_t>(key.raw.code())==code)
                pair.push_back(&key);
        return pair.size()==2 && !pair[0]->release && pair[1]->release;
    }
    static bool deferredOrdinaryPairForTest(const Engine &engine,uint32_t sym) {
        bool press=false,release=false;
        for (const auto &key : engine.deferredKeys_) {
            if (static_cast<uint32_t>(key.raw.sym())!=sym || key.frontendReplay ||
                key.conversionTrigger) continue;
            press|=!key.release;
            release|=key.release;
        }
        return press && release;
    }
    static void blockClientForReservationTest(Engine &engine) {
        if (!engine.client_.enqueue({State,engine.session_,{},engine.epoch_}))
            throw std::runtime_error("queue transport barrier for decision reservation test");
    }
    static void queueMixedReservationsForLifecycleTest(Engine &engine, fcitx::InputContext &ic) {
        blockClientForReservationTest(engine);
        fcitx::KeyEvent inflight(&ic,fcitx::Key(FcitxKey_Henkan));
        engine.routeConversionTrigger(inflight);
        if (!inflight.accepted() || engine.conversionBarrierPending_!=1)
            throw std::runtime_error("decision reservation is submitted before lifecycle transition");
        engine.resetChecking_=true;
        fcitx::KeyEvent conversion(&ic,fcitx::Key(FcitxKey_Henkan));
        engine.routeConversionTrigger(conversion);
        fcitx::KeyEvent replay(&ic,fcitx::Key(FcitxKey_x));
        engine.routeQueuedFrontendKey(replay);
        engine.resetChecking_=false;
        if (!conversion.accepted() || !replay.accepted() ||
            engine.deferredKeys_.size()!=2 || engine.conversionBarrierPending_!=3)
            throw std::runtime_error("conversion and frontend replay reservations remain deferred");
    }
    static void queueFrontendReplayBeforeInputForTest(Engine &engine) {
        engine.deferredKeys_.push_back({fcitx::Key(FcitxKey_x),false,0,engine.epoch_,
                                        false,true,engine.focusGeneration_});
        ++engine.conversionBarrierPending_;
        engine.deferredKeys_.push_back({fcitx::Key(FcitxKey_y),false,0,engine.epoch_});
        engine.drainDeferredKeysIfReady();
    }
    static void primeCandidateKeysForDestroyTest(Engine &engine) {
        engine.active_=true;
        engine.created_=true;
        engine.candidateKeys_.alphabet=true;
        engine.candidateKeys_.pending=false;
    }
    static bool candidateKeyPending(const Engine &engine) { return engine.candidateKeys_.pending; }
    static bool candidateKeyAlphabet(const Engine &engine) { return engine.candidateKeys_.alphabet; }
    static uint64_t candidateKeyGeneration(const Engine &engine) { return engine.candidateKeys_.generation; }
    static void prepareCandidateKeyReply(Engine &engine,fcitx::InputContext &ic,
                                         uint32_t session,uint64_t epoch,
                                         uint64_t inputGeneration) {
        engine.active_=true; engine.created_=true; engine.session_=session; engine.epoch_=epoch;
        engine.context_=ic.watch();
        engine.dictionaryAvailability_.inputGeneration=inputGeneration;
        engine.candidateKeys_.pending=true; engine.candidateKeys_.generation=4;
        engine.candidateKeys_.inputGeneration=inputGeneration;
        engine.candidateKeys_.token=30; engine.candidateKeys_.alphabet=false;
        engine.candidateKeys_.replySeen=false; engine.candidateKeys_.error=false;
        engine.candidateKeys_.snapshotSeen=false;
    }
    static void candidateKeyReply(Engine &engine,const Request &request,const Reply &reply) {
        engine.handleCandidateKeyReply(request,reply);
    }
    static bool candidateKeyIsPending(const Engine &engine) { return engine.candidateKeys_.pending; }
    static void setCandidateKeyAlphabet(Engine &engine,bool value) { engine.candidateKeys_.alphabet=value; }
    static void setCandidateInputGeneration(Engine &engine,uint64_t value) {
        engine.dictionaryAvailability_.inputGeneration=value;
    }
    static uint64_t epoch(const Engine &engine) { return engine.epoch_; }
    static uint64_t focusGeneration(const Engine &engine) { return engine.focusGeneration_; }
    static void detach(Engine &engine) { engine.detachInputQuarantineStatus(); }
    static void sync(Engine &engine) { engine.syncInputQuarantineStatus(); }
    static void arm(Engine &engine) {
        engine.inputQuarantined_=true;
        engine.inputQuarantineSession_=engine.session_;
        engine.syncInputQuarantineStatus();
    }
    static void clear(Engine &engine) { engine.clearInputQuarantineStatus(); }
    static fcitx::SimpleAction *action(const Engine &engine) {
        return engine.quarantineAction_.get();
    }
    static bool statusActionsAttached(const Engine &engine,fcitx::InputContext &ic) {
        const auto actions=ic.statusArea().actions(fcitx::StatusGroup::InputMethod);
        for (auto *action : {engine.propertyAuxAction_.get(),engine.dicutAction_.get(),
                             engine.helpAction_.get(),engine.quarantineAction_.get()})
            if (action && std::find(actions.begin(),actions.end(),action)==actions.end())
                return false;
        return true;
    }
    static void deliver(Engine &engine,uint32_t sourceSession,uint32_t reason,uint64_t epoch) {
        Request request{QuerySpanLink,engine.session_,{},epoch};
        Reply notice;
        notice.type=InputQuarantined;
        notice.request=1;
        notice.session=sourceSession;
        notice.noticeSchema=1;
        notice.noticeReason=reason;
        engine.reply(request,notice);
    }
    static void armEscapeRecovery(Engine &engine) {
        engine.inputQuarantined_=true;
        engine.inputQuarantineSession_=engine.session_;
        engine.syncInputQuarantineStatus();
        Request request{Key,engine.session_,integers({27,0xff1b,0}),engine.epoch_};
        Reply notice;
        notice.type=InputQuarantined;
        notice.request=1;
        notice.session=engine.session_;
        notice.noticeSchema=1;
        notice.noticeReason=2;
        engine.reply(request,notice);
    }
    static bool modeKnown(const Engine &engine) { return engine.modeKnown_; }
    static bool kanaMode(const Engine &engine) { return engine.kanaMode_; }
    static bool characterTypeKnown(const Engine &engine) { return engine.characterTypeKnown_; }
    static bool alphabetCharacterType(const Engine &engine) { return engine.alphabetCharacterType_; }
    static bool modeQueryPending(const Engine &engine) { return engine.modeQueryPending_; }
    static bool modeQueryDeferred(const Engine &engine) { return engine.modeQueryDeferred_; }
    static bool characterQueryDeferred(const Engine &engine) { return engine.characterTypeQueryDeferred_; }
    static size_t readbackReservationCount(const Engine &engine) {
        return engine.client_.readbackReservationCount();
    }
    static void invalidateModeReadbackForTest(Engine &engine) {
        // Models the settings/recovery boundary that invalidates both cached
        // values without starting a new transaction. The queue-pressure
        // fixtures use it to reach the ordinary finishActivate() branches.
        engine.modeKnown_=false; engine.modeQueryPending_=false; engine.modeQueryEpoch_=0;
        engine.modeReplySeen_=false; engine.queriedMode_=-1;
        engine.characterTypeKnown_=false; engine.characterTypeQueryPending_=false;
        engine.characterTypeQueryEpoch_=0; engine.characterTypeFailed_=false;
        engine.modeQueryDeferred_=false; engine.characterTypeQueryDeferred_=false;
        engine.recoveryModeReadbackPending_=false;
        engine.recoveryCharacterReadbackPending_=false;
    }
    static void propertySaveCompletedForTest(Engine &engine,bool ok) {
        engine.handlePropertySaveCompletion(ok);
    }
    static bool failed(const Engine &engine) { return engine.failed_; }
    static bool recoveryPriorityReserved(const Engine &engine) {
        return engine.client_.recoveryPriorityQueued();
    }
    static void setResetChecking(Engine &engine,bool value) { engine.resetChecking_=value; }
    static void setSavePending(Engine &engine,bool value) {
        if(!engine.auxService_) {
            engine.auxService_=std::make_unique<AuxService>(
                engine.instance_->eventLoop(),
                [](Request){return true;},
                [&engine]()->std::optional<AuxService::Binding> {
                    return AuxService::Binding{engine.session_,engine.epoch_};
                },
                [](){return 1u;});
        }
        engine.auxService_->savePending_=value;
    }
    static bool fillReadbackQueue(Engine &engine,unsigned count) {
        for(unsigned i=0;i<count;i++)
            if(!engine.client_.enqueue({State,engine.session_,{},engine.epoch_})) return false;
        return engine.client_.alive();
    }
    static bool enqueueAlreadyEncodedKanaKey(Engine &engine,bool unmappable=false,
                                              bool previousEpoch=false,bool previousFocus=false) {
        const fcitx::Key raw(FcitxKey_a,fcitx::KeyStates(),unmappable?0:38);
        auto mapped=unmappable
            ? std::optional<std::array<uint32_t,3>>(std::array<uint32_t,3>{65,97,0})
            : engine.kanaLayout_->map(raw);
        if(!mapped) return false;
        uint64_t id=engine.nextRecoveryModeKeyId_++;
        if(!id) id=engine.nextRecoveryModeKeyId_++;
        engine.keys_.push_back({raw,0,*mapped,false,0,id});
        Request request{Key,engine.session_,
            integers({(*mapped)[0],(*mapped)[1],(*mapped)[2]}),
            previousEpoch&&engine.epoch_ ? engine.epoch_-1 : engine.epoch_};
        request.recoveryModeKey=true;
        request.recoveryModeKeyId=id;
        request.recoveryModeRawKey={uint32_t(raw.sym()),
                                    static_cast<uint32_t>(raw.states()),
                                    uint32_t(raw.code())};
        request.recoveryModeFocusGeneration=previousFocus&&engine.focusGeneration_
            ? engine.focusGeneration_-1 : engine.focusGeneration_;
        const auto ref=engine.context_;
        const auto sid=engine.session_;
        const auto keyEpoch=request.epoch;
        const auto keyFocus=request.recoveryModeFocusGeneration;
        request.recoveryModeFallback=[&engine,ref,sid,keyEpoch,keyFocus,raw] {
            auto *target=ref.get();
            if(target && target==engine.context_.get() && sid==engine.session_ &&
               keyEpoch==engine.epoch_ && keyFocus==engine.focusGeneration_ &&
               engine.active_ && target->hasFocus())
                engine.forwardRawKey(target,raw,false,0);
        };
        return engine.client_.enqueue(std::move(request));
    }
    static bool enqueueState(Engine &engine) {
        return engine.client_.enqueue({State,engine.session_,{},engine.epoch_});
    }
    static bool enqueueFollowupRebaseDecision(Engine &engine) {
        return engine.client_.enqueueDecision([&engine]() -> std::optional<Request> {
            if(!enqueueAlreadyEncodedKanaKey(engine)) return std::nullopt;
            engine.kanaMode_=false;
            engine.modeKnown_=true;
            engine.alphabetCharacterType_=false;
            engine.characterTypeKnown_=true;
            engine.rebaseQueuedKeysAfterRecovery();
            return Request{State,engine.session_,{},engine.epoch_};
        });
    }
    static void deliverStaleModeQueryReply(Engine &engine) {
        const uint64_t oldEpoch=engine.epoch_ ? engine.epoch_-1 : engine.epoch_+1;
        Request old{AuxGet,engine.session_,{},oldEpoch};
        old.inputModeQuery=true;
        Reply aux;aux.type=AuxReply;aux.session=engine.session_;aux.request=1;
        aux.opaqueBytes=integers({1});
        engine.reply(old,aux);
    }
};
}
#include <unistd.h>

#ifndef ATOK_DEFAULT_HELP_OPENER
#define ATOK_DEFAULT_HELP_OPENER "/tmp/opencode/atokx3-help-opener"
#endif

// Helper execution is covered by the production path safety checks. Keep the
// self-capturing test binary under a private directory below sticky /tmp,
// rather than exposing it through a group-writable build directory.
static std::vector<std::string> privateHelperDirectories;
static void cleanupPrivateTestHelpers()
{
    for (const auto &directory : privateHelperDirectories) {
        (void)std::filesystem::remove_all(directory);
    }
}
[[maybe_unused]] static std::string privateTestHelper()
{
    char directory[] = "/var/tmp/atok-test-helper-XXXXXX";
    char *created = mkdtemp(directory);
    if (!created) return {};
    char self[4096];
    const auto length = readlink("/proc/self/exe", self, sizeof(self) - 1);
    if (length <= 0) return {};
    self[length] = 0;
    const std::string target = std::string(created) + "/helper";
    std::error_code error;
    std::filesystem::copy_file(self, target, error);
    if (error || chmod(target.c_str(), 0700) < 0) return {};
    privateHelperDirectories.emplace_back(created);
    static const bool cleanupRegistered = std::atexit(cleanupPrivateTestHelpers) == 0;
    (void)cleanupRegistered;
    return target;
}

using namespace atok;
void check(bool value, const char *message) { if (!value) throw std::runtime_error(message); }
bool allowPredictionRequests=false;
void writeBytes(int fd, const Bytes &data, bool fragmented);
Bytes response(const Bytes &q, uint32_t type, const Bytes &payload);
bool autoCandidateKeyReadback=true;
bool isCandidateKeyQuery(const Bytes &frame) {
    return frame.size()>=82 && u32(frame.data()+8)==AuxGet &&
        u32(frame.data()+40)==0x04200003 && u32(frame.data()+24)==5 &&
        u32(frame.data()+28)==2 && u32(frame.data()+52)==5 &&
        u32(frame.data()+66)==6 && u32(frame.data()+70)==0x501988dc &&
        u32(frame.data()+74)==0x9078629e;
}
void answerCandidateKeyReadback(int fd,const Bytes &q) {
    Bytes aux=integers({4,7,3,7,3,0x04300003,u32(q.data()+44),1,0,1});
    auto append=[&](std::initializer_list<uint16_t> value) {
        put(aux,value.size());
        for(auto c:value){aux.push_back(c>>8);aux.push_back(c);}
    };
    append({0x5165,0x529b,0x30fb,0x5909,0x63db});
    append({0x5019,0x88dc,0x9078,0x629e,0x30ad,0x30fc});
    append({0x6570,0x5b57});
    writeBytes(fd,response(q,AuxReply,aux),false);
    writeBytes(fd,response(q,Done,integers({0})),false);
}
Bytes readFrame(int fd) {
    for (;;) {
        Bytes data(4); size_t offset=0;
        while (offset<data.size()) {
            auto n=recv(fd, data.data()+offset, data.size()-offset, 0);
            check(n>0, "mock read EOF"); offset+=n;
            if (offset==4 && data.size()==4) { auto length=u32(data.data()); check(length<=MaxFrame, "mock oversize"); data.resize(length+4); }
        }
        if (!allowPredictionRequests && data.size()>=20 && u32(data.data()+8)==QueryPrediction) {
            writeBytes(fd,response(data,Error,integers({1})),false);
            writeBytes(fd,response(data,Done,integers({1})),false);
            continue;
        }
        if (autoCandidateKeyReadback && isCandidateKeyQuery(data)) {
            answerCandidateKeyReadback(fd,data);
            continue;
        }
        return data;
    }
}
void writeBytes(int fd, const Bytes &data, bool fragmented=false) {
    for (size_t offset=0; offset<data.size();) {
        auto n=send(fd, data.data()+offset, fragmented ? 1 : data.size()-offset, MSG_NOSIGNAL);
        check(n>0, "mock send failed"); offset+=n;
    }
}
/* A correction-shaped snapshot can trigger a prediction query after the
   scripted reset. Reject only that optional request; keep all other extra
   requests as test failures. */
void drainPredictionQueries(int fd, const char *unexpected) {
    for (;;) {
        uint8_t head[4];
        auto n=recv(fd,head,sizeof(head),MSG_PEEK|MSG_WAITALL);
        check(n>=0,"mock peek failed");
        if (!n) return;
        check(n==4,"partial probe bytes");
        auto length=u32(head);
        check(length>=16 && length<=MaxFrame,"probe frame length");
        Bytes frame(length+4); size_t got=0;
        while (got<frame.size()) { n=recv(fd,frame.data()+got,frame.size()-got,0); check(n>0,"EOF mid extra request"); got+=n; }
        if(isCandidateKeyQuery(frame)) {
            answerCandidateKeyReadback(fd,frame);
            continue;
        }
        check(u32(frame.data()+8)==QueryPrediction,unexpected);
        check(frame.size()==24 && u32(frame.data()+20)==2,"prediction query schema");
        writeBytes(fd,response(frame,Error,integers({1})));
        writeBytes(fd,response(frame,Done,integers({1})));
    }
}
Bytes response(const Bytes &q, uint32_t type, const Bytes &payload={}) {
    return encode({type, u32(q.data()+16), payload}, u32(q.data()+12));
}
Bytes responseSession(const Bytes &q,uint32_t type,uint32_t session,const Bytes &payload={}) {
    return encode({type,session,payload},u32(q.data()+12));
}
Bytes text(std::initializer_list<uint16_t> units) {
    Bytes data=integers({uint32_t(units.size())});
    for (auto unit : units) { data.push_back(unit>>8); data.push_back(unit); }
    return data;
}
/* An AUX reply for the read-only 漢字入力モード GetProperty.  The payload keeps
   the real LE shape: schema 4 / 7 integers / 3 strings, with the queried token
   echoed and only the enum label varied. */
Bytes inputModeReply(const Bytes &query, bool kana) {
    check(u32(query.data()+8)==AuxGet,"mode reply must answer an AUX Get");
    const uint32_t token=u32(query.data()+44);
    Bytes aux=integers({4,7,3,7,3,0x04300003,token,1,0,1});
    for (const Bytes &value : {text({0x5165,0x529b,0x30fb,0x5909,0x63db}),
                               text({0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9}),
                               kana ? text({0x30ab,0x30ca,0x6f22}) : text({0xff32,0x6f22})})
        aux.insert(aux.end(),value.begin(),value.end());
    return response(query,AuxReply,aux);
}
void answerDefaultCharacterTypeReadback(int fd) {
    auto q=readFrame(fd); check(u32(q.data()+8)==AuxGet,"verified input mode must be followed by character type readback");
    check(u32(q.data()+40)==0x04200003,"default character type fixture must use read-only GetProperty");
    const auto section=text({0x5165,0x529b,0x30fb,0x5909,0x63db});
    const auto key=text({0x5165,0x529b,0x6587,0x5b57,0x7a2e});
    Bytes aux=integers({4,7,3,7,3,0x04300003,u32(q.data()+44),1,0,1});
    for (const auto &s : {section,key,text({0x3072,0x3089,0x304c,0x306a})}) aux.insert(aux.end(),s.begin(),s.end());
    writeBytes(fd,response(q,AuxReply,aux)); writeBytes(fd,response(q,Done,integers({0})));
}
Bytes state(uint32_t caret=1) {
    Bytes data=integers({1,0,0,0,0,0,0,caret});
    auto value=text({0x3042,0xd83d,0xde00}); data.insert(data.end(), value.begin(), value.end());
    auto feedback=integers({3,1,2,2}); data.insert(data.end(),feedback.begin(),feedback.end());
    return data;
}
struct Mock {
    std::string directory, path;
    int listener=-1;
    pid_t child=-1;
    // The alarm is a hang guard for the mock child, not a behaviour deadline.
    // Fixtures whose native-cadence flow needs more wall clock pass a larger
    // budget explicitly instead of weakening the guard for every test.
    explicit Mock(std::function<void(int)> serve, unsigned alarmSeconds=5) {
        char temp[]="/tmp/opencode/atok-client-XXXXXX";
        auto *dir=mkdtemp(temp); check(dir, "mkdtemp"); directory=dir; path=directory+"/worker.sock";
        listener=socket(AF_UNIX, SOCK_STREAM|SOCK_CLOEXEC, 0); check(listener>=0, "listen socket");
        sockaddr_un address{}; address.sun_family=AF_UNIX; std::strcpy(address.sun_path,path.c_str());
        check(bind(listener,reinterpret_cast<sockaddr *>(&address),sizeof(address))==0, "bind");
        chmod(path.c_str(),0600); check(listen(listener,1)==0,"listen");
        child=fork(); check(child>=0,"fork");
        if (!child) {
            alarm(alarmSeconds);
            int peer=accept(listener,nullptr,nullptr);
            try { check(peer>=0,"accept"); serve(peer); ::close(peer); _exit(0); }
            catch (const std::exception &e) { std::cerr << "mock: " << e.what() << '\n'; _exit(1); }
        }
        ::close(listener); listener=-1;
    }
    ~Mock() {
        if (child>0) { kill(child,SIGKILL); waitpid(child,nullptr,0); }
        unlink(path.c_str()); rmdir(directory.c_str());
    }
    void wait() { int status=0; check(waitpid(child,&status,0)==child,"waitpid"); child=-1; check(WIFEXITED(status)&&WEXITSTATUS(status)==0,"mock failed"); }
};
void run(fcitx::EventLoop &loop, uint64_t timeout=2000000) {
    auto guard=loop.addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+timeout,0,
        [](fcitx::EventSourceTime *,uint64_t) -> bool { throw std::runtime_error("test hung"); });
    check(loop.exec(),"event loop failed");
}
void macKanaSampleTest() {
    KanaLayout layout; std::string error;
    check(layout.loadFile(ATOK_TEST_MAC_KANA_SAMPLE,error),"Mac-compatible US kana sample compiles");
    struct Row { std::vector<uint32_t> codes; std::u32string normal,shift; };
    const std::vector<Row> rows={
        {{49,10,11,12,13,14,15,16,17,18,19,20,21}, U"｀ぬふあうえおやゆよわほ゜", U"〜ぬふぁぅぇぉゃゅょをほ「"},
        {{24,25,26,27,28,29,30,31,32,33,34,35,51}, U"たていすかんなにらせ゛むへ", U"たてぃすヵんなにらせ」ーゑ"},
        {{38,39,40,41,42,43,44,45,46,47,48}, U"ちとしはきくまのりれけ", U"ちとしゎきくまのりれろ"},
        {{52,53,54,55,56,57,58,59,60,61}, U"つさそひこみもねるめ", U"っさそゐこみも、。・"}
    };
    // Unicode correspondence for JIS X0201, not a physical keyboard map.
    const std::u32string halfwidth=U"。「」、・ヲァィゥェォャュョッーアイウエオカキクケコサシスセソタチツテトナニヌネノハヒフヘホマミムメモヤユヨラリルレロワン゛゜";
    check(halfwidth.size()==63,"halfwidth Unicode correspondence size");
    unsigned count=0;
    for (const auto &row:rows) {
        check(row.codes.size()==row.normal.size() && row.codes.size()==row.shift.size(),"sample row sizes");
        for (unsigned shift=0;shift<2;++shift) {
            const auto &plane=shift ? row.shift : row.normal;
            for (size_t i=0;i<row.codes.size();++i) {
                uint32_t expected=plane[i];
                if (expected==U'｀') expected='`';
                else if (expected==U'〜') expected='~';
                else if (expected>=0x3041 && expected<=0x3096) expected+=0x60;
                auto index=halfwidth.find(expected);
                if (index!=std::u32string::npos) expected=0xff61+index;
                auto mapped=layout.map(fcitx::Key(FcitxKey_a,fcitx::KeyStates(shift),row.codes[i]));
                check(mapped && (*mapped)[1]==expected && (*mapped)[2]==shift,"Mac-compatible sample assignment");
                ++count;
            }
        }
    }
    check(count==94,"all sample key levels checked");
    std::cout << "PASS Mac-compatible US kana sample: all 47 keys / 94 normal-Shift assignments\n";
}
void protocolTests() {
    /* A correlated, hidden explanation reply is valid optional IPC data. */
    auto explainQuery=encode({25,1,integers({1})},9);
    auto explainPayload=integers({1,0,0,0,0,0}); /* schema, revision, visible, count, empty preedit */
    auto explainReply=decode(response(explainQuery,113,explainPayload));
    check(explainReply.type==113 && !explainReply.explain.visible && explainReply.explain.lines.empty(),
          "hidden explanation reply decoded");
    auto explainRequest=encode({QueryExplain,9,integers({1})},10);
    check(u32(explainRequest.data()+8)==25 && explainRequest.size()==24,
          "explanation query is fixed schema-only request");
    bool badExplainRequest=false;
    try { (void)encode({QueryExplain,9,integers({1,2})},10); }
    catch(const std::exception &) { badExplainRequest=true; }
    check(badExplainRequest,"explanation query must reject extra fields");
    auto appendExplain=[](Bytes &out,const Bytes &value) { out.insert(out.end(),value.begin(),value.end()); };
    Bytes explainVisible=integers({1,0,7,1,2});
    appendExplain(explainVisible,text({'p'}));
    put(explainVisible,2); appendExplain(explainVisible,text({'T'})); appendExplain(explainVisible,text({'0'}));
    put(explainVisible,3); appendExplain(explainVisible,text({'A'})); appendExplain(explainVisible,text({'1'}));
    auto parsedExplain=decode(response(explainQuery,113,explainVisible));
    check(parsedExplain.explain.visible && parsedExplain.explain.revision==7 &&
          parsedExplain.explain.preedit=="p" && parsedExplain.explain.lines.size()==2 &&
          parsedExplain.explain.lines[1].type==3 && parsedExplain.explain.lines[1].spans=="1",
          "visible explanation schema decoded with UTF-16 mask");
    for (auto bad : {integers({2,0,7,1,1,0}), integers({1,0,0,1,0,0}),
                     integers({1,0,7,1,0,0}), integers({1,0,7,1,17,0})}) {
        bool rejected=false;
        try { (void)decode(response(explainQuery,113,bad)); } catch(const std::exception &) { rejected=true; }
        check(rejected,"malformed explanation header accepted");
    }
    Bytes splitPair=integers({1,0,8,1,1,0});
    appendExplain(splitPair,text({})); put(splitPair,0); appendExplain(splitPair,text({0xd83d,0xde00}));
    appendExplain(splitPair,text({'0','1'}));
    bool splitRejected=false;
    try { (void)decode(response(explainQuery,113,splitPair)); } catch(const std::exception &) { splitRejected=true; }
    check(splitRejected,"explanation span mask may not split a UTF-16 surrogate pair");
    auto get=encode({AuxGet,2,integers({0x70000001})},7);
    check(u32(get.data()+8)==AuxGet && u32(get.data()+16)==2,"AUX GET wire type/session");
    Bytes aux=integers({0x70000001,2,1,0x88100003,42,1});
    aux.push_back(0x00); aux.push_back(0x41);
    auto parsed=decode(response(get,AuxReply,aux));
    check(parsed.opaqueBytes==aux,"AUX payload retained opaquely after validation");
    for (auto bad : {integers({1,1,0}), integers({1,0,1,5000}), integers({1,0,1,1,0xd800})}) {
        bool rejected=false; try { decode(response(get,AuxReply,bad)); } catch (const std::exception &) { rejected=true; }
        check(rejected,"malformed AUX reply accepted");
    }
    Bytes q=encode({State,1,{}},1);
    auto decoded=decode(response(q,Snapshot,state()));
    check(decoded.state.preedit.utf8=="あ😀", "UTF16 decode");
    check(decoded.state.cursor==3 && decoded.state.preedit.offsets==std::vector<int>({0,3,-1,7}),"caret mapping");
    check(decoded.state.feedback==std::vector<uint32_t>({1,2,2}),"feedback decode");
    // SNAPSHOT schema 1 still ends after comments; schema 2 appends exactly one
    // detail flag per candidate. Unknown schema/bits and truncated/count-mismatch
    // trails are rejected so stale structured metadata cannot be guessed.
    auto append=[](Bytes &out, const Bytes &value) {
        out.insert(out.end(),value.begin(),value.end());
    };
    Bytes flagBase=integers({1,1,2,1,2,1,0,0});
    append(flagBase,text({'a'}));
    append(flagBase,text({'A'})); append(flagBase,text({'B'}));
    append(flagBase,integers({1,0}));
    append(flagBase,text({'n'})); append(flagBase,text({}));
    auto v1=decode(response(q,Snapshot,flagBase));
    check(v1.state.focused && v1.state.detailFlags.empty(),"schema 1 has no detail flags and first word is focused");
    Bytes v1FocusedZero=flagBase; v1FocusedZero[3]=0; // First word stays focused=0, not a schema tag.
    auto v1Zero=decode(response(q,Snapshot,v1FocusedZero));
    check(!v1Zero.state.focused && v1Zero.state.detailFlags.empty(),"schema 1 focused=0 remains a state bit");
    Bytes v2=flagBase; append(v2,integers({2,2,1,0}));
    auto decoded2=decode(response(q,Snapshot,v2));
    check(decoded2.state.focused && decoded2.state.detailFlags==std::vector<uint32_t>({1,0}),
          "schema 2 detail flags after an unchanged focused first word");
    Bytes v2FocusedZero=v1FocusedZero; append(v2FocusedZero,integers({2,2,1,0}));
    auto decoded2Zero=decode(response(q,Snapshot,v2FocusedZero));
    check(!decoded2Zero.state.focused && decoded2Zero.state.detailFlags==std::vector<uint32_t>({1,0}),
          "schema 2 keeps focused=0 distinct from the trailing schema tag");
    auto rejectsSnapshot=[&](const Bytes &payload) {
        try { (void)decode(response(q,Snapshot,payload)); return false; }
        catch (const std::exception &) { return true; }
    };
    Bytes badCount=flagBase; append(badCount,integers({2,1,1}));
    check(rejectsSnapshot(badCount),"detail flag count must equal candidate count");
    Bytes truncated=flagBase; append(truncated,integers({2,2,1}));
    check(rejectsSnapshot(truncated),"truncated detail flags must be rejected");
    Bytes unknownBits=flagBase; append(unknownBits,integers({2,2,1,4}));
    check(rejectsSnapshot(unknownBits),"reserved detail flag bits must be rejected");
    Bytes badSchema=flagBase; append(badSchema,integers({3,2,1,0}));
    check(rejectsSnapshot(badSchema),"unknown snapshot schema must be rejected");
    Bytes nine=integers({1,1,9,1,9,1,0,0});
    append(nine,text({'a'}));
    for (uint16_t i=0;i<9;++i) append(nine,text({uint16_t('a'+i)}));
    append(nine,integers({1,0}));
    for (uint16_t i=0;i<9;++i) append(nine,text({uint16_t('n'+i)}));
    append(nine,integers({2,9}));
    for (uint32_t i=0;i<9;++i) put(nine,i==0||i==8 ? 1u : 0u);
    auto nineDecoded=decode(response(q,Snapshot,nine));
    check(nineDecoded.state.detailFlags.size()==9 && nineDecoded.state.detailFlags[0]==1 &&
          nineDecoded.state.detailFlags[8]==1 && nineDecoded.state.detailFlags[1]==0,
          "page_count 9 detail flag boundary");
    auto badFeedback=state(); badFeedback.back()=1; // Split a surrogate pair's decoration.
    bool feedbackRejected=false;
    try { decode(response(q,Snapshot,badFeedback)); } catch (const std::exception &) { feedbackRejected=true; }
    check(feedbackRejected,"split surrogate feedback must be rejected");
    for (auto bad : {response(q,Snapshot,state(2)), response(q,Commit,text({0xd800})),
                     response(q,Commit,text({0xdc00})), response(q,Commit,text({0})),
                      response(q,Done,integers({8})), response(q,999,{})}) {
        bool rejected=false; try { decode(bad); } catch (const std::exception &) { rejected=true; }
        check(rejected,"bad protocol accepted");
    }
    auto mapped=mapKey(fcitx::Key(FcitxKey_a));
    check(mapped && (*mapped)[0]=='A' && (*mapped)[1]=='a',"letter map");
    check((*mapKey(fcitx::Key(FcitxKey_Up)))[0]==0x26,"IIIMF Up map");
    check(*mapKey(fcitx::Key(FcitxKey_BackSpace))==std::array<uint32_t,3>{8,0xff08,0},"IIIMF Backspace map");
    check(mapKey(fcitx::Key(FcitxKey_Tab))==std::array<uint32_t,3>{9,0xff09,0},"IIIMF Tab map");
    check(mapKey(fcitx::Key(FcitxKey_ISO_Left_Tab,fcitx::KeyState::Shift))==std::array<uint32_t,3>{9,0xfe20,1},"IIIMF Shift Tab map");
    check(mapKey(fcitx::Key(FcitxKey_Tab,fcitx::KeyState::Shift))==std::array<uint32_t,3>{9,0xff09,1},"IIIMF shifted Tab map");
    check(*mapKey(fcitx::Key(FcitxKey_a,fcitx::KeyState::Ctrl))==std::array<uint32_t,3>{65,97,2},"Ctrl translation");
    check(*mapKey(fcitx::Key(FcitxKey_Left,fcitx::KeyState::Ctrl_Shift))==std::array<uint32_t,3>{0x25,0xff51,3},"Shift Ctrl arrow");
    check((*mapKey(fcitx::Key(FcitxKey_Down)))[0]==0x28,"Down translation");
    check((*mapKey(fcitx::Key(FcitxKey_A,fcitx::KeyState::Shift)))[1]=='A',"uppercase symbol");
    check(mapKey(fcitx::Key(FcitxKey_dollar,fcitx::KeyState::Shift))==std::array<uint32_t,3>{'4','$',1},
          "Shift dollar is delivered to ATOK as the digit key");
    // Printable ASCII symbols reach the LE with the base key code of their
    // physical key. % and ? must not use their ASCII key codes (37/63),
    // which the real LE forwards instead of inserting the symbol.
    struct SymbolCase { fcitx::KeySym sym; uint32_t code; uint32_t ch; };
    for (auto c : std::vector<SymbolCase>{
            {FcitxKey_exclam,49,'!'}, {FcitxKey_quotedbl,50,'"'},
            {FcitxKey_numbersign,51,'#'}, {FcitxKey_dollar,52,'$'},
            {FcitxKey_percent,53,'%'}, {FcitxKey_ampersand,54,'&'},
            {FcitxKey_parenleft,56,'('}, {FcitxKey_parenright,57,')'},
            {FcitxKey_asterisk,513,'*'}, {FcitxKey_plus,59,'+'},
            {FcitxKey_less,44,'<'}, {FcitxKey_greater,46,'>'},
            {FcitxKey_question,47,'?'}, {FcitxKey_underscore,92,'_'},
            {FcitxKey_braceleft,91,'{'}, {FcitxKey_bar,92,'|'},
            {FcitxKey_braceright,93,'}'}, {FcitxKey_asciitilde,514,'~'}}) {
        check(mapKey(fcitx::Key(c.sym,fcitx::KeyState::Shift))==
              std::array<uint32_t,3>{c.code,c.ch,1},"Shift symbol");
    }
    check(mapKey(fcitx::Key(FcitxKey_apostrophe))==
          std::array<uint32_t,3>{222,'\'',0},"apostrophe");
    check(mapKey(fcitx::Key(FcitxKey_apostrophe,fcitx::KeyState::Shift))==
          std::array<uint32_t,3>{222,'\'',1},"Shift apostrophe");
    check(mapKey(fcitx::Key(FcitxKey_equal))==
          std::array<uint32_t,3>{61,'=',0},"equal");
    check(mapKey(fcitx::Key(FcitxKey_equal,fcitx::KeyState::Shift))==
          std::array<uint32_t,3>{61,'=',1},"Shift equal");
    check(mapKey(fcitx::Key(FcitxKey_yen))==
          std::array<uint32_t,3>{92,0x5c,0},"yen key uses backslash character");
    check(!mapKey(fcitx::Key(FcitxKey_exclam,fcitx::KeyState::Super)),
          "Super symbol remains forwarded");
    check(!mapKey(fcitx::Key(FcitxKey_dollar,fcitx::KeyState::Hyper)),
          "Hyper symbol remains forwarded");
    check(mapKey(fcitx::Key(FcitxKey_dollar,fcitx::KeyState::Ctrl_Shift))==
          std::array<uint32_t,3>{52,'$',3},"Ctrl Shift symbol keeps modifier bits");
    check(mapKey(fcitx::Key(FcitxKey_dollar,fcitx::KeyState::Alt))==
          std::array<uint32_t,3>{52,'$',8},"Alt symbol keeps modifier bits");
    check((*mapKey(fcitx::Key(FcitxKey_Right,fcitx::KeyState::Alt)))[2]==8,"Alt translation");
    check((*mapKey(fcitx::Key(FcitxKey_Right,fcitx::KeyState::Meta)))[2]==4,"Meta translation");
    check(!mapKey(fcitx::Key(FcitxKey_a,fcitx::KeyState::Super)),"Super must not be guessed as Meta");
    check(mapKey(fcitx::Key(FcitxKey_Insert))==std::array<uint32_t,3>{155,0,0},"Insert cancels conversion without inserting a character");
    check(mapKey(fcitx::Key(FcitxKey_KP_Insert))==std::array<uint32_t,3>{155,0,0},"keypad Insert mapping");
    check(mapKey(fcitx::Key(FcitxKey_KP_Enter))==std::array<uint32_t,3>{10,0,0},"keypad Enter mapping");
    check(mapKey(fcitx::Key(FcitxKey_F2))==std::array<uint32_t,3>{113,0,0},"F2 mapping");
    check(mapKey(fcitx::Key(FcitxKey_F3))==std::array<uint32_t,3>{114,0,0},"F3 mapping");
    check(mapKey(fcitx::Key(FcitxKey_F4))==std::array<uint32_t,3>{115,0,0},"F4 mapping");
    check(mapKey(fcitx::Key(FcitxKey_F5))==std::array<uint32_t,3>{116,0,0},"F5 mapping");
    check(mapKey(fcitx::Key(FcitxKey_F11))==std::array<uint32_t,3>{122,0,0},"F11 mapping");
    check(mapKey(fcitx::Key(FcitxKey_F11,fcitx::KeyState::Ctrl))==std::array<uint32_t,3>{122,0,2},"Ctrl F11 mapping");
    check(mapKey(fcitx::Key(FcitxKey_F12,fcitx::KeyState::Ctrl))==std::array<uint32_t,3>{123,0,2},"Ctrl F12 mapping");
    check(mapKey(fcitx::Key(FcitxKey_KP_Enter,fcitx::KeyState::NumLock))==std::array<uint32_t,3>{10,0,0},"NumLock keypad Enter mapping");
    for(auto sym:{FcitxKey_F1,FcitxKey_F12,FcitxKey_KP_1,FcitxKey_KP_Add})
        check(!mapKey(fcitx::Key(sym)),"excluded key remains forwarded");
    check(!mapKey(fcitx::Key(FcitxKey_Insert,fcitx::KeyState::Ctrl)),"modified Insert remains forwarded");
    check(!mapKey(fcitx::Key(FcitxKey_F2,fcitx::KeyState::Shift)),"modified F2 remains forwarded");
    check(!mapKey(fcitx::Key(FcitxKey_F11,fcitx::KeyState::Super)),"Super F11 remains forwarded");
    KanaLayout kana;
    check(kana.available(),"standard XKB kana layout");
    auto kanaKey=[&](fcitx::KeySym sym,uint32_t code,fcitx::KeyStates mods=fcitx::KeyStates{}) {
        auto result=kana.map(fcitx::Key(sym,mods,code));
        check(bool(result),"kana key mapping missing"); return *result;
    };
    check(kanaKey(FcitxKey_a,38)==std::array<uint32_t,3>{65,0xff81,0},"A physical key -> chi");
    check(kanaKey(FcitxKey_t,28)[1]==0xff76,"T -> ka");
    check(kanaKey(FcitxKey_y,29)[1]==0xff9d,"Y -> n");
    check(kanaKey(FcitxKey_bracketleft,34)==std::array<uint32_t,3>{512,0xff9e,0},"US bracket position -> dakuten");
    check(kanaKey(FcitxKey_3,12,fcitx::KeyState::Shift)[1]==0xff67,"Shift 3 -> small a");
    check(kanaKey(FcitxKey_A,38,fcitx::KeyState::Shift)[1]==0xff81,"single-level Shift fallback");
    check(kanaKey(FcitxKey_a,38,fcitx::KeyState::Ctrl)==std::array<uint32_t,3>{65,97,2},"kana Ctrl shortcut unchanged");
    check(kanaKey(FcitxKey_space,65)[1]==32,"kana space unchanged");
    std::cout << "PASS protocol / UTF16 / caret / limited key mapping\n";
}
void normalTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd); check(u32(q.data()+8)==Create,"CREATE first");
        usleep(70000); // Event-loop timer must run during this delay.
        writeBytes(fd,response(q,Snapshot,state()),true); writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd); check(u32(q.data()+8)==Key,"KEY second");
        auto bytes=response(q,Commit,text({0x6f22,0x5b57}));
        auto forward=response(q,Forward,integers({10,10,0})); bytes.insert(bytes.end(),forward.begin(),forward.end());
        auto done=response(q,Done,integers({0})); bytes.insert(bytes.end(),done.begin(),done.end());
        writeBytes(fd,bytes);
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"unexpected extra request");
    });
    fcitx::EventLoop loop; unsigned ticks=0, done=0; std::vector<uint32_t> events; bool failed=false;
    auto tick=loop.addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
        [&ticks](fcitx::EventSourceTime *t,uint64_t) { ++ticks; t->setNextInterval(5000); t->setOneShot(); return true; });
    AsyncClient client(loop,[&](const Request &,const Reply &r) {
        events.push_back(r.type);
        if (r.type==Commit) check(r.text.utf8=="漢字","commit value");
        if (r.type==Done && ++done==2) loop.exit();
    },[&](const std::string &reason) { std::cerr << "normal failure: " << reason << '\n'; failed=true; loop.exit(); });
    check(client.connect(mock.path),"connect");
    check(client.enqueue({Create,1,{}}),"enqueue CREATE");
    check(client.enqueue({Key,1,integers({10,10,0})}),"enqueue KEY");
    bool local=false;
    check(client.enqueueLocal([&] { local=true; }),"local enqueue");
    run(loop); client.close(); mock.wait();
    if (failed || done!=2 || ticks<5 || !local)
        std::cerr << "normal: failed=" << failed << " done=" << done << " ticks=" << ticks << " local=" << local << '\n';
    check(!failed && done==2 && ticks>=5 && local,"nonblocking / local task order");
    check(events==std::vector<uint32_t>({Snapshot,Done,Commit,Forward,Done}),"reply order");
    std::cout << "PASS delayed / fragmented / coalesced / serialized replies; event loop responsive\n";
}
void diagnosticIdTest() {
    FILE *capture=tmpfile(); check(capture,"diagnostic capture");
    int saved=dup(STDERR_FILENO); check(saved>=0,"save stderr");
    check(dup2(fileno(capture),STDERR_FILENO)>=0,"redirect stderr");
    setenv("ATOK_IPC_DIAG","1",1);
    try {
        Mock mock([](int fd) {
            auto q=readFrame(fd); check(u32(q.data()+8)==Create,"diagnostic mock CREATE");
            writeBytes(fd,response(q,Done,integers({0})));
            uint8_t b; check(recv(fd,&b,1,0)==0,"diagnostic mock extra request");
        });
        fcitx::EventLoop loop;
        AsyncClient client(loop,[&](const Request &,const Reply &r) { if (r.type==Done) loop.exit(); },
            [&](const std::string &) { loop.exit(); });
        check(client.connect(mock.path),"diagnostic connect");
        check(client.enqueue({Create,1,integers({0xdeadbeef})}),"diagnostic enqueue");
        run(loop); client.close(); mock.wait();
        unsetenv("ATOK_IPC_DIAG");
        check(dup2(saved,STDERR_FILENO)>=0,"restore stderr"); close(saved);
        std::rewind(capture); std::string logs; char buffer[512];
        while (auto n=std::fread(buffer,1,sizeof(buffer),capture)) logs.append(buffer,n);
        check(logs.find("event=request_accepted id=1 session=1 type=CREATE")!=std::string::npos,
              "diagnostic request ID missing");
        check(logs.find("event=done id=1 session=1 type=CREATE")!=std::string::npos,
              "diagnostic DONE ID missing");
        check(logs.find("deadbeef")==std::string::npos && logs.find("payload")==std::string::npos,
              "diagnostic leaked request payload");
        std::fclose(capture);
    } catch (...) {
        unsetenv("ATOK_IPC_DIAG"); dup2(saved,STDERR_FILENO); close(saved); std::fclose(capture); throw;
    }
    std::cout << "PASS diagnostics expose mock request/DONE IDs without payload\n";
}
void failureTest(const std::string &mode) {
    Mock mock([&](int fd) {
        auto q=readFrame(fd);
        if (mode=="timeout") { usleep(150000); return; }
        if (mode=="partial") { writeBytes(fd,Bytes{0,0}); return; }
        if (mode=="commit-eof") { writeBytes(fd,response(q,Commit,text({0x3042}))); return; }
        auto bytes=response(q,Done,integers({0}));
        if (mode=="id") bytes[15]++;
        else if (mode=="session") bytes[19]++;
        else if (mode=="error") bytes=response(q,Done,integers({1}));
        else if (mode=="oversize") bytes=integers({MaxFrame+1});
        writeBytes(fd,bytes);
        // No second request may be replayed or sent after the protocol error.
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"request replayed after failure");
    });
    fcitx::EventLoop loop; unsigned commits=0, done=0, failures=0;
    AsyncClient client(loop,[&](const Request &,const Reply &r) {
        commits+=r.type==Commit; done+=r.type==Done;
    },[&](const std::string &) { ++failures; loop.exit(); },50000);
    check(client.connect(mock.path),"connect");
    client.enqueue({Key,1,integers({10,10,0})}); client.enqueue({State,1,{}});
    run(loop); mock.wait();
    check(failures==1 && !client.alive() && !client.busy() && !done,"failure must discard queue");
    check(commits==(mode=="commit-eof" ? 1u : 0u),"partial commit must not replay");
    std::cout << "PASS fail-closed " << mode << '\n';
}
void unsolicitedAfterDoneTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        auto bytes=response(q,Done,integers({0}));
        auto extra=response(q,AuxReply,integers({4,0,0}));
        bytes.insert(bytes.end(),extra.begin(),extra.end());
        writeBytes(fd,bytes);
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"unsolicited reply must close connection");
    });
    fcitx::EventLoop loop;unsigned done=0,failures=0;
    AsyncClient client(loop,[&](const Request &,const Reply &r){done+=r.type==Done;},
        [&](const std::string &){++failures;loop.exit();});
    check(client.connect(mock.path),"unsolicited fixture connect");
    client.enqueue({State,1,{}});
    run(loop);mock.wait();
    check(done==1&&failures==1&&!client.alive(),"extra reply after DONE must fail closed, not dereference absent request");
}
void malformedOptionalDoneTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd); check(u32(q.data()+8)==QueryExplain,"optional explanation request first");
        auto malformed=response(q,Done,integers({0}));
        malformed[23]=6; // Invalid DONE code, but exact bounded header and frame boundary.
        writeBytes(fd,malformed);
        q=readFrame(fd); check(u32(q.data()+8)==Key,"ordinary KEY must follow malformed optional DONE");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"unexpected request after optional malformed DONE");
    });
    fcitx::EventLoop loop; unsigned optionalDone=0,keyDone=0,faults=0; bool failed=false;
    AsyncClient client(loop,[&](const Request &request,const Reply &reply) {
        if (request.type==QueryExplain && reply.type==Done) ++optionalDone;
        if (request.type==Key && reply.type==Done) { ++keyDone; loop.exit(); }
    },[&](const std::string &) { failed=true; loop.exit(); });
    client.setOptionalFaultHandler([&](uint32_t type) { check(type==QueryExplain,"optional fault type"); ++faults; });
    check(client.connect(mock.path),"malformed optional connect");
    check(client.enqueue({QueryExplain,7,integers({1})}),"enqueue optional explanation");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue following KEY");
    run(loop); client.close(); mock.wait();
    check(!failed && faults==1 && optionalDone==1 && keyDone==1,"malformed optional DONE must drain transaction and preserve ordinary input");
    std::cout << "PASS malformed optional DONE disables only explanation and drains to ordinary KEY\n";
}
void malformedCorrectionCacheTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        check(u32(q.data()+8)==QueryCurrentSpanCache,"correction cache request");
        writeBytes(fd,response(q,CurrentSpanCacheReply,integers({1})));
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd);
        check(u32(q.data()+8)==Key,"ordinary KEY follows malformed cache reply");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"unexpected request after ordinary KEY");
    });
    fcitx::EventLoop loop;unsigned faults=0,keyDone=0;bool failed=false;std::string failure;
    AsyncClient client(loop,[&](const Request &q,const Reply &r) {
        if(q.type==Key&&r.type==Done){++keyDone;loop.exit();}
    },[&](const std::string &message){failed=true;failure=message;loop.exit();});
    client.setOptionalFaultHandler([&](uint32_t type) {
        check(type==QueryCurrentSpanCache,"correction cache fault type");++faults;
    });
    check(client.connect(mock.path),"correction cache fault connect");
    check(client.enqueue({QueryCurrentSpanCache,7,integers({1})}),"enqueue cache");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue key");
    run(loop);client.close();mock.wait();
    if (failed) throw std::runtime_error("malformed cache client failure: "+failure);
    check(faults==1,"malformed cache must notify optional fault once");
    check(keyDone==1,"malformed cache must drain and continue to KEY");
}
void miscorrelatedCorrectionCacheMustFailClosedTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        check(u32(q.data()+8)==QueryCurrentSpanCache,"correction cache request");
        auto malformed=response(q,CurrentSpanCacheReply,integers({1}));
        malformed[15]^=1; // Wrong request ID: malformed optional payload is not safely attributable.
        writeBytes(fd,malformed);
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"KEY must not follow miscorrelated cache reply");
    });
    fcitx::EventLoop loop;unsigned failures=0,faults=0,keyDone=0;
    AsyncClient client(loop,[&](const Request &q,const Reply &r) {
        if(q.type==Key&&r.type==Done)++keyDone;
    },[&](const std::string &){++failures;loop.exit();});
    client.setOptionalFaultHandler([&](uint32_t){++faults;});
    check(client.connect(mock.path),"miscorrelated correction cache connect");
    check(client.enqueue({QueryCurrentSpanCache,7,integers({1})}),"enqueue cache");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue following key");
    run(loop);mock.wait();
    check(failures==1&&faults==0&&keyDone==0&&!client.alive(),
          "miscorrelated correction cache reply must remain fatal");
}
void currentSpanCacheNormalThenKeyTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        check(u32(q.data()+8)==QueryCurrentSpanCache,"current-span cache request");
        Bytes payload=integers({1});
        auto title=text({0x3042});
        payload.insert(payload.end(),title.begin(),title.end());
        auto count=integers({0});payload.insert(payload.end(),count.begin(),count.end());
        writeBytes(fd,response(q,CurrentSpanCacheReply,payload));
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd);check(u32(q.data()+8)==Key,"KEY follows valid current-span cache transaction");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"unexpected request after current-span cache and KEY");
    });
    fcitx::EventLoop loop;unsigned cacheReplies=0,cacheDone=0,keyDone=0,faults=0,failures=0;
    AsyncClient client(loop,[&](const Request &q,const Reply &r) {
        if(q.type==QueryCurrentSpanCache&&r.type==CurrentSpanCacheReply)++cacheReplies;
        if(q.type==QueryCurrentSpanCache&&r.type==Done)++cacheDone;
        if(q.type==Key&&r.type==Done){++keyDone;loop.exit();}
    },[&](const std::string &){++failures;loop.exit();});
    client.setOptionalFaultHandler([&](uint32_t){++faults;});
    check(client.connect(mock.path),"current-span cache normal connect");
    check(client.enqueue({QueryCurrentSpanCache,7,integers({1})}),"enqueue current-span cache");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue KEY after current-span cache");
    run(loop);client.close();mock.wait();
    check(!failures&&cacheReplies==1&&cacheDone==1&&keyDone==1&&faults==0,
          "valid current-span cache reply and later KEY must preserve transaction");
}
void currentSpanCacheSchema2ThenKeyTest() {
    auto schema2Payload=[](uint32_t selected, const std::string &id,
                           uint32_t resourceState=0, uint32_t resourceCount=0,
                           uint32_t omitted=0) {
        Bytes payload=integers({2});
        auto append=[&](const Bytes &b){payload.insert(payload.end(),b.begin(),b.end());};
        append(text({0x3042}));
        append(integers({selected,1}));
        put(payload,static_cast<uint32_t>(id.size()));
        for (unsigned char c:id) { payload.push_back(0); payload.push_back(c); }
        append(text({'D'})); append(text({'B'}));
        append(integers({resourceState,resourceCount,omitted}));
        return payload;
    };
    auto parserRequest=encode({QueryCurrentSpanCache,7,integers({2})},42);
    auto parsed=decode(response(parserRequest,CurrentSpanCacheReply,
                                schema2Payload(0,"span-only:0")));
    check(parsed.dictionaries.schema==2 && parsed.dictionaries.selectedIndex==0 &&
          parsed.dictionaries.entries.size()==1 &&
          parsed.dictionaries.entries[0].id.utf8=="span-only:0" &&
          parsed.dictionaries.resourceStates==std::vector<uint32_t>{0} &&
          parsed.dictionaries.resourceCounts==std::vector<uint32_t>{0} &&
          parsed.dictionaries.omittedCounts==std::vector<uint32_t>{0},
          "schema2 current-span parser retains validated data");
    auto rejects=[&](Bytes payload) {
        bool rejected=false;
        try { (void)decode(response(parserRequest,CurrentSpanCacheReply,payload)); }
        catch(const std::exception &) { rejected=true; }
        return rejected;
    };
    check(rejects(schema2Payload(1,"span-only:0")),"selected index must be in range");
    check(rejects(schema2Payload(0,"span-only:1")),"span-only id must be response-position sequential");
    check(rejects(schema2Payload(0,"electronic:0")),"schema2 must reject normal electronic identity");
    check(rejects(schema2Payload(0,"span-only:0",0,1,0)),
          "NOT_FETCHED cannot claim resources");
    check(rejects(schema2Payload(0,"span-only:0",0,0,1)),
          "NOT_FETCHED cannot claim omitted resources");
    check(rejects(schema2Payload(0,"span-only:0",1,0,0)),
          "Stage A parser must reject unfetched schema2 resources");
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        check(u32(q.data()+8)==QueryCurrentSpanCache,"schema2 current-span request");
        Bytes payload=integers({2});
        auto append=[&](const Bytes &b){payload.insert(payload.end(),b.begin(),b.end());};
        append(text({0x3042}));
        append(integers({0,1}));
        append(text({'s','p','a','n','-','o','n','l','y',':','0'}));
        append(text({'D'}));
        append(text({'B'}));
        append(integers({0,0,0}));
        writeBytes(fd,response(q,CurrentSpanCacheReply,payload));
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd);
        check(u32(q.data()+8)==Key,"KEY follows schema2 current-span transaction");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,
                            "unexpected request after schema2 current-span and KEY");
    });
    fcitx::EventLoop loop;unsigned replies=0,keyDone=0,failures=0;std::string failureText;
    AsyncClient client(loop,[&](const Request &q,const Reply &r) {
        if(q.type==QueryCurrentSpanCache&&r.type==CurrentSpanCacheReply) {
            check(r.dictionaries.schema==2&&r.dictionaries.selectedIndex==0&&
                  r.dictionaries.entries.size()==1&&
                  r.dictionaries.entries[0].id.utf8=="span-only:0",
                  "validated schema2 reply reaches client callback");
            ++replies;
        }
        if(q.type==Key&&r.type==Done){++keyDone;loop.exit();}
    },[&](const std::string &message){++failures;failureText=message;loop.exit();});
    check(client.connect(mock.path),"schema2 current-span connect");
    check(client.enqueue({QueryCurrentSpanCache,7,integers({2})}),"enqueue schema2 current-span");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue KEY after schema2");
    run(loop);client.close();mock.wait();
    if (failures || replies!=1 || keyDone!=1)
        throw std::runtime_error("schema2 q26 result replies="+std::to_string(replies)+
                                 " keyDone="+std::to_string(keyDone)+
                                 " failures="+std::to_string(failures)+
                                 " error="+failureText);
}
void currentSpanCacheSchemaMismatchThenKeyTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        check(u32(q.data()+8)==QueryCurrentSpanCache&&u32(q.data()+20)==1,
              "schema1 q26 request for mismatch test");
        Bytes payload=integers({2});
        auto append=[&](const Bytes &b){payload.insert(payload.end(),b.begin(),b.end());};
        append(text({0x3042})); append(integers({0,1}));
        append(text({'s','p','a','n','-','o','n','l','y',':','0'}));
        append(text({'D'})); append(text({'B'})); append(integers({0,0,0}));
        writeBytes(fd,response(q,CurrentSpanCacheReply,payload));
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd);
        check(u32(q.data()+8)==Key,"ordinary KEY follows schema mismatch");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"unexpected request after schema mismatch");
    });
    fcitx::EventLoop loop; unsigned faults=0,cacheDone=0,keyDone=0,failures=0;
    AsyncClient client(loop,[&](const Request &q,const Reply &r) {
        if(q.type==QueryCurrentSpanCache&&r.type==Done)++cacheDone;
        if(q.type==Key&&r.type==Done){++keyDone;loop.exit();}
    },[&](const std::string &){++failures;loop.exit();});
    client.setOptionalFaultHandler([&](uint32_t type) {
        check(type==QueryCurrentSpanCache,"schema mismatch is q26-local");
        ++faults;
    });
    check(client.connect(mock.path),"schema mismatch connect");
    check(client.enqueue({QueryCurrentSpanCache,7,integers({1})}),"enqueue schema1 mismatch request");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue KEY after schema mismatch");
    run(loop);client.close();mock.wait();
    check(!failures&&faults==1&&cacheDone==1&&keyDone==1,
          "schema mismatch is rejected locally and ordinary KEY drains");
}
void quarantineNoticeIsCorrelatedAndBestEffortTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        check(u32(q.data()+8)==QueryCurrentSpanCache &&
              u32(q.data()+20)==2 && u32(q.data()+24)==1,
              "schema-2 quarantine-capable q26 request");
        writeBytes(fd,response(q,Error,integers({3})));
        writeBytes(fd,responseSession(q,InputQuarantined,91,integers({1,1})));
        // Invalid reason is notice-local: it must not discard the later
        // transaction boundary or tear down the connection.
        writeBytes(fd,response(q,InputQuarantined,integers({1,9})));
        writeBytes(fd,response(q,Done,integers({3})));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"unexpected request after notice transaction");
    });
    fcitx::EventLoop loop;
    unsigned notices=0,done=0,failures=0;
    AsyncClient client(loop,[&](const Request &q,const Reply &r) {
        if(q.type!=QueryCurrentSpanCache)return;
        if(r.type==InputQuarantined) {
            ++notices;
            check(r.session==91 && r.session!=q.session &&
                  r.noticeSchema==1 && r.noticeReason==1,
                  "notice is request-correlated while retaining its source session");
        }
        if(r.type==Done){++done;loop.exit();}
    },[&](const std::string &){++failures;loop.exit();});
    check(client.connect(mock.path),"quarantine notice connect");
    check(client.enqueue({QueryCurrentSpanCache,7,integers({2,1})}),"enqueue schema2 q26");
    run(loop);client.close();mock.wait();
    if (failures||notices!=1||done!=1)
        std::cerr<<"quarantine notice counts failures="<<failures<<" notices="<<notices<<" done="<<done<<"\n";
    check(!failures&&notices==1&&done==1,
          "valid notice is delivered and malformed notice is discarded locally");
}
void schema2UnsupportedWorkerErrorIsLocalTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        check(u32(q.data()+8)==QueryCurrentSpanCache && u32(q.data()+20)==2 &&
              u32(q.data()+24)==1,
              "schema-2 capability request");
        writeBytes(fd,response(q,Error,integers({1})));
        writeBytes(fd,response(q,Done,integers({1})));
        q=readFrame(fd);
        check(u32(q.data()+8)==Key,"old worker rejection must drain before next KEY");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"unexpected request after localized rejection");
    });
    fcitx::EventLoop loop;unsigned errors=0,keyDone=0,failures=0;
    AsyncClient client(loop,[&](const Request &q,const Reply &r) {
        if(q.type==QueryCurrentSpanCache&&r.type==Error) {
            ++errors;check(r.code==1,"old worker rejects unsupported schema as E_REQUEST");
        }
        if(q.type==Key&&r.type==Done){++keyDone;loop.exit();}
    },[&](const std::string &){++failures;loop.exit();});
    check(client.connect(mock.path),"schema-2 compatibility connect");
    check(client.enqueue({QueryCurrentSpanCache,7,integers({2,1})}),"enqueue schema2 capability");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue ordinary key");
    run(loop);client.close();mock.wait();
    check(!failures&&errors==1&&keyDone==1,
          "unsupported schema-2 q26 must not poison ordinary input transaction");
}
void escapeQuarantineNoticeIsBestEffortTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        check(u32(q.data()+8)==Key && u32(q.data()+20)==27 &&
              u32(q.data()+24)==0xff1b && u32(q.data()+28)==0,
              "Escape uses IIIMF keyCode/keyChar/modifier wire triple");
        writeBytes(fd,response(q,InputQuarantined,integers({1,2})));
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd);
        check(u32(q.data()+8)==Key,"ordinary key after Escape notice");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"unexpected request after Escape test");
    });
    fcitx::EventLoop loop;unsigned notices=0,done=0,failures=0;
    AsyncClient client(loop,[&](const Request &q,const Reply &r) {
        if(q.type==Key && r.type==InputQuarantined) {
            ++notices;
            check(q.payload==integers({27,0xff1b,0}) && r.noticeReason==2,
                  "reason-2 notice is accepted only for actual Escape triple");
        }
        if(q.type==Key && r.type==Done && ++done==2)loop.exit();
    },[&](const std::string &){++failures;loop.exit();});
    check(client.connect(mock.path),"Escape notice connect");
    check(client.enqueue({Key,7,integers({27,0xff1b,0})}),"enqueue actual Escape");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue following ordinary key");
    run(loop);client.close();mock.wait();
    check(!failures&&notices==1&&done==2,
          "Escape recovery notice preserves DONE and following KEY");
}
void spanLinkQuarantineNoticeIsDeliveredTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        check(u32(q.data()+8)==QueryCurrentSpanCache &&
              u32(q.data()+20)==2 && u32(q.data()+24)==1,
              "q26 explicitly negotiates quarantine notice capability");
        Bytes payload=integers({2});
        auto append=[&](const Bytes &b){payload.insert(payload.end(),b.begin(),b.end());};
        append(text({0x3042})); append(integers({0,1}));
        append(text({'s','p','a','n','-','o','n','l','y',':','0'}));
        append(text({'D'})); append(text({'B'})); append(integers({0,0,0}));
        writeBytes(fd,response(q,CurrentSpanCacheReply,payload));
        writeBytes(fd,response(q,Done,integers({0})));
        const auto q26Id=u32(q.data()+12);

        q=readFrame(fd);
        check(u32(q.data()+8)==QuerySpanLink,"q27 follows successful q26 on same client");
        check(u32(q.data()+20)==1 && u32(q.data()+24)==q26Id,
              "q27 carries original q26 request id");
        writeBytes(fd,response(q,InputQuarantined,integers({1,1})));
        writeBytes(fd,response(q,Error,integers({3})));
        writeBytes(fd,response(q,Done,integers({3})));
        q=readFrame(fd);
        check(u32(q.data()+8)==Key && u32(q.data()+20)==27 &&
              u32(q.data()+24)==0xff1b && u32(q.data()+28)==0,
              "manual Escape is the next key after q27 quarantine");
        writeBytes(fd,response(q,InputQuarantined,integers({1,2})));
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd);
        check(u32(q.data()+8)==Key && u32(q.data()+20)==65,
              "ordinary input remains schedulable after manual Escape");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"unexpected request after q27 quarantine");
    });
    fcitx::EventLoop loop; unsigned notices=0, recoveries=0, errors=0, done=0, keyDone=0, failures=0;
    AsyncClient client(loop,[&](const Request &q,const Reply &r) {
        if(q.type==QuerySpanLink&&r.type==InputQuarantined) {
            ++notices;
            check(r.session==q.session&&r.noticeSchema==1&&r.noticeReason==1,
                  "q27 quarantine notice reaches FE with its session and reason");
        }
        if(q.type==Key&&r.type==InputQuarantined) {
            ++recoveries;
            check(q.payload==integers({27,0xff1b,0})&&r.noticeReason==2,
                  "only manually requested Escape carries recovery confirmation");
        }
        if(q.type==QuerySpanLink&&r.type==Error) ++errors;
        if(q.type==QuerySpanLink&&r.type==Done) ++done;
        if(q.type==Key&&r.type==Done&&++keyDone==2) loop.exit();
    },[&](const std::string &){++failures;loop.exit();});
    check(client.connect(mock.path),"q27 quarantine notice connect");
    check(client.enqueue({QueryCurrentSpanCache,7,integers({2,1})}),"enqueue capable q26");
    Bytes link=integers({1,1,0,1});
    link.push_back(0x30); link.push_back(0x42);
    check(client.enqueue({QuerySpanLink,7,std::move(link)}),"enqueue q27");
    check(client.enqueue({Key,7,integers({27,0xff1b,0})}),"enqueue manual Escape after q27");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue ordinary key after manual Escape");
    run(loop); client.close(); mock.wait();
    check(!failures&&notices==1&&recoveries==1&&errors==1&&done==1&&keyDone==2,
          "q27 isolation, manual Escape recovery, and later ordinary input stay correlated");
}
void currentSpanQuarantineCapabilityTest() {
    // Legacy requests remain representable, while the new opt-in must be the
    // exact schema-2/flags-1 shape and authorize notices for q22/q27.
    check(!encode({QueryCurrentSpan,7,integers({1})},1).empty(),
          "legacy q22 schema-1 request remains encodable");
    check(!encode({QueryCurrentSpan,7,integers({2,1})},2).empty(),
          "q22 schema-2 notice opt-in request is encodable");
    bool rejected=false;
    try { (void)encode({QueryCurrentSpan,7,integers({2,2})},3); }
    catch (...) { rejected=true; }
    check(rejected,"q22 rejects unknown capability bits");
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        check(u32(q.data()+8)==QueryCurrentSpan && u32(q.data()+20)==2 &&
              u32(q.data()+24)==1,"q22 explicitly opts into quarantine notices");
        writeBytes(fd,response(q,InputQuarantined,integers({1,1})));
        writeBytes(fd,response(q,Error,integers({3})));
        writeBytes(fd,response(q,Done,integers({3})));
        q=readFrame(fd);
        check(u32(q.data()+8)==QuerySpanLink,"q27 follows q22 opt-in");
        writeBytes(fd,response(q,InputQuarantined,integers({1,1})));
        writeBytes(fd,response(q,Error,integers({3})));
        writeBytes(fd,response(q,Done,integers({3})));
        q=readFrame(fd);
        check(u32(q.data()+8)==Key,"ordinary input remains schedulable after q22/q27 quarantine");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"unexpected request after q22 notice test");
    });
    fcitx::EventLoop loop; unsigned notices=0, done=0, keys=0, failures=0;
    AsyncClient client(loop,[&](const Request &q,const Reply &r) {
        if ((q.type==QueryCurrentSpan || q.type==QuerySpanLink) && r.type==InputQuarantined) {
            ++notices;
            check(r.session==q.session && r.noticeSchema==1 && r.noticeReason==1,
                  "q22/q27 notice is correlated to the opted-in session");
        }
        if(q.type==QueryCurrentSpan && r.type==Done)++done;
        if(q.type==QuerySpanLink && r.type==Done)++done;
        if(q.type==Key && r.type==Done && ++keys==1)loop.exit();
    },[&](const std::string &){++failures;loop.exit();});
    check(client.connect(mock.path),"q22 capability connect");
    check(client.enqueue({QueryCurrentSpan,7,integers({2,1})}),"enqueue q22 capability");
    Bytes link=integers({1,1,0,1});link.push_back(0x30);link.push_back(0x42);
    check(client.enqueue({QuerySpanLink,7,std::move(link)}),"enqueue q27");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue following key");
    run(loop);client.close();mock.wait();
    check(!failures&&notices==2&&done==2&&keys==1,
          "q22 opt-in authorizes notices across q27 and preserves later input");
}
void currentSpanSchema2UnsupportedWorkerIsLocalTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        check(u32(q.data()+8)==QueryCurrentSpan && u32(q.data()+20)==2 &&
              u32(q.data()+24)==1,"new q22 capability request reaches worker");
        writeBytes(fd,response(q,Error,integers({1})));
        writeBytes(fd,response(q,Done,integers({1})));
        q=readFrame(fd);
        check(u32(q.data()+8)==Key,"q22 E_REQUEST drains before ordinary input");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"unexpected request after old q22 worker test");
    });
    fcitx::EventLoop loop; unsigned errors=0, keys=0, failures=0;
    AsyncClient client(loop,[&](const Request &q,const Reply &r) {
        if(q.type==QueryCurrentSpan&&r.type==Error) {
            ++errors;check(r.code==1,"old worker rejects q22 opt-in as E_REQUEST");
        }
        if(q.type==Key&&r.type==Done&&++keys==1)loop.exit();
    },[&](const std::string &){++failures;loop.exit();});
    check(client.connect(mock.path),"old q22 worker connect");
    check(client.enqueue({QueryCurrentSpan,7,integers({2,1})}),"enqueue q22 capability");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue ordinary key after q22 rejection");
    run(loop);client.close();mock.wait();
    check(!failures&&errors==1&&keys==1,
          "old q22 worker rejection stays detail-local and ordinary input continues");
}
void quarantineCapabilityIsClearedOnSessionDestroyTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);
        check(u32(q.data()+8)==QueryCurrentSpanCache&&u32(q.data()+20)==2&&
              u32(q.data()+24)==1,"session first explicitly opts in to q26 notice");
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd);
        check(u32(q.data()+8)==Destroy,"old session is destroyed before its numeric ID is reused");
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd);
        check(u32(q.data()+8)==Create,"same numeric session ID is recreated");
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd);
        check(u32(q.data()+8)==QuerySpanLink,"new session attempts q27 without renegotiating q26");
        writeBytes(fd,response(q,InputQuarantined,integers({1,1})));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"unnegotiated q27 notice must abort the connection");
    });
    fcitx::EventLoop loop; unsigned failures=0, notices=0;
    AsyncClient client(loop,[&](const Request &,const Reply &r) {
        if(r.type==InputQuarantined) ++notices;
    },[&](const std::string &){++failures;loop.exit();});
    check(client.connect(mock.path),"capability lifecycle connect");
    check(client.enqueue({QueryCurrentSpanCache,7,integers({2,1})}),"initial q26 opt-in");
    check(client.enqueue({Destroy,7,{}}),"destroy old session");
    check(client.enqueue({Create,7,{}}),"reuse session ID");
    Bytes link=integers({1,1,0,1}); link.push_back(0x30); link.push_back(0x42);
    check(client.enqueue({QuerySpanLink,7,std::move(link)}),
          "q27 after reuse requires a fresh q26 opt-in");
    run(loop);client.close();mock.wait();
    check(failures==1&&notices==0,
          "destroyed session capability does not authorize a notice in a reused session");
}
void malformedCorrectionMustNotSwallowInputRepliesTest() {
    for (uint32_t wireType : {static_cast<uint32_t>(Commit),
                              static_cast<uint32_t>(Forward),999u}) {
        Mock mock([wireType](int fd) {
            auto q=readFrame(fd);check(u32(q.data()+8)==QueryCurrentSpanCache,"current-span request before non-optional reply");
            writeBytes(fd,response(q,wireType,integers({1})));
            uint8_t probe;check(recv(fd,&probe,1,0)==0,"KEY must not follow malformed required/unknown reply");
        });
        fcitx::EventLoop loop;unsigned failures=0,faults=0,keyDone=0;
        AsyncClient client(loop,[&](const Request &q,const Reply &r){if(q.type==Key&&r.type==Done)++keyDone;},
            [&](const std::string &){++failures;loop.exit();});
        client.setOptionalFaultHandler([&](uint32_t){++faults;});
        check(client.connect(mock.path),"non-optional cache reply connect");
        check(client.enqueue({QueryCurrentSpanCache,7,integers({1})}),"enqueue current-span query");
        check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue following KEY");
        run(loop);mock.wait();
        check(failures==1&&faults==0&&keyDone==0&&!client.alive(),
              "malformed COMMIT/FORWARD/unknown reply must not be localized as optional");
    }
}
void currentSpanCacheTypeMismatchMustFailTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);check(u32(q.data()+8)==Key,"ordinary KEY request");
        Bytes payload=integers({1});
        auto title=text({0x3042});
        payload.insert(payload.end(),title.begin(),title.end());
        auto count=integers({0});payload.insert(payload.end(),count.begin(),count.end());
        writeBytes(fd,response(q,CurrentSpanCacheReply,payload));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"mismatched cache reply must close connection");
    });
    fcitx::EventLoop loop;unsigned failures=0,faults=0;
    AsyncClient client(loop,[](const Request &,const Reply &){},
        [&](const std::string &){++failures;loop.exit();});
    client.setOptionalFaultHandler([&](uint32_t){++faults;});
    check(client.connect(mock.path),"mismatched cache type connect");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue ordinary KEY");
    run(loop);mock.wait();
    check(failures==1&&faults==0&&!client.alive(),
          "valid CURRENT_SPAN_CACHE_REPLY for KEY must remain a fatal type mismatch");
}
void malformedCurrentSpanDoneMustRemainFatalTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd);check(u32(q.data()+8)==QueryCurrentSpanCache,"current-span cache request");
        auto malformed=response(q,Done,integers({0}));
        malformed[23]=6;
        writeBytes(fd,malformed);
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"KEY must not follow malformed transaction terminator");
    });
    fcitx::EventLoop loop;unsigned failures=0,faults=0;
    AsyncClient client(loop,[](const Request &,const Reply &){},
        [&](const std::string &){++failures;loop.exit();});
    client.setOptionalFaultHandler([&](uint32_t){++faults;});
    check(client.connect(mock.path),"malformed current-span DONE connect");
    check(client.enqueue({QueryCurrentSpanCache,7,integers({1})}),"enqueue current-span cache");
    check(client.enqueue({Key,7,integers({65,97,0})}),"enqueue KEY after malformed DONE");
    run(loop);mock.wait();
    check(failures==1&&faults==0&&!client.alive(),
          "malformed DONE is a required transaction boundary, not optional cache data");
}
void queueTest() {
    Mock mock([](int fd) { uint8_t b; while (recv(fd,&b,1,0)>0) {} });
    fcitx::EventLoop loop; unsigned failures=0;
    AsyncClient client(loop,[](const Request &,const Reply &) {},[&](const std::string &) { ++failures; });
    check(client.connect(mock.path),"connect");
    for (int i=0;i<258;++i) client.enqueue({State,1,{}});
    check(!client.alive() && failures==1,"queue must be bounded"); mock.wait();
    std::cout << "PASS bounded queue\n";
}
void lifecycleQueueReservationTest() {
    Mock mock([](int fd) {
        for (unsigned i=0;i<259;++i) {
            auto q=readFrame(fd);
            const auto type=u32(q.data()+8);
            if (i<257) check(type==State,"lifecycle controls must remain behind accepted ordinary FIFO work");
            if (i==257) check(type==Focus,"reserved lifecycle batch first item");
            if (i==258) check(type==State,"reserved lifecycle batch second item");
            writeBytes(fd,response(q,Done,integers({0})));
        }
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"unexpected request after lifecycle reservation drain");
    });
    fcitx::EventLoop loop; unsigned done=0; bool failed=false;
    AsyncClient client(loop,[&](const Request &,const Reply &r) {
        if (r.type==Done && ++done==259) loop.exit();
    },[&](const std::string &) { failed=true; loop.exit(); });
    check(client.connect(mock.path),"lifecycle queue connect");
    for (unsigned i=0;i<257;++i)
        check(client.enqueue({State,1,{}}),"ordinary queue remains within its own limit");
    check(!client.hasQueueCapacity(),"ordinary queue reached its 256 pending-work limit");
    check(client.enqueueLifecycleBatch({{Focus,1,integers({1})},{State,1,{}}}),
          "lifecycle batch reserves atomically beyond ordinary queue capacity");
    run(loop); client.close(); mock.wait();
    check(!failed && done==259,"reserved lifecycle batch drains in FIFO order");
    std::cout << "PASS bounded FIFO lifecycle reservation beyond full ordinary queue\n";
}
void lifecycleQueueReservationOverflowTest() {
    Mock mock([](int fd) {
        uint8_t byte;
        while (recv(fd,&byte,1,0)>0) {}
    });
    fcitx::EventLoop loop; unsigned failures=0;
    AsyncClient client(loop,[](const Request &,const Reply &) {},
        [&](const std::string &) { ++failures; loop.exit(); });
    check(client.connect(mock.path),"lifecycle overflow connect");
    check(client.enqueue({State,1,{}}),"ordinary in-flight request is accepted");
    for (unsigned i=0;i<8;++i)
        check(client.enqueueLifecycleBatch({{Focus,1,integers({1})}}),
              "eight queued lifecycle controls fit the reservation budget");
    check(!client.enqueueLifecycleBatch({{Destroy,1,{}}}),
          "ninth lifecycle control must fail closed instead of silently waiting");
    check(!client.alive() && !client.busy() && failures==1,
          "reservation overflow closes and clears all queued work");
    mock.wait();
    std::cout << "PASS lifecycle reservation overflow fails closed and clears accounting\n";
}
void lifecycleDecisionReentryOrderTest() {
    Mock mock([](int fd) {
        const std::vector<uint32_t> expected={State,State,Key,Focus,State};
        for (auto type:expected) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==type,
                  "re-entrant decision followups stay immediately after decision and before lifecycle tail");
            writeBytes(fd,response(q,Done,integers({0})));
        }
        uint8_t extra;check(recv(fd,&extra,1,0)==0,"unexpected request after re-entrant lifecycle batch");
    });
    fcitx::EventLoop loop;unsigned done=0;bool failed=false;
    AsyncClient client(loop,[&](const Request &,const Reply &r) {
        if (r.type==Done && ++done==5) loop.exit();
    },[&](const std::string &) { failed=true;loop.exit(); });
    check(client.connect(mock.path),"decision re-entry connect");
    check(client.enqueue({State,1,{}}),"initial request accepted");
    check(client.enqueueDecision([&]() -> std::optional<Request> {
        check(client.enqueueLifecycleBatch({{Focus,1,integers({1})},{State,1,{}}}),
              "decision can append a lifecycle batch");
        check(client.enqueue({Key,1,integers({65,97,0})}),
              "ordinary re-entrant followup is accepted");
        return Request{State,1,{}};
    }),"ordered decision accepted");
    run(loop);client.close();mock.wait();
    check(!failed&&done==5,"decision re-entry sequence completed");
    std::cout << "PASS decision re-entry ordering around lifecycle FIFO tail\n";
}
class TestContext : public fcitx::InputContext {
public:
    std::vector<std::string> commits;
    std::vector<fcitx::Key> forwards;
    std::vector<bool> releases;
    std::vector<int> forwardTimes;
    std::vector<std::string> deliveryOrder;
    bool destroying=false;
    unsigned *destroyUpdates=nullptr;
    explicit TestContext(fcitx::InputContextManager &manager, bool clientPreedit=true) : InputContext(manager,"atok-headless-test") {
        if (clientPreedit) setCapabilityFlags(fcitx::CapabilityFlag::Preedit);
        created();
    }
    ~TestContext() override { if (!destroying) destroyForTest(); }
    void destroyForTest() { destroying=true; destroy(); }
    const char *frontend() const override { return "atok-test"; }
    void commitStringImpl(const std::string &value) override {
        commits.push_back(value); deliveryOrder.push_back("commit:"+value);
    }
    void deleteSurroundingTextImpl(int,unsigned) override {}
    void forwardKeyImpl(const fcitx::ForwardKeyEvent &event) override {
        forwards.push_back(event.rawKey()); releases.push_back(event.isRelease());
        forwardTimes.push_back(event.time());
        deliveryOrder.push_back(event.isRelease() ? "release" : "press");
    }
    void updatePreeditImpl() override { if (destroying && destroyUpdates) ++*destroyUpdates; }
};
void engineLifecycleQueuePressureTest(const std::string &mode) {
    Mock mock([mode](int fd) {
        // Hold CREATE open while the frontend fills its ordinary queue and
        // requests the lifecycle transition.
        auto first=readFrame(fd);
        check(u32(first.data()+8)==Create,"pressure fixture starts with CREATE");
        usleep(100000);
        writeBytes(fd,response(first,Snapshot,integers({1,0,0,0,0,0,0,0,0,0})));
        writeBytes(fd,response(first,Done,integers({0})));
        std::vector<uint32_t> types{Create};
        for (;;) {
            uint8_t probe=0;
            auto peek=recv(fd,&probe,1,MSG_PEEK);
            if (peek==0) break;
            check(peek>0,"lifecycle pressure fixture peek");
            Bytes q;
            try {
                q=readFrame(fd);
            } catch (const std::exception &) {
                const bool seen=mode=="reset"
                    ? types.size()>=259 && types[257]==Focus && types[258]==State
                    : types.size()>=258 &&
                        types[257]==(mode=="deactivate" ? Focus : Destroy);
                if (seen) break;
                throw;
            }
            const auto type=u32(q.data()+8);
            types.push_back(type);
            if (type==Destroy) {
                writeBytes(fd,response(q,Done,integers({0})));
                break;
            }
            if (type==Create || type==Focus || type==State) {
                writeBytes(fd,response(q,Snapshot,integers({1,0,0,0,0,0,0,0,0,0})));
                writeBytes(fd,response(q,Done,integers({0})));
            } else {
                // Optional settings/candidate-key reads must not prevent the
                // ordinary input/lifecycle FIFO from draining.
                writeBytes(fd,response(q,Error,integers({1})));
                writeBytes(fd,response(q,Done,integers({1})));
            }
        }
        check(types.size()>=(mode=="reset" ? 259u : 258u),
              "lifecycle pressure request observed");
        if (mode=="reset") {
            check(types[257]==Focus && types[258]==State,
                  "reset Focus+State batch must be atomic and FIFO tail");
        } else if (mode=="deactivate") {
            check(types[257]==Focus,"deactivate Focus=0 must be FIFO tail");
        } else {
            check(types[257]==Destroy,"destroy must be FIFO tail");
        }
        uint8_t extra;
        while (recv(fd,&extra,1,0)>0) {}
    },20);
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-lifecycle-pressure",arg1[]="--disable=all";
        char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        Engine engine(&instance); fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,in);
        check(EngineQuarantineTestAccess::fillClientQueueToLimitForTest(engine),
              "engine queue is filled to its ordinary 256-work limit");
        if (mode=="reset") {
            fcitx::InputContextEvent reset(&ic,fcitx::EventType::InputContextReset);
            engine.reset(entry,reset);
        } else if (mode=="deactivate") {
            ic.focusOut();
            fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
            engine.deactivate(entry,out);
        } else {
            ic.destroyForTest();
        }
        auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,
            fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *source,uint64_t) {
                if (!EngineQuarantineTestAccess::clientAliveForLifecycleTest(engine)) {
                    instance.eventLoop().exit(); return true;
                }
                if (!EngineQuarantineTestAccess::clientBusyForLifecycleTest(engine) &&
                    (mode!="reset" ||
                     !EngineQuarantineTestAccess::resetCheckingForLifecycleTest(engine))) {
                    instance.eventLoop().exit(); return true;
                }
                source->setNextInterval(5000); source->setOneShot(); return true;
            });
        run(instance.eventLoop(),10000000);
        check(EngineQuarantineTestAccess::clientAliveForLifecycleTest(engine),
              "lifecycle pressure transport remains alive through queue drain");
    }
    mock.wait();
    std::cout << "PASS Engine " << mode << " lifecycle request at full ordinary queue\n";
}
void writeReadbackCharacterReply(int fd,const Bytes &q) {
    const auto section=text({0x5165,0x529b,0x30fb,0x5909,0x63db});
    const auto key=text({0x5165,0x529b,0x6587,0x5b57,0x7a2e});
    Bytes aux=integers({4,7,3,7,3,0x04300003,u32(q.data()+44),1,0,1});
    for(const auto &part:{section,key,text({0x3072,0x3089,0x304c,0x306a})})
        aux.insert(aux.end(),part.begin(),part.end());
    writeBytes(fd,response(q,AuxReply,aux));
}
bool payloadHasText(const Bytes &payload,std::initializer_list<uint16_t> units) {
    Bytes needle{uint8_t(units.size()>>8),uint8_t(units.size())};
    for (uint16_t unit : units) { needle.push_back(uint8_t(unit>>8)); needle.push_back(uint8_t(unit)); }
    return std::search(payload.begin(),payload.end(),needle.begin(),needle.end())!=payload.end();
}
void serveReadbackPressure(int fd,const std::vector<std::string> &expected,
                           const std::string &signalPath) {
    std::vector<std::string> events;
    for (;;) {
        uint8_t probe=0;
        auto n=recv(fd,&probe,1,MSG_PEEK);
        if (n<0) {
            if (errno==EINTR) continue;
            check(false,"readback pressure peek");
        }
        if (!n) break;
        auto q=readFrame(fd);
        const auto type=u32(q.data()+8);
        if (type==Create) {
            events.push_back("create");
            writeBytes(fd,response(q,Done,integers({0})));
        } else if (type==Focus) {
            events.push_back("focus");
            writeBytes(fd,response(q,Done,integers({0})));
        } else if (type==State) {
            writeBytes(fd,response(q,Done,integers({0})));
        } else if (type==Key) {
            events.push_back("key");
            writeBytes(fd,response(q,Done,integers({0})));
        } else if (type==Destroy) {
            events.push_back("destroy");
            writeBytes(fd,response(q,Done,integers({0})));
            // Keep the mock endpoint open until the Engine closes its client;
            // otherwise the test races a clean teardown against EOF failure.
            continue;
        } else if (type==AuxGet) {
            const bool readProperty=u32(q.data()+40)==0x04200003;
            const bool mode=readProperty &&
                payloadHasText(q,{0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9});
            const bool character=readProperty &&
                payloadHasText(q,{0x5165,0x529b,0x6587,0x5b57,0x7a2e});
            if (mode) {
                events.push_back("mode");
                if (!signalPath.empty()) {
                    { std::ofstream marker(signalPath+".mode"); marker.put('1'); }
                    for (unsigned wait=0;wait<800;++wait) {
                        if (access((signalPath+".ready").c_str(),F_OK)==0) break;
                        usleep(5000);
                    }
                }
                writeBytes(fd,inputModeReply(q,false));
            } else if (character) {
                events.push_back("character");
                writeReadbackCharacterReply(fd,q);
            } else {
                writeBytes(fd,response(q,Error,integers({1})));
            }
            writeBytes(fd,response(q,Done,integers({0})));
        } else {
            writeBytes(fd,response(q,Error,integers({1})));
            writeBytes(fd,response(q,Done,integers({0})));
        }
    }
    if (events!=expected) {
        std::cerr << "readback pressure events:";
        for (const auto &event : events) std::cerr << ' ' << event;
        std::cerr << "\nexpected:";
        for (const auto &event : expected) std::cerr << ' ' << event;
        std::cerr << '\n';
        check(false,"readback pressure request order");
    }
}
void engineReadbackQueuePressureTest(const std::string &mode) {
    std::vector<std::string> expected;
    auto add=[&](std::initializer_list<const char *> items) {
        for (const char *item : items) expected.push_back(item);
    };
    const std::string signalPath="/tmp/opencode/readback-pressure-"+std::to_string(getpid());
    bool syncModeReply=false;
    if (mode=="reactivate-character") {
        // The ordinary re-activation keeps the verified mode but drops the
        // character type; its existing priority slot puts that readback ahead
        // of the already-accepted FIFO, then both Focus controls follow.
        add({"create","focus","mode","character","character","focus","focus",
             "key","destroy"});
    } else if (mode=="reactivate-mode-cycles") {
        // Two bounded readback reservations cover the first two full-queue
        // transitions. The third is deferred, then resumes after the FIFO
        // drains, ahead of the next input key.
        add({"create","focus","mode","character",
             "focus","focus","mode",
             "focus","focus","mode",
             "focus","focus","mode","character","key","destroy"});
    } else if (mode=="mode-reply-character") {
        syncModeReply=true;
        add({"create","focus","mode","character","key","destroy"});
    } else if (mode=="save") {
        add({"create","focus","mode","character","mode","character","key","destroy"});
    } else {
        check(false,("unknown readback pressure mode: "+mode).c_str());
    }
    unlink((signalPath+".mode").c_str()); unlink((signalPath+".ready").c_str());
    Mock mock([expected,signalPath,syncModeReply](int fd) {
        serveReadbackPressure(fd,expected,syncModeReply ? signalPath : std::string{});
    },20);
    for (const char *key : {"ATOK_AUX_SOCKET","ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE",
                            "ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY",
                            "ATOK_FCITX_ENABLE_NATIVE","ATOKX3_NATIVE_WORKER",
                            "ATOKX3_LE_MODULE","ATOK_FCITX_DETAIL_HELPER"})
        unsetenv(key);
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    {
        char arg0[]="atok-readback-pressure",arg1[]="--disable=all";
        char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        Engine engine(&instance); fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        auto sendKey=[&] {
            fcitx::KeyEvent event(&ic,fcitx::Key(FcitxKey_a,fcitx::KeyStates(),38));
            engine.keyEvent(entry,event);
            check(event.accepted(),"post-readback input key is accepted");
        };
        unsigned stage=0;
        bool pressureApplied=false;
        auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,
            fcitx::now(CLOCK_MONOTONIC)+5000,0,[&](fcitx::EventSourceTime *source,uint64_t) {
                if (stage<3 && !EngineQuarantineTestAccess::clientAliveForTest(engine)) {
                    check(false,"readback queue pressure must not abort the input session");
                }
                if (mode=="reactivate-character" || mode=="reactivate-mode-cycles") {
                    if (stage==0) {
                        if (!engine.busy() &&
                            EngineQuarantineTestAccess::modeKnown(engine) &&
                            EngineQuarantineTestAccess::characterTypeKnown(engine)) {
                            if (mode=="reactivate-mode-cycles")
                                EngineQuarantineTestAccess::invalidateModeReadbackForTest(engine);
                            check(EngineQuarantineTestAccess::fillClientQueueToLimitForTest(engine),
                                  "readback fixture fills the ordinary queue");
                            const unsigned cycles=mode=="reactivate-mode-cycles" ? 3u : 1u;
                            for (unsigned cycle=0;cycle<cycles;++cycle) {
                                ic.focusOut();
                                fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                                engine.deactivate(entry,out);
                                ic.focusIn();
                                fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn);
                                engine.activate(entry,in);
                                check(EngineQuarantineTestAccess::clientAliveForTest(engine),
                                      "re-activation readback must keep the transport");
                            }
                            if (mode=="reactivate-mode-cycles") {
                                check(EngineQuarantineTestAccess::readbackReservationCount(engine)==
                                      AsyncClient::ReadbackReservationLimit,
                                      "readback reservations stop at their fixed bound");
                                check(EngineQuarantineTestAccess::modeQueryDeferred(engine),
                                      "readback beyond the reservation bound is deferred");
                            } else {
                                check(EngineQuarantineTestAccess::readbackReservationCount(engine)==1,
                                      "character readback uses its bounded reservation");
                            }
                            stage=1;
                        }
                    } else if (stage==1) {
                        if (!engine.busy()) {
                            check(EngineQuarantineTestAccess::modeKnown(engine) &&
                                  EngineQuarantineTestAccess::characterTypeKnown(engine),
                                  "deferred readback completes after the FIFO drains");
                            check(!EngineQuarantineTestAccess::modeQueryDeferred(engine) &&
                                  !EngineQuarantineTestAccess::characterQueryDeferred(engine),
                                  "deferred readback state clears when it resumes");
                            check(EngineQuarantineTestAccess::readbackReservationCount(engine)==0,
                                  "readback reservations retire when sent");
                            sendKey(); stage=2;
                        }
                    } else if (stage==2 && !engine.busy()) {
                        ic.destroyForTest(); stage=3;
                    } else if (stage==3) {
                        instance.eventLoop().exit(); return false;
                    }
                } else if (mode=="mode-reply-character") {
                    if (stage==0) {
                        if (!pressureApplied &&
                            access((signalPath+".mode").c_str(),F_OK)==0) {
                            check(EngineQuarantineTestAccess::fillClientQueueToLimitForTest(engine),
                                  "mode-reply fixture keeps the ordinary queue full");
                            { std::ofstream marker(signalPath+".ready"); marker.put('1'); }
                            pressureApplied=true;
                        } else if (pressureApplied && !engine.busy() &&
                                   EngineQuarantineTestAccess::modeKnown(engine) &&
                                   EngineQuarantineTestAccess::characterTypeKnown(engine)) {
                            stage=1;
                        }
                    } else if (stage==1 && !engine.busy()) {
                        sendKey(); stage=2;
                    } else if (stage==2 && !engine.busy()) {
                        ic.destroyForTest(); stage=3;
                    } else if (stage==3) {
                        instance.eventLoop().exit(); return false;
                    }
                } else if (mode=="save") {
                    if (stage==0) {
                        if (!engine.busy() &&
                            EngineQuarantineTestAccess::modeKnown(engine) &&
                            EngineQuarantineTestAccess::characterTypeKnown(engine) &&
                            !pressureApplied) {
                            check(EngineQuarantineTestAccess::fillClientQueueToLimitForTest(engine),
                                  "save fixture fills the ordinary queue");
                            EngineQuarantineTestAccess::propertySaveCompletedForTest(engine,true);
                            check(EngineQuarantineTestAccess::clientAliveForTest(engine),
                                  "post-save readback must not abort a full queue");
                            pressureApplied=true;
                            stage=1;
                        }
                    } else if (stage==1) {
                        if (!engine.busy()) {
                            check(EngineQuarantineTestAccess::modeKnown(engine) &&
                                  EngineQuarantineTestAccess::characterTypeKnown(engine),
                                  "post-save readback resumes after the FIFO drains");
                            sendKey(); stage=2;
                        }
                    } else if (stage==2 && !engine.busy()) {
                        ic.destroyForTest(); stage=3;
                    } else if (stage==3) {
                        instance.eventLoop().exit(); return false;
                    }
                }
                source->setNextInterval(5000); source->setOneShot(); return true;
            });
        run(instance.eventLoop(),15000000);
        check(stage==3,"readback queue pressure fixture completed");
    }
    unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    unlink((signalPath+".mode").c_str()); unlink((signalPath+".ready").c_str());
    mock.wait();
    std::cout << "PASS Engine " << mode << " readback at full ordinary queue\n";
}
void cancelQueuedAuxTest() {
    Mock mock([](int fd) {
        auto q=readFrame(fd); check(u32(q.data()+8)==Key,"input request remains first in shared queue");
        usleep(30000); writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd); check(u32(q.data()+8)==State,"ordinary input state survives AUX cancellation");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"cancelled AUX request must not reach worker");
    });
    fcitx::EventLoop loop; unsigned completed=0; bool failed=false;
    AsyncClient client(loop,[&](const Request &,const Reply &r) { if (r.type==Done && ++completed==2) loop.exit(); },
        [&](const std::string &) { failed=true; loop.exit(); });
    check(client.connect(mock.path),"connect queue cancellation mock");
    check(client.enqueue({Key,1,integers({65,97,0})}),"enqueue input key");
    Request aux{AuxGet,2,integers({0xff200006})}; aux.auxTag=991;
    check(client.enqueue(aux),"enqueue tagged AUX request");
    check(client.enqueue({State,1,{}}),"enqueue following input STATE");
    check(client.cancelQueuedAux(991),"queued AUX request cancellation");
    check(!client.cancelQueuedAux(991),"AUX cancellation is idempotent");
    run(loop); client.close(); mock.wait();
    check(!failed&&completed==2,"AUX queue cancellation preserves input transaction sequence");
    std::cout << "PASS queued AUX cancellation leaves input work ordered and intact\n";
}
void coreLifecycleTest() {
    char arg0[]="atok-lifecycle-test", arg1[]="--disable=all"; char *args[]={arg0,arg1};
    optind=0;
    fcitx::Instance instance(2,args); instance.initialize();
    TestContext ic(instance.inputContextManager());
    std::vector<std::string> events;
    auto resetWatcher=instance.watchEvent(fcitx::EventType::InputContextReset,
        fcitx::EventWatcherPhase::PreInputMethod,[&](fcitx::Event &) { events.push_back("reset"); });
    auto outWatcher=instance.watchEvent(fcitx::EventType::InputContextFocusOut,
        fcitx::EventWatcherPhase::PreInputMethod,[&](fcitx::Event &) { events.push_back("out"); });
    ic.focusIn();
    ic.inputPanel().setClientPreedit(fcitx::Text("対照"));
    ic.focusOut();
    check(ic.commits==std::vector<std::string>({"対照"}),"core plain client preedit auto commit");
    ic.focusIn();
    fcitx::Text protectedText;
    protectedText.append("対象",fcitx::TextFormatFlag::DontCommit);
    check(protectedText.toStringForCommit().empty(),"DontCommit excludes entire run");
    ic.inputPanel().setClientPreedit(protectedText);
    ic.reset(); ic.focusOut(); ic.reset();
    check(ic.commits.size()==1,"DontCommit prevents core unfocus commit");
    check(events==std::vector<std::string>({"out","reset","out"}),
          "reset before unfocus delivered; unfocused reset ignored");
    ic.focusIn();
    ic.setCapabilityFlags(fcitx::CapabilityFlag::ClientUnfocusCommit);
    ic.inputPanel().setClientPreedit(fcitx::Text("対象")); ic.focusOut();
    check(ic.commits.size()==1,"ClientUnfocusCommit delegates commit to frontend");
    std::cout << "PASS core lifecycle: plain auto-commit / DontCommit / ClientUnfocusCommit / reset-focus ordering\n";
}
void emptyResetTest(int mode) {
    Mock mock([mode](int fd) {
        for (auto type : {Create,Focus,Focus,State}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"reset STATE request order");
            if (type==State && mode!=2) {
                auto snapshot=mode!=0 ? state() : integers({1,0,0,0,0,0,0,0,0,0});
                auto replies=response(q,Snapshot,snapshot);
                auto done=response(q,Done,integers({0}));
                replies.insert(replies.end(),done.begin(),done.end());
                writeBytes(fd,replies);
            } else {
                writeBytes(fd,response(q,Done,integers({0})));
            }
        }
        if (mode==9 || mode==10) {
            const unsigned attempts=mode==9 ? 2u : 3u;
            for (unsigned i=0;i<attempts;++i) {
                auto q=readFrame(fd);
                check(u32(q.data()+8)==Key && u32(q.data()+20)==27 &&
                      u32(q.data()+24)==0xff1b && u32(q.data()+28)==0,
                      "multi-stage reset must issue exact internal Escape");
                writeBytes(fd,response(q,Snapshot,i+1==attempts ?
                    integers({1,0,0,0,0,0,0,0,0,0}) : state()));
                writeBytes(fd,response(q,Done,integers({0})));
            }
        } else if (mode==5) {
            // A non-clearing Escape is retried, bounded at three attempts,
            // and only then does the reset give up.
            for (unsigned attempt=0;attempt<3;++attempt) {
                auto q=readFrame(fd);
                check(u32(q.data()+8)==Key && u32(q.data()+20)==27 &&
                      u32(q.data()+24)==0xff1b && u32(q.data()+28)==0,
                      "a non-clearing Escape must be retried up to three times");
                writeBytes(fd,response(q,Snapshot,state()));
                writeBytes(fd,response(q,Done,integers({0})));
            }
        } else if (mode!=0 && mode!=2) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Key && u32(q.data()+20)==27 &&
                  u32(q.data()+24)==0xff1b && u32(q.data()+28)==0,
                  "one exact internal Escape after STATE");
            Bytes replies;
            if (mode==8)
                replies=response(q,InputQuarantined,integers({1,2}));
            if (mode==3) replies=response(q,Forward,integers({27,0xff1b,0}));
            else if (mode==4) replies=response(q,Commit,text({0x3042}));
            auto snapshot=response(q,Snapshot,integers({1,0,0,0,0,0,0,0,0,0}));
            if (mode==7) snapshot=response(q,Snapshot,integers({0,0,0,0,0,0,0,0,0,0}));
            if (mode!=6) replies.insert(replies.end(),snapshot.begin(),snapshot.end());
            auto done=response(q,Done,integers({0})); replies.insert(replies.end(),done.begin(),done.end());
            writeBytes(fd,replies);
        }
        if (mode==0 || mode==1 || mode==8 || mode==9 || mode==10) {
            auto focus=readFrame(fd); check(u32(focus.data()+8)==Focus,"reset completion focus");
            writeBytes(fd,response(focus,Done,integers({0})));
            auto q=readFrame(fd);
            while (u32(q.data()+8)==AuxGet || u32(q.data()+8)==QueryPrediction) {
                writeBytes(fd,response(q,Error,integers({1})));
                writeBytes(fd,response(q,Done,integers({1})));
                q=readFrame(fd);
            }
            check(u32(q.data()+8)==Key,"input must continue after empty reset");
            writeBytes(fd,response(q,Snapshot,state()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        drainPredictionQueries(fd,"extra reset request");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-reset-test", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent event(&ic,fcitx::EventType::InputContextFocusIn); engine.activate(entry,event);
        int stage=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy()) {
                    if (stage==0) { engine.reset(entry,event); engine.reset(entry,event); stage=1; }
                    else if (stage==1) {
                        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,key);
                         check(key.accepted()==(mode==0 || mode==1 || mode==8 || mode==9 || mode==10),
                              "only confirmed empty reset retains connection");
                        stage=2;
                         if (mode!=0 && mode!=1 && mode!=8 && mode!=9 && mode!=10) {
                            check(ic.commits.empty() && ic.forwards.empty(),"internal output must never reach application");
                            instance.eventLoop().exit();
                        }
                    } else {
                        check(ic.inputPanel().clientPreedit().toString()=="あ😀","new composition after empty reset");
                        check(ic.commits.empty(),"reset must not synthesize commit");
                        instance.eventLoop().exit();
                    }
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    mock.wait();
    std::cout << "PASS reset STATE/internal Escape validation mode=" << mode << "\n";
}
Bytes candidateState(uint32_t start, bool visible);
void resetRaceTest(int mode) {
    Mock mock([mode](int fd) {
        auto done=[&](const Bytes &q) { writeBytes(fd,response(q,Done,integers({0}))); };
        for (auto type:std::vector<uint32_t>{Create,Focus,mode==8 ? State : mode==7 ? Lookup : Key}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"race initial request order");
            if (type==Key || type==Lookup || type==State) {
                usleep(70000);
                Bytes output;
                if (mode!=8) output=response(q,mode==1 ? Forward : Commit,
                    mode==1 ? integers({'A','a',0}) : text({'o','l','d'}));
                auto snapshot=response(q,Snapshot,state()); output.insert(output.end(),snapshot.begin(),snapshot.end());
                auto end=response(q,Done,integers({0})); output.insert(output.end(),end.begin(),end.end());
                writeBytes(fd,output);
            } else {
                if (mode==7 && type==Focus) writeBytes(fd,response(q,Snapshot,candidateState(0,true)));
                done(q);
            }
        }
        if (mode==5) {
            auto q=readFrame(fd); check(u32(q.data()+8)==Focus && u32(q.data()+20)==0,"prior unfocus is drained before reset"); done(q);
        }
        for (auto type:{Focus,State,Key,Focus,Key,Key}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"race barrier / deferred input order");
            if (type==State) writeBytes(fd,response(q,Snapshot,state()));
            if (type==Key) {
                auto code=u32(q.data()+20);
                if (code==27) writeBytes(fd,response(q,Snapshot,integers({1,0,0,0,0,0,0,0,0,0})));
                else if (code=='B') writeBytes(fd,response(q,Snapshot,state()));
                else {
                    check(code==10,"only new-focus keys are delivered after cancellation");
                    writeBytes(fd,response(q,Commit,text({'n','e','w'})));
                }
            }
            done(q);
        }
        drainPredictionQueries(fd,"unexpected extra cancellation or stale deferred input");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-reset-race", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn), out(&ic,fcitx::EventType::InputContextFocusOut);
        engine.activate(entry,in);
        auto key=[&](fcitx::KeySym sym,bool release=false) {
            fcitx::KeyEvent event(&ic,fcitx::Key(sym),release,123); engine.keyEvent(entry,event);
            check(event.accepted(),"race input must be accepted without shutdown");
        };
        bool started=false;
        auto beginRace=[&] {
            started=true;
            // CREATE/FOCUS are still pending in the key cases. Lookup needs a displayed page.
            if (mode==7) {
                auto list=ic.inputPanel().candidateList(); check(bool(list),"race lookup page");
                list->candidate(0).select(&ic);
            } else if (mode!=8) { key(FcitxKey_a); key(FcitxKey_a,true); }
            if (mode==5) { ic.focusOut(); engine.deactivate(entry,out); }
            engine.reset(entry,in); engine.reset(entry,in);
            if (mode==2) { key(FcitxKey_c); engine.reset(entry,in); } // Later reset invalidates buffered input.
            if (mode!=3) {
                if (mode!=5) { ic.focusOut(); engine.deactivate(entry,out); }
                ic.focusIn(); engine.activate(entry,in); // No wait for old KEY or cancellation.
            }
            if (mode==4) {
                key(FcitxKey_c); ic.focusOut(); engine.deactivate(entry,out);
                ic.focusIn(); engine.activate(entry,in);
            }
            key(FcitxKey_b); key(FcitxKey_Return);
            if (mode==6) { key(FcitxKey_b,true); key(FcitxKey_F1); }
        };
        if (mode!=7 && mode!=8) beginRace();
        bool sawIdle=false;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!started) {
                    if (mode==8) {
                        if (!engine.busy()) sawIdle=true;
                        else if (sawIdle) beginRace(); // Pending periodic heartbeat STATE, not our reset STATE.
                    } else if (!engine.busy()) beginRace();
                }
                if (mode!=6) check(ic.forwards.empty(),"old FORWARD / local release leaked into new focus");
                for (const auto &commit:ic.commits) check(commit=="new","old COMMIT leaked into new focus");
                if (started && !engine.busy()) {
                    check(ic.commits==std::vector<std::string>({"new"}),"new input commits exactly once after barrier");
                    if (mode==6) {
                        check(ic.forwards.size()==2 && ic.forwards[0].sym()==FcitxKey_b &&
                              ic.forwards[1].sym()==FcitxKey_F1 && ic.releases==std::vector<bool>({true,false}),
                              "new-focus release and unmapped key are preserved once");
                    }
                    instance.eventLoop().exit();
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop(),5000000);
    }
    mock.wait();
    std::cout << "PASS pending CREATE/KEY/LOOKUP/STATE reset / immediate refocus / deferred input / stale output mode=" << mode << '\n';
}
void resetQueueLimitTest() {
    Mock mock([](int fd) {
        uint8_t data[4096];
        while (recv(fd,data,sizeof(data),0)>0) {}
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-reset-limit", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn); engine.activate(entry,in); engine.reset(entry,in);
        for (int i=0;i<=256;++i) {
            fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,key);
            check(key.accepted()==(i<256),"reset input queue must be bounded and pass overflow through");
        }
        check(engine.busy(),"overflow must not kill the live connection");
        check(ic.commits.empty() && ic.forwards.empty(),"overflow must not synthesize output");
    }
    mock.wait(); std::cout << "PASS reset deferred input limit / no replay on overflow\n";
}
void ordinaryQueuePressureTest() {
    auto empty=[] { return integers({1,0,0,0,0,0,0,0,0,0}); };
    Mock mock([&](int fd) {
        std::vector<uint32_t> keyCodes;
        for (;;) {
            uint8_t peek=0;
            const auto available=recv(fd,&peek,1,MSG_PEEK);
            if (available==0) return;
            check(available>0,"ordinary queue pressure mock peek");
            auto q=readFrame(fd);
            const auto type=u32(q.data()+8);
            if (type==Destroy) {
                writeBytes(fd,response(q,Done,integers({0})));
                check(!keyCodes.empty() && keyCodes.front()=='A',
                      "deferred ordinary KEY stays ahead of later FIFO work");
                return;
            }
            if (type==Key) keyCodes.push_back(u32(q.data()+20));
            if (type==Create || type==Focus || type==State || type==Key || type==Lookup) {
                writeBytes(fd,response(q,Snapshot,empty()));
                writeBytes(fd,response(q,Done,integers({0})));
            } else if (type==QueryExplain) {
                Bytes payload=integers({1,0,0,0,0});
                auto preedit=text({});
                payload.insert(payload.end(),preedit.begin(),preedit.end());
                writeBytes(fd,response(q,ExplainReply,payload));
                writeBytes(fd,response(q,Snapshot,empty()));
                writeBytes(fd,response(q,Done,integers({0})));
            } else {
                writeBytes(fd,response(q,Error,integers({1})));
                writeBytes(fd,response(q,Done,integers({1})));
            }
        }
    },20);
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-ordinary-queue-pressure",arg1[]="--disable=all";
        char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,in);
        auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,
            fcitx::now(CLOCK_MONOTONIC)+5000,0,[&](fcitx::EventSourceTime *source,uint64_t) {
                if (engine.busy()) { source->setNextInterval(5000); source->setOneShot(); return true; }
                check(EngineQuarantineTestAccess::freshFrontendAppendsForTest(engine,ic),
                      "fresh frontend replay appends behind existing deferred work");
                check(EngineQuarantineTestAccess::droppedEntriesRetireBarriersForTest(engine),
                      "epoch- and focus-dropped conversion/frontend entries retire their barriers");
                EngineQuarantineTestAccess::enableExplainForQueueTest(engine);
                fcitx::KeyEvent seed(&ic,fcitx::Key(FcitxKey_a));
                engine.keyEvent(entry,seed);
                check(seed.accepted(),"seed KEY is accepted before queue pressure");
                check(EngineQuarantineTestAccess::fillClientQueueForTest(engine,256),
                      "AsyncClient reaches its existing 256 queued-work limit without abort");
                fcitx::KeyEvent normal(&ic,fcitx::Key(FcitxKey_a));
                engine.keyEvent(entry,normal);
                check(normal.accepted(),"ordinary key is retained behind a full IPC queue");
                fcitx::KeyEvent conversionPress(&ic,fcitx::Key(FcitxKey_Henkan));
                EngineQuarantineTestAccess::routeConversionForTest(engine,conversionPress);
                fcitx::KeyEvent conversionRelease(&ic,fcitx::Key(FcitxKey_Henkan),true);
                EngineQuarantineTestAccess::routeConversionForTest(engine,conversionRelease);
                const fcitx::Key frontendRaw(FcitxKey_x,fcitx::KeyStates(),55);
                fcitx::KeyEvent frontendPress(&ic,frontendRaw);
                EngineQuarantineTestAccess::routeFrontendForTest(engine,frontendPress);
                fcitx::KeyEvent frontendRelease(&ic,frontendRaw,true);
                EngineQuarantineTestAccess::routeFrontendForTest(engine,frontendRelease);
                check(conversionPress.accepted() && conversionRelease.accepted() &&
                      frontendPress.accepted() && frontendRelease.accepted(),
                      "conversion and frontend replay press/release stay accepted under pressure");
                check(EngineQuarantineTestAccess::barriersForTest(engine)==4,
                      "deferred conversion and frontend work owns four barrier reservations");
                check(EngineQuarantineTestAccess::deferredFrontendPairFifoForTest(engine,55),
                      "full-queue frontend press/release remain adjacent and FIFO ordered");
                check(!EngineQuarantineTestAccess::explainDisabledForTest(engine) &&
                      EngineQuarantineTestAccess::clientAliveForTest(engine),
                      "KEY Done skips its optional explanation query under pressure without abort or permanent disable");
                for (unsigned i=0;i<124;++i) {
                    fcitx::KeyEvent press(&ic,fcitx::Key(FcitxKey_a));
                    engine.keyEvent(entry,press);
                    fcitx::KeyEvent release(&ic,fcitx::Key(FcitxKey_a),true);
                    engine.keyEvent(entry,release);
                    check(press.accepted() && release.accepted(),
                          "ordinary press/release pairs drain FIFO capacity without losing either half");
                }
                fcitx::KeyEvent held(&ic,fcitx::Key(FcitxKey_b));
                engine.keyEvent(entry,held);
                fcitx::KeyEvent unrelatedRelease(&ic,fcitx::Key(FcitxKey_z),true);
                engine.keyEvent(entry,unrelatedRelease);
                check(held.accepted() && unrelatedRelease.accepted(),
                      "a pending press reserves one FIFO slot for its later release");
                fcitx::KeyEvent heldRelease(&ic,fcitx::Key(FcitxKey_b),true);
                engine.keyEvent(entry,heldRelease);
                check(heldRelease.accepted(),
                      "normal release remains accepted in the final available FIFO slot");
                check(EngineQuarantineTestAccess::deferredOrdinaryPairForTest(
                          engine,static_cast<uint32_t>(FcitxKey_b)),
                      "normal press and release remain retained in FIFO order when space permits");
                fcitx::KeyEvent consumedConversion(&ic,fcitx::Key(FcitxKey_Henkan));
                EngineQuarantineTestAccess::routeConversionForTest(engine,consumedConversion);
                fcitx::KeyEvent consumedConversionRelease(&ic,fcitx::Key(FcitxKey_Henkan),true);
                EngineQuarantineTestAccess::routeConversionForTest(engine,consumedConversionRelease);
                check(consumedConversion.accepted() && consumedConversionRelease.accepted() &&
                      EngineQuarantineTestAccess::barriersForTest(engine)==4,
                      "conversion overflow preserves the existing paired Consume contract without barrier leakage");
                fcitx::KeyEvent overflow(&ic,fcitx::Key(FcitxKey_z));
                engine.keyEvent(entry,overflow);
                check(!overflow.accepted(),"deferred FIFO overflow leaves the new press unaccepted");
                const size_t fullCount=EngineQuarantineTestAccess::deferredCount(engine);
                const fcitx::Key fullFrontendRaw(FcitxKey_x,fcitx::KeyStates(),57);
                fcitx::KeyEvent fullFrontendPress(&ic,fullFrontendRaw);
                EngineQuarantineTestAccess::routeFrontendForTest(engine,fullFrontendPress);
                fcitx::KeyEvent fullFrontendRelease(&ic,fullFrontendRaw,true);
                EngineQuarantineTestAccess::routeFrontendForTest(engine,fullFrontendRelease);
                check(fullFrontendPress.accepted() && fullFrontendRelease.accepted() &&
                      EngineQuarantineTestAccess::deferredCount(engine)==fullCount,
                      "full frontend queue-pressure events are consumed without mutating the FIFO");
                fcitx::KeyEvent invertedRelease(&ic,fcitx::Key(FcitxKey_c),true);
                engine.keyEvent(entry,invertedRelease);
                fcitx::KeyEvent afterReleasePress(&ic,fcitx::Key(FcitxKey_c));
                engine.keyEvent(entry,afterReleasePress);
                check(!invertedRelease.accepted() && !afterReleasePress.accepted() &&
                      EngineQuarantineTestAccess::deferredCount(engine)==fullCount,
                      "ordinary release-before-press overflow preserves pass-through without FIFO inversion");
                check(engine.busy(),"queue pressure does not abort the worker connection");
                source->setNextInterval(5000); source->setOneShot(); return true;
            });
        auto finish=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,
            fcitx::now(CLOCK_MONOTONIC)+10000,0,[&](fcitx::EventSourceTime *source,uint64_t) {
                if (!engine.busy()) {
                    check(EngineQuarantineTestAccess::barriersForTest(engine)==0 &&
                          EngineQuarantineTestAccess::deferredCount(engine)==0,
                          "deferred FIFO drains and releases every conversion barrier");
                    check(EngineQuarantineTestAccess::createdForRetryTest(engine),
                          "queue overflow keeps the session alive");
                    check(EngineQuarantineTestAccess::clientAliveForTest(engine),
                          "queue pressure preserves the IPC connection");
                    instance.eventLoop().exit(); return true;
                }
                source->setNextInterval(10000); source->setOneShot(); return true;
            });
        run(instance.eventLoop(),20000000);
    }
    mock.wait();
    std::cout << "PASS ordinary / conversion / frontend queue pressure FIFO and bounded overflow\n";
}
void resetQueueDrain256Test() {
    Mock mock([](int fd) {
        bool sawCreate=false, sawInitialFocus=false, sawResetState=false;
        while (!sawResetState) {
            auto q=readFrame(fd);
            const auto type=u32(q.data()+8);
            if (type==Create) sawCreate=true;
            else if (type==Focus && sawCreate) sawInitialFocus=true;
            else if (type==State && sawInitialFocus) {
                sawResetState=true;
                writeBytes(fd,response(q,Snapshot,integers({1,0,0,0,0,0,0,0,0,0})));
                writeBytes(fd,response(q,Done,integers({0})));
                continue;
            } else check(type==Focus || type==AuxGet || type==QueryPrediction,
                         "unexpected request before reset barrier");
            if (type==AuxGet || type==QueryPrediction) {
                writeBytes(fd,response(q,Error,integers({1})));
                writeBytes(fd,response(q,Done,integers({1})));
            } else writeBytes(fd,response(q,Done,integers({0})));
        }

        size_t keys=0;
        for (;;) {
            unsigned char peek=0;
            const auto available=recv(fd,&peek,1,MSG_PEEK);
            if (available==0) {
                check(keys==257,"worker connection closes only after all deferred keys");
                break;
            }
            check(available>0,"read worker request after reset barrier");
            auto q=readFrame(fd);
            const auto type=u32(q.data()+8);
            if (type==Destroy) {
                check(keys==257,"reset drain delivers all deferred keys before destroy");
                writeBytes(fd,response(q,Done,integers({0})));
                break;
            }
            if (type==Key) {
                check(keys<257,"reset drain does not duplicate deferred keys");
                const uint32_t cycle=static_cast<uint32_t>(keys%26);
                const uint32_t expectedCode=keys==256 ? 0x1cu : 'A'+cycle;
                const uint32_t expectedChar=keys==256
                    ? static_cast<uint32_t>(FcitxKey_Henkan) : 'a'+cycle;
                check(u32(q.data()+20)==expectedCode &&
                      u32(q.data()+24)==expectedChar &&
                      u32(q.data()+28)==0,
                      "reset-drained keys retain FIFO order and route-specific mapping");
                if (!keys) usleep(100000);
                ++keys;
                writeBytes(fd,response(q,Snapshot,integers({1,0,0,0,0,0,0,0,0,0})));
                writeBytes(fd,response(q,Done,integers({0})));
            } else if (type==AuxGet || type==QueryPrediction) {
                writeBytes(fd,response(q,Error,integers({1})));
                writeBytes(fd,response(q,Done,integers({1})));
            } else {
                check(type==Focus || type==State,"unexpected request after reset barrier");
                writeBytes(fd,response(q,Snapshot,integers({1,0,0,0,0,0,0,0,0,0})));
                writeBytes(fd,response(q,Done,integers({0})));
            }
        }
    },15);
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-reset-drain-256",arg1[]="--disable=all";
        char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,in);
        unsigned phase=0;
        bool extra=false;
        auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
            [&](fcitx::EventSourceTime *source,uint64_t) {
                if (!phase && !engine.busy()) {
                    engine.reset(entry,in);
                    fcitx::KeyEvent reserved(&ic,fcitx::Key(FcitxKey_Henkan));
                    atok::EngineQuarantineTestAccess::routeConversionForTest(engine,reserved);
                    check(reserved.accepted() &&
                          atok::EngineQuarantineTestAccess::conversionBarriers(engine)==1,
                          "conversion key is reserved during reset");
                    fcitx::KeyEvent replay(&ic,fcitx::Key(FcitxKey_x));
                    atok::EngineQuarantineTestAccess::routeFrontendForTest(engine,replay);
                    check(replay.accepted() &&
                          atok::EngineQuarantineTestAccess::conversionBarriers(engine)==2,
                          "frontend replay is reserved during reset");
                    engine.reset(entry,in);
                    check(atok::EngineQuarantineTestAccess::conversionBarriers(engine)==0,
                          "duplicate reset retires discarded conversion and frontend replay reservations");
                    phase=1;
                    for (unsigned i=0;i<256;++i) {
                        const auto symbol=static_cast<fcitx::KeySym>(FcitxKey_a+static_cast<int>(i%26));
                        fcitx::KeyEvent key(&ic,fcitx::Key(symbol));
                        engine.keyEvent(entry,key);
                        check(key.accepted(),"all 256 keys are accepted during reset barrier");
                    }
                } else if (phase==1 && !extra && engine.busy() &&
                           atok::EngineQuarantineTestAccess::deferredCount(engine)>0) {
                    extra=true;
                    fcitx::KeyEvent press(&ic,fcitx::Key(FcitxKey_Henkan));
                    atok::EngineQuarantineTestAccess::routeConversionForTest(engine,press);
                    check(press.accepted(),
                          "fresh conversion press during drain is deferred behind existing input");
                    fcitx::KeyEvent release(&ic,fcitx::Key(FcitxKey_Henkan),true);
                    atok::EngineQuarantineTestAccess::routeConversionForTest(engine,release);
                    check(release.accepted(),
                          "fresh conversion release during drain stays paired in the deferred FIFO");
                    fcitx::KeyEvent frontend(&ic,fcitx::Key(FcitxKey_x));
                    atok::EngineQuarantineTestAccess::routeFrontendForTest(engine,frontend);
                    check(frontend.accepted(),
                          "frontend replay during deferred drain joins the same FIFO");
                } else if (phase==1 && !engine.busy()) {
                    check(atok::EngineQuarantineTestAccess::session(engine)!=0 &&
                          atok::EngineQuarantineTestAccess::createdForRetryTest(engine),
                          "session remains alive after draining reset input");
                    check(atok::EngineQuarantineTestAccess::deferredCount(engine)==0 &&
                          atok::EngineQuarantineTestAccess::conversionBarriers(engine)==0 &&
                          !atok::EngineQuarantineTestAccess::drainingDeferred(engine),
                          "deferred keys and conversion press/release barriers drain without re-entry");
                    check(ic.forwards.size()==2 &&
                          ic.forwards[0].sym()==FcitxKey_Henkan && ic.releases[0] &&
                          ic.forwards[1].sym()==FcitxKey_x && !ic.releases[1] &&
                          ic.deliveryOrder==std::vector<std::string>({"release","press"}),
                          "conversion release then one frontend replay are delivered in FIFO order");
                    check(ic.commits.empty(),"reset drain does not synthesize commits");
                    phase=2;
                    instance.eventLoop().exit();
                }
                source->setNextInterval(5000); source->setOneShot(); return true;
            });
        run(instance.eventLoop(),10000000);
        check(extra,"fresh key arrived while the drain still had deferred input");
        check(phase==2,"reset drain with fresh input reached its completion assertions");
    }
    mock.wait();
    std::cout << "PASS reset barrier drains 256 ordered keys and retains session\n";
}
void frontendReplayFifoTest() {
    Mock mock([](int fd) {
        unsigned keys=0;
        for (;;) {
            unsigned char probe=0;
            const auto available=recv(fd,&probe,1,MSG_PEEK);
            if (available==0) break;
            check(available>0,"frontend replay mock read");
            auto q=readFrame(fd);
            const auto type=u32(q.data()+8);
            if (type==Key) {
                const auto expected=keys ? static_cast<uint32_t>('y') : static_cast<uint32_t>('x');
                check(u32(q.data()+24)==expected,
                      "frontend replay must retain its FIFO position before later deferred input");
                ++keys;
            } else if (type==AuxGet || type==QueryPrediction) {
                writeBytes(fd,response(q,Error,integers({1})));
                writeBytes(fd,response(q,Done,integers({1})));
                continue;
            } else if (type==Destroy) {
                break;
            }
            writeBytes(fd,response(q,Done,integers({0})));
        }
        check(keys==2,"both frontend replay and following input are delivered");
    },5);
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-frontend-replay-fifo",arg1[]="--disable=all";
        char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        auto stage=instance.watchEvent(fcitx::EventType::InputContextKeyEvent,
            fcitx::EventWatcherPhase::PreInputMethod,[&](fcitx::Event &event) {
                engine.keyEvent(entry,static_cast<fcitx::KeyEvent &>(event));
            });
        fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,in);
        unsigned phase=0;
        auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,
            fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *source,uint64_t) {
                if (!phase && !engine.busy()) {
                    phase=1;
                    atok::EngineQuarantineTestAccess::blockClientForReservationTest(engine);
                    atok::EngineQuarantineTestAccess::queueFrontendReplayBeforeInputForTest(engine);
                    check(atok::EngineQuarantineTestAccess::deferredCount(engine)==0 &&
                          atok::EngineQuarantineTestAccess::conversionBarriers(engine)==1,
                          "submitted frontend decision retains its barrier after leaving the deferred queue");
                } else if (phase && !engine.busy()) {
                    instance.eventLoop().exit();
                }
                source->setNextInterval(5000); source->setOneShot(); return true;
            });
        run(instance.eventLoop(),3000000);
    }
    mock.wait();
    std::cout << "PASS frontend replay preserves deferred FIFO order\n";
}
void destroyingContextMustNotUpdateUITest() {
    Mock mock([](int fd) {
        while (true) {
            uint8_t probe; auto n=recv(fd,&probe,1,MSG_PEEK); if (!n) break;
            check(n>0,"destroy UI mock read"); auto q=readFrame(fd); auto type=u32(q.data()+8);
            if (type!=Destroy) writeBytes(fd,response(q,Snapshot,integers({1,0,0,0,0,0,0,0,0,0})));
            writeBytes(fd,response(q,Done,integers({0})));
        }
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-destroy-ui",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize(); Engine engine(&instance);
        unsigned updates=0;
        auto ic=std::make_unique<TestContext>(instance.inputContextManager()); ic->destroyUpdates=&updates;
        ic->focusIn(); fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent first(ic.get(),fcitx::EventType::InputContextFocusIn); engine.activate(entry,first);
        bool destroyed=false;
        unsigned lateFlush=0;
        auto *target=ic.get();
        fcitx::SimpleAction *ownedQuarantineAction=nullptr;
        unsigned phase=0;
        auto flushWatcher=instance.watchEvent(fcitx::EventType::InputContextFlushUI,
            fcitx::EventWatcherPhase::PreInputMethod,[&](fcitx::Event &event) {
                auto &contextEvent=static_cast<fcitx::InputContextEvent &>(event);
                if (destroyed && contextEvent.inputContext()==target) ++lateFlush;
            });
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy()) {
                    if (phase==0) {
                        atok::EngineQuarantineTestAccess::arm(engine);
                        ownedQuarantineAction=atok::EngineQuarantineTestAccess::action(engine);
                        check(ownedQuarantineAction!=nullptr,"quarantine action is owned by the engine");
                        auto actions=ic->statusArea().actions(fcitx::StatusGroup::InputMethod);
                        check(std::find(actions.begin(),actions.end(),ownedQuarantineAction)!=actions.end(),
                              "quarantine action is attached before context destruction");
                        atok::EngineQuarantineTestAccess::queueMixedReservationsForLifecycleTest(engine,*ic);
                        destroyed=true; ic->destroyForTest();
                        check(atok::EngineQuarantineTestAccess::deferredCount(engine)==0 &&
                              atok::EngineQuarantineTestAccess::conversionBarriers(engine)==1,
                              "destroy retires deferred reservations but preserves submitted decision");
                        check(!updates,"Engine must not update preedit on a context being destroyed");
                        phase=1;
                    } else if(phase==1) {
                        check(!lateFlush,"destroyed context must not receive deferred status-area UI flush");
                        ic.reset();
                        ic=std::make_unique<TestContext>(instance.inputContextManager());
                        ic->destroyUpdates=&updates;
                        target=ic.get(); destroyed=false; lateFlush=0;
                        ic->focusIn();
                        fcitx::InputContextEvent second(ic.get(),fcitx::EventType::InputContextFocusIn);
                        engine.activate(entry,second);
                        phase=2;
                    } else if(phase==2) {
                        auto actions=ic->statusArea().actions(fcitx::StatusGroup::InputMethod);
                        check(std::find(actions.begin(),actions.end(),ownedQuarantineAction)==actions.end(),
                              "a new context does not inherit the destroyed session's quarantine status");
                        atok::EngineQuarantineTestAccess::arm(engine);
                        check(atok::EngineQuarantineTestAccess::action(engine)==ownedQuarantineAction,
                              "engine-owned quarantine action remains reusable across contexts");
                        actions=ic->statusArea().actions(fcitx::StatusGroup::InputMethod);
                        check(std::find(actions.begin(),actions.end(),ownedQuarantineAction)!=actions.end(),
                              "new quarantine status attaches to the new context");
                        atok::EngineQuarantineTestAccess::queueMixedReservationsForLifecycleTest(engine,*ic);
                        ic->focusOut();
                        fcitx::InputContextEvent out(ic.get(),fcitx::EventType::InputContextFocusOut);
                        engine.deactivate(entry,out);
                        check(atok::EngineQuarantineTestAccess::deferredCount(engine)==0 &&
                              atok::EngineQuarantineTestAccess::conversionBarriers(engine)==1,
                              "deactivate retires deferred reservations but preserves submitted decision");
                        actions=ic->statusArea().actions(fcitx::StatusGroup::InputMethod);
                        check(std::find(actions.begin(),actions.end(),ownedQuarantineAction)==actions.end(),
                              "deactivation detaches but does not destroy the engine-owned action");
                        ic->focusIn();
                        fcitx::InputContextEvent back(ic.get(),fcitx::EventType::InputContextFocusIn);
                        engine.activate(entry,back);
                        actions=ic->statusArea().actions(fcitx::StatusGroup::InputMethod);
                        check(std::find(actions.begin(),actions.end(),ownedQuarantineAction)!=actions.end(),
                              "same-context reactivation reuses the live action");
                        phase=3;
                    } else if(phase==3) {
                        destroyed=true; ic->destroyForTest();
                        check(!updates,"reactivated context is not updated while being destroyed");
                        phase=4;
                    } else {
                        check(!lateFlush,"reactivated destroyed context receives no deferred UI flush");
                        instance.eventLoop().exit();
                    }
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    mock.wait(); std::cout << "PASS quarantine action destruction, reuse and reactivation lifetime\n";
}
void ximPresentationAndFocusReturnTest(bool newActivationFirst) {
    Mock mock([](int fd) {
        bool composing=false, focused=false;
        while (true) {
            uint8_t probe; auto n=recv(fd,&probe,1,MSG_PEEK);
            if (!n) break;
            check(n>0,"XIM mock read"); auto q=readFrame(fd); auto type=u32(q.data()+8);
            if (type==Focus) focused=u32(q.data()+20)!=0;
            if (type==Key) {
                auto code=u32(q.data()+20);
                if (code=='B') composing=true;
                else if (code==27) composing=false;
                else if (code=='A') {
                    check(!composing,"new context must not inherit the old composition");
                    writeBytes(fd,response(q,Commit,text({'a'})));
                } else check(false,"unexpected XIM regression key");
            }
            if (type!=Destroy) {
                auto value=composing ? state() : integers({focused?1u:0u,0,0,0,0,0,0,0,0,0});
                writeBytes(fd,response(q,Snapshot,value));
            }
            writeBytes(fd,response(q,Done,integers({0})));
        }
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-xim-focus",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext a(instance.inputContextManager()), b(instance.inputContextManager(),false);
        Engine engine(&instance); fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        a.focusIn(); fcitx::InputContextEvent first(&a,fcitx::EventType::InputContextFocusIn); engine.activate(entry,first);
        unsigned stage=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy()) {
                    if (stage==0) {
                        a.focusOut(); fcitx::InputContextEvent out(&a,fcitx::EventType::InputContextFocusOut);
                        engine.deactivate(entry,out); stage=1;
                    } else if (stage==1) {
                        b.focusIn(); fcitx::InputContextEvent in(&b,fcitx::EventType::InputContextFocusIn); engine.activate(entry,in);
                        fcitx::KeyEvent key(&b,fcitx::Key(FcitxKey_b)); engine.keyEvent(entry,key);
                        check(key.accepted(),"XIM context must accept input after safe handoff"); stage=2;
                    } else if (stage==2) {
                        check(b.inputPanel().clientPreedit().empty(),"unsupported client preedit must not hide the composition");
                        const auto &visible=b.inputPanel().preedit();
                        check(visible.toString()=="あ😀","XIM without client-preedit support needs visible panel preedit");
                        check(visible.toStringForCommit().empty(),"panel fallback must never auto-commit on focus loss");
                        // Cover both frontend orderings; XIM does not promise a
                        // core reset before its focus-out notification.
                        if (newActivationFirst) {
                            a.focusIn(); fcitx::InputContextEvent in(&a,fcitx::EventType::InputContextFocusIn); engine.activate(entry,in);
                        }
                        b.focusOut(); fcitx::InputContextEvent out(&b,fcitx::EventType::InputContextFocusOut); engine.deactivate(entry,out);
                        if (!newActivationFirst) {
                            a.focusIn(); fcitx::InputContextEvent in(&a,fcitx::EventType::InputContextFocusIn); engine.activate(entry,in);
                        }
                        stage=3;
                    } else if (stage==3) {
                        check(b.commits.empty()&&a.commits.empty(),"focus return must cancel, not synthesize a commit");
                        check(b.inputPanel().preedit().empty(),"old panel preedit must be cleared");
                        fcitx::KeyEvent key(&a,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,key);
                        check(key.accepted(),"new activation must resume after old composition cancellation without a second activate");
                        stage=4;
                    } else {
                        check(a.commits==std::vector<std::string>({"a"})&&b.commits.empty(),"returned context owns the next actual commit");
                        instance.eventLoop().exit();
                    }
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    mock.wait(); std::cout << "PASS XIM panel fallback / focus-out cancellation / reordered activation return\n";
}
void serialContextHandoffTest() {
    Mock mock([](int fd) {
        uint32_t normalSession=0;
        while (true) {
            uint8_t probe;
            auto available=recv(fd,&probe,1,MSG_PEEK);
            if (available==0) break;
            check(available>0,"handoff mock read");
            auto q=readFrame(fd); auto type=u32(q.data()+8), sid=u32(q.data()+16);
            if (type==Create) {
                check(!normalSession,"serial handoff reuses a single normal LE session");
                normalSession=sid;
            }
            check(sid==normalSession,"serial handoff must not mix normal sessions");
            if (type==Key) {
                auto code=u32(q.data()+20);
                check(code=='A'||code=='B',"unexpected handoff key");
                writeBytes(fd,response(q,Commit,text({static_cast<uint16_t>(code-'A'+'a')})));
            }
            if (type!=Destroy) writeBytes(fd,response(q,Snapshot,integers({1,0,0,0,0,0,0,0,0,0})));
            writeBytes(fd,response(q,Done,integers({0})));
        }
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-serial-context", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext a(instance.inputContextManager()), b(instance.inputContextManager());
        Engine engine(&instance); fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        a.focusIn(); fcitx::InputContextEvent first(&a,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,first);
        unsigned stage=0;
        uint64_t handoffFocusGeneration=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy()) {
                    if (stage==0) {
                        atok::EngineQuarantineTestAccess::arm(engine);
                        handoffFocusGeneration=atok::EngineQuarantineTestAccess::focusGeneration(engine);
                        b.focusIn(); fcitx::InputContextEvent in(&b,fcitx::EventType::InputContextFocusIn);
                        engine.activate(entry,in); // pending while A still owns the live session
                        a.focusOut(); fcitx::InputContextEvent out(&a,fcitx::EventType::InputContextFocusOut);
                        engine.deactivate(entry,out); stage=1;
                    } else if (stage==1) {
                        auto actions=b.statusArea().actions(fcitx::StatusGroup::InputMethod);
                        check(std::find(actions.begin(),actions.end(),
                              atok::EngineQuarantineTestAccess::action(engine))!=actions.end(),
                              "delayed handoff must reattach the quarantine recovery action");
                        check(atok::EngineQuarantineTestAccess::statusActionsAttached(engine,b),
                              "delayed handoff must restore configured status-area menu actions");
                        check(atok::EngineQuarantineTestAccess::focusGeneration(engine)>handoffFocusGeneration,
                              "delayed handoff must advance the focus generation");
                        atok::EngineQuarantineTestAccess::clear(engine);
                        fcitx::KeyEvent key(&b,fcitx::Key(FcitxKey_b)); engine.keyEvent(entry,key);
                        check(key.accepted(),"idle deactivated context must hand off to a new frontend"); stage=2;
                    } else if (stage==2) {
                        check(a.commits.empty()&&b.commits==std::vector<std::string>({"b"}),"B commit must not leak to A");
                        b.focusOut(); fcitx::InputContextEvent out(&b,fcitx::EventType::InputContextFocusOut);
                        engine.deactivate(entry,out); stage=3;
                    } else if (stage==3) {
                        a.focusIn(); fcitx::InputContextEvent in(&a,fcitx::EventType::InputContextFocusIn);
                        engine.activate(entry,in);
                        fcitx::KeyEvent stale(&b,fcitx::Key(FcitxKey_b)); engine.keyEvent(entry,stale);
                        check(!stale.accepted(),"inactive old frontend must not submit keys");
                        fcitx::KeyEvent key(&a,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,key);
                        check(key.accepted(),"context handoff must permit return to A"); stage=4;
                    } else {
                        check(a.commits==std::vector<std::string>({"a"})&&b.commits==std::vector<std::string>({"b"}),"return commit must go to A only");
                        instance.eventLoop().exit();
                    }
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    mock.wait(); std::cout << "PASS idle serial frontend handoff A to B and back with isolated commits\n";
}
// Ctrl+C is an application shortcut when composition is empty.  The decision
// must use the state after preceding accepted input, not its arrival snapshot.
void ctrlCopyRoutingTest(const std::string &mode) {
    const bool modeDeferred=mode=="mode-deferred";
    const bool cancelled=mode=="pending-cancel";
    const bool locks=mode=="idle-locks";
    const bool seed=mode=="composition" || mode=="pending-clear";
    const bool pending=mode=="pending-clear" || mode=="pending-compose" || cancelled;
    const bool owned=mode=="idle-owned";
    const bool modified=mode=="idle-modified";
    const bool consume=mode=="composition" || mode=="pending-compose" || owned || modified;
    const auto rawSym=owned ? FcitxKey_F7 : locks ? FcitxKey_C : FcitxKey_c;
    const auto modifiers=locks ? fcitx::KeyStates{fcitx::KeyState::Ctrl,fcitx::KeyState::CapsLock,fcitx::KeyState::NumLock} :
        fcitx::KeyStates(modified ? fcitx::KeyState::Ctrl_Shift : fcitx::KeyState::Ctrl);
    auto empty=[] {
        // Focused, empty preedit, no candidates, no feedback.
        return integers({1,0,0,0,0,0,0,0,0,0});
    };
    Mock mock([=](int fd) {
        for (auto expected : {Create,Focus}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==expected,"copy activation order");
            writeBytes(fd,response(q,Snapshot,empty()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        if (modeDeferred) {
            auto q=readFrame(fd); check(u32(q.data()+8)==AuxGet,"copy waits for initial mode readback");
            writeBytes(fd,inputModeReply(q,false));
            writeBytes(fd,response(q,Snapshot,empty()));
            writeBytes(fd,response(q,Done,integers({0})));
            answerDefaultCharacterTypeReadback(fd);
        }
        if (seed) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Key && u32(q.data()+20)=='A',"copy seed key");
            writeBytes(fd,response(q,Snapshot,state()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        if (pending) {
            auto q=readFrame(fd);
            const auto expected=seed ? 10u : uint32_t('A');
            check(u32(q.data()+8)==Key && u32(q.data()+20)==expected,"copy preceding key order");
            if (seed) writeBytes(fd,response(q,Commit,text({'x'})));
            writeBytes(fd,response(q,Snapshot,consume ? state() : empty()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        if (consume) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Key && q.size()==32 &&
                  u32(q.data()+20)==(owned ? 0x76u : uint32_t('C')) &&
                  u32(q.data()+24)==uint32_t(rawSym) && u32(q.data()+28)==(modified ? 3u : 2u),
                  "composition or ATOK-owned/modified shortcut must reach ATOK unchanged");
            writeBytes(fd,response(q,Snapshot,state()));
            writeBytes(fd,response(q,Done,integers({0})));
        } else {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Key && q.size()==32 && u32(q.data()+20)==uint32_t('C') &&
                  u32(q.data()+24)==uint32_t(rawSym) && u32(q.data()+28)==2,
                  "idle Ctrl+C must reach ATOK unchanged before forwarding");
            writeBytes(fd,response(q,Forward,integers({uint32_t('C'),uint32_t(rawSym),2})));
            writeBytes(fd,response(q,Snapshot,empty()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        if (pending && !cancelled) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Key && u32(q.data()+20)=='B',
                  "following key must remain behind the Ctrl+C disposition");
            writeBytes(fd,response(q,Commit,text({'b'})));
            writeBytes(fd,response(q,Snapshot,empty()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        if (cancelled) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Focus && u32(q.data()+20)==0,
                  "focus loss must cancel pending Ctrl+C without a KEY");
            writeBytes(fd,response(q,Done,integers({0})));
        }
        drainPredictionQueries(fd,"unexpected Ctrl+C prediction query");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    if (modeDeferred) setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    {
        char arg0[]="atok-copy-test",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        unsigned stage=0;
        if (modeDeferred) {
            fcitx::Key copy(rawSym,modifiers,54);
            fcitx::KeyEvent press(&ic,copy,false,321); engine.keyEvent(entry,press);
            check(press.accepted(),"copy waits behind startup/mode readback");
            fcitx::KeyEvent release(&ic,copy,true,322); engine.keyEvent(entry,release);
            check(release.accepted(),"copy release waits behind startup/mode readback");
            stage=2;
        }
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy()) {
                    if (stage==0 && seed) {
                        fcitx::KeyEvent a(&ic,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,a);
                        check(a.accepted(),"copy seed accepted"); stage=1;
                    } else if (stage<2) {
                        if (pending) {
                            fcitx::KeyEvent prior(&ic,fcitx::Key(seed ? FcitxKey_Return : FcitxKey_a));
                            engine.keyEvent(entry,prior); check(prior.accepted(),"copy preceding key accepted");
                        }
                        fcitx::Key copy(rawSym,modifiers,54);
                        fcitx::KeyEvent press(&ic,copy,false,321); engine.keyEvent(entry,press);
                        if (mode=="idle-atok")
                            check(press.accepted(),"idle Ctrl+C must be sent to ATOK before forwarding");
                        check(press.accepted(),"Ctrl+C press must be routed through the engine");
                        fcitx::KeyEvent release(&ic,copy,true,322); engine.keyEvent(entry,release);
                        check(release.accepted(),"Ctrl+C release must remain a local passthrough");
                        if (pending && !cancelled) {
                            fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_b)); engine.keyEvent(entry,next);
                            check(next.accepted(),"following key accepted behind the pending copy");
                        }
                        if (cancelled) {
                            ic.focusOut();
                            fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                            engine.deactivate(entry,out);
                        }
                        stage=2;
                    } else {
                        if (cancelled) {
                            check(ic.forwards.empty() && ic.commits.empty(),
                                  "cancelled copy decision/release must not leak into another focus");
                            instance.eventLoop().exit(); return true;
                        }
                        const auto presses=consume ? 0u : 1u;
                        check(ic.forwards.size()==presses+1,"copy press/release must be delivered exactly once");
                        check(ic.releases==(consume ? std::vector<bool>{true} : std::vector<bool>{false,true}),
                              "copy release must remain after its press");
                        for (const auto &key:ic.forwards)
                            check(key.sym()==rawSym && key.states()==fcitx::KeyStates(modifiers) && key.code()==54,
                                  "copy passthrough must preserve raw symbol, Ctrl and hardware code");
                        const auto expectedCommits=mode=="pending-clear" ? std::vector<std::string>{"x","b"} :
                            pending ? std::vector<std::string>{"b"} : std::vector<std::string>{};
                        check(ic.commits==expectedCommits,
                              "copy routing must not synthesize or duplicate a commit");
                        if (pending) check(ic.deliveryOrder==(consume ? std::vector<std::string>{"release","commit:b"} :
                            std::vector<std::string>{"commit:x","press","release","commit:b"}),
                            "copy disposition/release must precede the following key output");
                        instance.eventLoop().exit(); return true;
                    }
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    if (modeDeferred) unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    mock.wait();
    std::cout << "PASS Ctrl+C routing " << mode << " (key delivery only, not clipboard integration)\n";
}
// Exercise the public frontend boundary separately from the compositor: native
// Wayland must receive code-only returned keys, while other frontends keep raw
// symbols/modifiers. The real compositor protocol is tested in isolation too.
void nativeForwardModifiersTest(const std::string &mode) {
    const bool native=mode!="legacy";
    const bool consume=mode=="consume" || mode=="composing" || mode=="copy-consume";
    const bool composed=mode=="composing";
    const bool shift=mode=="shift";
    const bool multiple=mode=="multiple";
    const bool repeat=mode=="repeat";
    const bool prefix=mode=="prefix" || shift || multiple;
    const bool noCode=mode=="no-code";
    const bool cancelled=mode=="focus-cancel";
    const auto sym=shift ? FcitxKey_Left : mode=="copy-consume" ? FcitxKey_c : FcitxKey_a;
    const uint32_t code=noCode ? 0u : shift ? 113u : sym==FcitxKey_c ? 54u : 38u;
    const auto modifiers=fcitx::KeyStates(shift ? fcitx::KeyState::Shift : fcitx::KeyState::Ctrl);
    const auto wireCode=shift ? 0x25u : sym==FcitxKey_c ? uint32_t('C') : uint32_t('A');
    const auto wireMod=shift ? 1u : 2u;
    const unsigned count=multiple || repeat ? 3 : 1;
    auto empty=[] { return integers({1,0,0,0,0,0,0,0,0,0}); };
    Mock mock([=](int fd) {
        for (auto type : {Create,Focus}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"native forwarding activation order");
            writeBytes(fd,response(q,Snapshot,empty()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        if (composed) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Key && u32(q.data()+20)=='A' && !u32(q.data()+28),"native composing seed");
            writeBytes(fd,response(q,Snapshot,state())); writeBytes(fd,response(q,Done,integers({0})));
        }
        for (unsigned i=0;i<count;++i) {
            const auto expectedSym=multiple && i==1 ? FcitxKey_v : sym;
            const auto expectedWire=multiple && i==1 ? uint32_t('V') : wireCode;
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Key && u32(q.data()+20)==expectedWire &&
                  u32(q.data()+24)==uint32_t(expectedSym) && u32(q.data()+28)==wireMod,
                  "native shortcut ownership must remain with LE, without an idle whitelist");
            if (mode=="delayed") usleep(120000);
            if (!consume) writeBytes(fd,response(q,Forward,integers({expectedWire,uint32_t(expectedSym),wireMod})));
            writeBytes(fd,response(q,Snapshot,composed ? state() : empty()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        if (cancelled) {
            auto q=readFrame(fd); check(u32(q.data()+8)==Focus && u32(q.data()+20)==0,"native forwarding focus cancellation");
            writeBytes(fd,response(q,Done,integers({0})));
        }
        drainPredictionQueries(fd,"unexpected native shortcut transaction");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char a0[]="atok-native-forward",a1[]="--disable=all"; char *args[]={a0,a1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        class NativeContext : public TestContext {
        public:
            using TestContext::TestContext;
            const char *frontend() const override { return "wayland"; }
        };
        NativeContext wayland(instance.inputContextManager()); TestContext other(instance.inputContextManager());
        TestContext &ic=native ? static_cast<TestContext &>(wayland) : other;
        ic.focusIn(); Engine engine(&instance); fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent in(&ic,fcitx::EventType::InputContextFocusIn); engine.activate(entry,in);
        unsigned stage=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy()) {
                    if (stage==0 && composed) {
                        fcitx::KeyEvent seed(&ic,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,seed);
                        check(seed.accepted(),"native seed accepted"); stage=1;
                    } else if (stage<2) {
                        const auto prefixSym=shift ? FcitxKey_Shift_L : FcitxKey_Control_L;
                        const auto prefixCode=shift ? 50u : 37u;
                        if (prefix) {
                            fcitx::KeyEvent down(&ic,fcitx::Key(prefixSym,fcitx::KeyStates(),prefixCode),false,100);
                            engine.keyEvent(entry,down);
                            check(!down.accepted(),"native modifier prefix must remain on the faithful frontend path");
                        }
                        for (unsigned i=0;i<count;++i) {
                            fcitx::Key raw(multiple && i==1 ? FcitxKey_v : sym,modifiers,multiple && i==1 ? 55u : code);
                            fcitx::KeyEvent down(&ic,raw,false,200+i*2); engine.keyEvent(entry,down);
                            check(down.accepted(),"native base shortcut must wait for LE ownership decision");
                            if (!repeat || i==count-1) {
                                fcitx::KeyEvent up(&ic,raw,true,201+i*2); engine.keyEvent(entry,up);
                                check(up.accepted(),"native queued release remains ordered");
                                if (repeat) {
                                    fcitx::KeyEvent duplicate(&ic,raw,true,202+i*2); engine.keyEvent(entry,duplicate);
                                    check(duplicate.accepted(),"duplicate release must be handled without a stray forward");
                                }
                            }
                        }
                        if (prefix) {
                            fcitx::KeyEvent up(&ic,fcitx::Key(prefixSym,modifiers,prefixCode),true,300);
                            engine.keyEvent(entry,up);
                            check(!up.accepted(),"native modifier release must remain on the faithful frontend path");
                        }
                        if (cancelled) {
                            ic.focusOut(); fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                            engine.deactivate(entry,out);
                        }
                        stage=2;
                    } else {
                        check(ic.commits.empty(),"native shortcut routing must not synthesize text");
                        check(ic.forwards.size()==(consume || cancelled ? 0u : repeat ? count+1 : count*2u),
                              "LE-consumed shortcut must not emit a press or a stray release");
                        for (unsigned i=0;i<ic.forwards.size();++i) {
                            const auto &key=ic.forwards[i];
                            check(key.code()==int(multiple && i/2==1 ? 55u : code) &&
                                  ic.releases[i]==(repeat ? i==count : bool(i%2)) &&
                                  ic.forwardTimes[i]==int(repeat ? (i<count ? 200+i*2 : 201+(count-1)*2) : 200+i),
                                  "native forwarding preserves physical code, pair order and event time");
                            if (native && code) check(key.sym()==FcitxKey_None && !key.states(),
                                  "native returned shortcut must use the code-only frontend branch");
                            else check(key.sym()==sym && key.states()==modifiers,
                                       "non-native and no-code forwarding retain original symbol and modifiers");
                        }
                        instance.eventLoop().exit(); return true;
                    }
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop(),3000000);
    }
    mock.wait(); std::cout << "PASS native forward modifiers " << mode << '\n';
}
void conversionKeyMappingTest() {
    for (auto sym : {FcitxKey_Henkan,FcitxKey_Muhenkan}) {
        for (auto mods : {fcitx::KeyStates(),fcitx::KeyStates(fcitx::KeyState::Ctrl_Shift)}) {
            const auto mapped=mapKey(fcitx::Key(sym,mods));
            check(mapped && (*mapped)[0]==(sym==FcitxKey_Henkan ? 0x1cu : 0x1du),
                  "conversion keys need IIIMF CONVERT/NONCONVERT codes, not X keysyms");
            check((*mapped)[1]==uint32_t(sym) && (*mapped)[2]==(mods ? 3u : 0u),
                  "conversion mapping must preserve exact verified keyChar and modifiers");
        }
    }
    std::cout << "PASS Henkan/Muhenkan IIIMF key codes and modifiers\n";
}
// Static test addons let the real Instance dispatch global hotkeys before its
// regular engine handler. No desktop, system configuration or GUI is involved.
class TriggerTestKeyboard : public fcitx::InputMethodEngine {
public:
    std::vector<fcitx::InputMethodEntry> listInputMethods() override {
        std::vector<fcitx::InputMethodEntry> entries;
        entries.emplace_back("keyboard-us","Keyboard","en","keyboard"); return entries;
    }
    void keyEvent(const fcitx::InputMethodEntry &,fcitx::KeyEvent &) override {}
};
class TriggerTestAtok : public Engine {
public:
    using Engine::Engine;
    std::vector<fcitx::InputMethodEntry> listInputMethods() override {
        std::vector<fcitx::InputMethodEntry> entries;
        entries.emplace_back("atokx3","ATOK","ja","atokx3"); return entries;
    }
};
class TriggerTestKeyboardFactory : public fcitx::AddonFactory {
public:
    fcitx::AddonInstance *create(fcitx::AddonManager *) override { return new TriggerTestKeyboard; }
};
class TriggerTestAtokFactory : public fcitx::AddonFactory {
public:
    Engine *engine=nullptr;
    fcitx::AddonInstance *create(fcitx::AddonManager *manager) override {
        engine=new TriggerTestAtok(manager->instance()); return engine;
    }
};
void conversionTriggerTest(const std::string &mode) {
    const bool policyCase=mode.rfind("policy-",0)==0;
    const int policy=policyCase ? mode[7]-'0' : 2;
    const bool policyComposing=policyCase && mode.find("-compose")!=std::string::npos;
    const bool policyAtok=policyCase && (policy==1 || (policy==2 && policyComposing));
    const bool policyConsume=policyCase && policy==3 && policyComposing;
    const bool policyGlobal=policyCase && !policyAtok && !policyConsume;
    const bool blocked=policyConsume;
    const bool nativePrefix=mode=="native-prefix-barrier";
    const bool remapped=mode=="idle-remapped";
    const bool shiftedTrigger=mode=="idle-unassigned-shift";
    const bool unassigned=mode=="idle-unassigned" || mode=="idle-unassigned-shift" ||
        mode=="pending-unassigned" || (policyCase && mode.find("-unassigned")!=std::string::npos);
    const bool offFollowing=mode=="pending-off-following";
    const bool following=mode=="pending-order" || mode=="pending-unassigned" || offFollowing;
    const bool refocused=mode=="pending-refocus";
    const bool cancelled=mode=="pending-cancel" || refocused;
    const bool modeGate=mode=="mode-deferred";
    const bool idle=policyCase ? !policyComposing :
        mode=="idle-cycle" || remapped || mode=="idle-unassigned" || shiftedTrigger || modeGate;
    const bool pending=mode=="pending-compose" || mode=="pending-clear" || following || cancelled || nativePrefix;
    const bool clear=mode=="pending-clear" || mode=="pending-unassigned" || offFollowing;
    const bool henkan=policyCase ? mode.find("-henkan")!=std::string::npos :
        mode=="compose-henkan" || remapped;
    const auto sym=henkan ? FcitxKey_Henkan : FcitxKey_Muhenkan;
    auto empty=[] { return integers({1,0,0,0,0,0,0,0,0,0}); };
    Mock mock([=](int fd) {
        for (auto type : {Create,Focus}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"trigger activation request order");
            writeBytes(fd,response(q,Snapshot,empty()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        if (modeGate) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==AuxGet,"conversion trigger must wait behind initial mode readback");
            writeBytes(fd,inputModeReply(q,false));
            writeBytes(fd,response(q,Snapshot,empty()));
            writeBytes(fd,response(q,Done,integers({0})));
            answerDefaultCharacterTypeReadback(fd);
        }
        if (!idle) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Key && u32(q.data()+20)=='A',"trigger seed key");
            if (pending) usleep(30000);
            writeBytes(fd,response(q,Snapshot,state()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        if (clear) {
            auto q=readFrame(fd); check(u32(q.data()+8)==Key && u32(q.data()+20)==10,"trigger preceding Enter");
            writeBytes(fd,response(q,Commit,text({'x'})));
            writeBytes(fd,response(q,Snapshot,empty()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        if (blocked) {
            // Choice 3 consumes both halves while composition is active.
        } else if (unassigned) {
            // A Fcitx-global-only policy must not fall through to ATOK when
            // the global key is unassigned; the engine forwards the pair to
            // the focused application.
        } else if (policyCase
                       ? (policyGlobal && mode.find("muhenkan")!=std::string::npos)
                       : (idle || clear || cancelled)) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Focus && (u32(q.data()+20)==0 || refocused),
                  "empty conversion trigger must retain Fcitx deactivation");
            writeBytes(fd,response(q,Done,integers({0})));
            if (refocused && u32(q.data()+20)==0) {
                auto focus=readFrame(fd);
                check(u32(focus.data()+8)==Focus && u32(focus.data()+20)==1,
                      "refocus must not replay old conversion or following keys");
                writeBytes(fd,response(focus,Snapshot,empty()));
                writeBytes(fd,response(focus,Done,integers({0})));
            }
        } else if (policyAtok || (!policyCase && !idle)) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Key && u32(q.data()+20)==(henkan ? 0x1cu : 0x1du) &&
                  u32(q.data()+24)==uint32_t(sym) && u32(q.data()+28)==0,
                  "composing trigger must reach LE exactly once with IIIMF code/keyChar");
            if (following) writeBytes(fd,response(q,Forward,integers({henkan ? 0x1cu : 0x1du,uint32_t(sym),0})));
            writeBytes(fd,response(q,Snapshot,policyCase && !policyComposing ? empty() : state()));
            writeBytes(fd,response(q,Done,integers({0})));
        } else if (policyGlobal) {
            // The global replay was unhandled by the configured key binding;
            // no worker KEY may be generated.
        } else {
            check(false,"conversion policy fixture reached an unmodeled route");
        }
        if (following && !offFollowing) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==Key && u32(q.data()+20)=='B',
                  "conversion decision must retain its queue position before following input");
            writeBytes(fd,response(q,Commit,text({'b'})));
            writeBytes(fd,response(q,Snapshot,empty()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        drainPredictionQueries(fd,"unexpected conversion trigger transaction or release KEY");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    if (modeGate) setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    const std::filesystem::path home=std::getenv("FCITX_CONFIG_HOME");
    std::filesystem::create_directories(home/"conf");
    { std::ofstream config(home/"conf/atokx3.conf");
      const char *policyName=policy==1 ? "AlwaysAtok" :
          policy==2 ? "IdleFcitxComposingAtok" :
          policy==3 ? "IdleFcitxComposingConsume" : "AlwaysFcitx";
      config << (henkan ? "HenkanKeyPolicy=" : "MuhenkanKeyPolicy=")
             << policyName << '\n'; }
    const auto data=home/"trigger-data";
    std::filesystem::create_directories(data/"fcitx5/addon");
    std::filesystem::create_directories(data/"fcitx5/inputmethod");
    for (const auto &addon : {"keyboard","atokx3"}) {
        std::ofstream file(data/"fcitx5/addon"/(std::string(addon)+".conf"));
        file << "[Addon]\nName=" << addon << "\nLibrary=" << addon
             << "\nType=StaticLibrary\nCategory=InputMethod\nOnDemand=False\n"
                "[Addon/Dependencies]\n0=core:5.1.19\n";
    }
    for (const auto &name : {"keyboard-us","atokx3"}) {
        std::ofstream file(data/"fcitx5/inputmethod"/(std::string(name)+".conf"));
        file << "[InputMethod]\nName=" << name << "\nAddon="
             << (std::string(name)=="atokx3" ? "atokx3" : "keyboard") << "\nLangCode=ja\n";
    }
    { std::ofstream file(home/"config");
      file << "[Hotkey]\nActivateKeys=\nDeactivateKeys=\nTriggerKeys=\nAltTriggerKeys=\n"
              "[Hotkey/ActivateKeys]\n0=" << (remapped ? "Muhenkan" : "Henkan")
           << "\n[Hotkey/DeactivateKeys]\n0=" << (unassigned ? "F7" : remapped ? "Henkan" : "Muhenkan") << '\n'; }
    setenv("FCITX_DATA_DIRS",(data/"fcitx5").c_str(),1);
    {
        TriggerTestAtokFactory atokFactory; TriggerTestKeyboardFactory keyboardFactory;
        fcitx::StaticAddonRegistry registry{{"atokx3",&atokFactory},{"keyboard",&keyboardFactory}};
        char a0[]="atok-trigger-test",a1[]="--disable=all",a2[]="--enable=atokx3,keyboard";
        char *args[]={a0,a1,a2}; optind=0;
        fcitx::Instance instance(3,args);
        instance.addonManager().registerDefaultLoader(&registry); instance.initialize();
        check(instance.addonManager().addon("atokx3",true),"trigger fixture must load its static connector addon");
        instance.inputMethodManager().refresh();
        check(instance.inputMethodManager().entry("atokx3") && instance.inputMethodManager().entry("keyboard-us"),
              "trigger fixture must load both real registered input-method entries");
        auto group=instance.inputMethodManager().currentGroup();
        group.inputMethodList().clear();
        group.inputMethodList().push_back(fcitx::InputMethodGroupItem("keyboard-us"));
        group.inputMethodList().push_back(fcitx::InputMethodGroupItem("atokx3"));
        group.setDefaultInputMethod("atokx3"); instance.inputMethodManager().setGroup(std::move(group));
        class TriggerContext : public TestContext {
            bool native_;
        public:
            TriggerContext(fcitx::InputContextManager &manager,bool native) : TestContext(manager),native_(native) {}
            const char *frontend() const override { return native_ ? "wayland" : "atok-test"; }
        };
        TriggerContext ic(instance.inputContextManager(),nativePrefix); ic.focusIn();
        check(instance.state()==1,"trigger fixture begins inactive");
        fcitx::KeyEvent on(&ic,fcitx::Key(remapped ? FcitxKey_Muhenkan : FcitxKey_Henkan));
        check(ic.keyEvent(on) && instance.state()==2 && instance.inputMethod(&ic)=="atokx3",
              "empty Henkan must activate ATOK through core global hotkey dispatch");
        check(atokFactory.engine,"global trigger must activate the actual connector engine");
        auto &engine=*atokFactory.engine;
        unsigned stage=0;
        if (modeGate) {
            fcitx::KeyEvent trigger(&ic,fcitx::Key(sym));
            check(ic.keyEvent(trigger) && instance.state()==2,"mode-deferred conversion must not switch IME before readback");
            fcitx::KeyEvent release(&ic,fcitx::Key(sym),true); ic.keyEvent(release);
            stage=2;
        }
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy()) {
                    if (stage==0 && !idle) {
                        fcitx::KeyEvent a(&ic,fcitx::Key(FcitxKey_a)); check(ic.keyEvent(a),"seed through core pipeline");
                        stage=1;
                        if (pending && !clear) {
                            fcitx::KeyEvent trigger(&ic,fcitx::Key(sym));
                            check(ic.keyEvent(trigger),"pending composition trigger accepted");
                            check(instance.state()==2,"pending trigger must not prematurely deactivate IME");
                            if (nativePrefix) {
                                fcitx::KeyEvent modifier(&ic,fcitx::Key(FcitxKey_Control_L,fcitx::KeyStates(),37),false,401);
                                check(!ic.keyEvent(modifier),"native prefix must bypass a pending conversion replay barrier");
                                fcitx::KeyEvent up(&ic,fcitx::Key(FcitxKey_Control_L,fcitx::KeyState::Ctrl,37),true,402);
                                check(!ic.keyEvent(up),"native prefix release must bypass the conversion replay barrier");
                            }
                            fcitx::KeyEvent release(&ic,fcitx::Key(sym),true); ic.keyEvent(release);
                            if (following) {
                                fcitx::KeyEvent b(&ic,fcitx::Key(FcitxKey_b));
                                check(ic.keyEvent(b),"following input accepted after conversion decision");
                            }
                            if (refocused) {
                                fcitx::KeyEvent b(&ic,fcitx::Key(FcitxKey_b));
                                check(ic.keyEvent(b),"input behind conversion is reserved before focus loss");
                            }
                            if (cancelled) ic.focusOut();
                            if (refocused) ic.focusIn();
                            stage=2;
                        }
                    } else if (stage<2) {
                        if (clear) {
                            fcitx::KeyEvent enter(&ic,fcitx::Key(FcitxKey_Return));
                            check(ic.keyEvent(enter),"Enter before trigger accepted");
                        }
                        const fcitx::KeyStates triggerModifiers=shiftedTrigger
                            ? fcitx::KeyStates(fcitx::KeyState::Shift) : fcitx::KeyStates();
                        fcitx::KeyEvent trigger(&ic,fcitx::Key(sym,triggerModifiers));
                        check(ic.keyEvent(trigger),"conversion trigger accepted through core pipeline");
                        if (!idle && (!policyCase || !policyGlobal))
                            check(instance.state()==2,"composition/pending trigger must not immediately switch IME off");
                        if (policyCase && mode.find("-repeat")!=std::string::npos) {
                            fcitx::KeyEvent repeated(&ic,fcitx::Key(sym,fcitx::KeyState::Repeat));
                            check(ic.keyEvent(repeated),"conversion-key repeat is accepted for the same policy action");
                        }
                        fcitx::KeyEvent release(&ic,fcitx::Key(sym,triggerModifiers),true); ic.keyEvent(release);
                        if (following) {
                            fcitx::KeyEvent b(&ic,fcitx::Key(FcitxKey_b,fcitx::KeyStates(),56),false,333);
                            check(ic.keyEvent(b),"following input accepted after cleared conversion decision");
                            if (offFollowing) {
                                fcitx::KeyEvent bRelease(&ic,fcitx::Key(FcitxKey_b,fcitx::KeyStates(),56),true,334);
                                check(ic.keyEvent(bRelease),"following release remains ordered after deferred IME OFF");
                            }
                        }
                        stage=2;
                    } else {
                        if (cancelled) {
                            check(ic.commits.empty() && ic.forwards.empty(),
                                  "focus-out must cancel deferred conversion press/release without leaking output");
                            ic.destroyForTest();
                            instance.eventLoop().exit(); return true;
                        }
                        const bool policyDeactivates=policyCase && policyGlobal &&
                            mode.find("muhenkan")!=std::string::npos && !unassigned;
                        const bool expectedInactive=policyCase ? policyDeactivates :
                            ((idle || clear) && !unassigned && !blocked);
                        check(instance.state()==(expectedInactive ? 1 : 2),
                              "trigger disposition must use state at its ordered queue position");
                        check(ic.commits==(clear && following && !offFollowing ? std::vector<std::string>{"x","b"} :
                              clear ? std::vector<std::string>{"x"} :
                              following ? std::vector<std::string>{"b"} : std::vector<std::string>{}),
                              "trigger routing must not synthesize a commit");
                        if (!idle && !clear && (!policyCase || policyAtok)) check(ic.releases==(following ? std::vector<bool>{false,true} : std::vector<bool>{true}),
                              "captured composing trigger release must pass once without a second LE KEY");
                        if (unassigned && !blocked) check(ic.releases==std::vector<bool>{false,true} &&
                              ic.forwards.size()==2 && ic.forwards[0].sym()==sym && ic.forwards[1].sym()==sym,
                              "unassigned conversion key must reach the app with its paired release exactly once");
                        if (shiftedTrigger) check(ic.forwards[0].states().test(fcitx::KeyState::Shift) &&
                              ic.forwards[1].states().test(fcitx::KeyState::Shift),
                              "Fcitx-unhandled modified conversion pair preserves modifiers to the application");
                        if (policyConsume) check(instance.state()==2 && ic.forwards.empty() && ic.releases.empty(),
                              "choice 3 composition consumes press/repeat/release without ATOK or application delivery");
                        if (offFollowing) {
                            check(ic.forwards.size()>=2 && ic.releases[ic.releases.size()-2]==false && ic.releases.back(),
                                  "input following deferred IME OFF must reach the application, not be lost or sent to LE");
                            for (size_t i=ic.forwards.size()-2;i<ic.forwards.size();++i)
                                check(ic.forwards[i].sym()==FcitxKey_b && ic.forwards[i].code()==56 && !ic.forwards[i].states(),
                                      "input after OFF preserves original symbol, modifiers and hardware code");
                            check(ic.forwardTimes[ic.forwardTimes.size()-2]==333 && ic.forwardTimes.back()==334,
                                  "input after OFF preserves press/release timestamps");
                        }
                        if (following && !offFollowing) check(ic.deliveryOrder==(clear ? std::vector<std::string>{"commit:x","press","release","commit:b"} :
                              std::vector<std::string>{"press","release","commit:b"}),
                              "conversion release must stay before following input output");
                        ic.destroyForTest();
                        instance.eventLoop().exit(); return true;
                    }
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop(),3000000);
    }
    unsetenv("FCITX_DATA_DIRS");
    if (modeGate) unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    mock.wait();
    std::cout << "PASS real Fcitx global conversion trigger routing " << mode << '\n';
}
void conversionPolicyConfigTest() {
    char a0[]="atok-conversion-config",a1[]="--disable=all"; char *args[]={a0,a1}; optind=0;
    fcitx::Instance instance(2,args); instance.initialize();
    Engine engine(&instance);
    auto value=[](Engine &target,const char *name) {
        fcitx::RawConfig raw; target.getConfig()->save(raw);
        auto node=raw.get(name);
        check(bool(node),"each conversion key must have an addon policy option");
        return node->value();
    };
    check(value(engine,"HenkanKeyPolicy")=="AlwaysAtok" &&
          value(engine,"MuhenkanKeyPolicy")=="AlwaysAtok",
          "both keys default to choice 1 and prioritize ATOK");
    fcitx::RawConfig description; engine.getConfig()->dumpDescription(description);
    std::ostringstream output; check(fcitx::writeAsIni(description,output),"conversion option UI description");
    const auto descriptionText=output.str();
    auto enumSectionMatches=[&](const std::string &path,const std::array<const char *,4> &values) {
        const std::string header="["+path+"]\n";
        const auto start=descriptionText.find(header);
        if (start==std::string::npos) return false;
        const auto bodyStart=start+header.size();
        const auto end=descriptionText.find("\n\n",bodyStart);
        if (end==std::string::npos) return false;
        std::string expected;
        for (size_t i=0;i<values.size();++i) {
            if (i) expected+='\n';
            expected+=std::to_string(i)+"="+values[i];
        }
        return descriptionText.substr(bodyStart,end-bodyStart)==expected;
    };
    const std::array<const char *,4> enumValues={
        "AlwaysAtok","IdleFcitxComposingAtok","IdleFcitxComposingConsume","AlwaysFcitx"};
    const std::array<const char *,4> localizedValues={
        "常にATOKを優先","未確定なしはFcitx／ありはATOK",
        "未確定なしはFcitx／ありは消費","常にFcitxを優先"};
    const bool enumMetadataCorrect=descriptionText.find("IsEnum=True")!=std::string::npos &&
        enumSectionMatches("ConnectorConfig/HenkanKeyPolicy/Enum",enumValues) &&
        enumSectionMatches("ConnectorConfig/HenkanKeyPolicy/EnumI18n",localizedValues) &&
        enumSectionMatches("ConnectorConfig/MuhenkanKeyPolicy/Enum",enumValues) &&
        enumSectionMatches("ConnectorConfig/MuhenkanKeyPolicy/EnumI18n",localizedValues);
    check(enumMetadataCorrect,
          "each conversion setting must expose exactly four ASCII enum values and four localized labels");
    fcitx::RawConfig legacy; legacy.setValueByPath("BlockIdleConversionKeys","True");
    engine.setConfig(legacy);
    check(value(engine,"HenkanKeyPolicy")=="AlwaysAtok" &&
          value(engine,"MuhenkanKeyPolicy")=="AlwaysAtok",
          "legacy boolean must not be mechanically translated to the semantically different choice 3");
    fcitx::RawConfig changed;
    changed.setValueByPath("HenkanKeyPolicy","IdleFcitxComposingConsume");
    changed.setValueByPath("MuhenkanKeyPolicy","AlwaysFcitx");
    engine.setConfig(changed);
    check(value(engine,"HenkanKeyPolicy")=="IdleFcitxComposingConsume" &&
          value(engine,"MuhenkanKeyPolicy")=="AlwaysFcitx","select independent policy 3 and policy 4");
    engine.reloadConfig();
    check(value(engine,"HenkanKeyPolicy")=="IdleFcitxComposingConsume" &&
          value(engine,"MuhenkanKeyPolicy")=="AlwaysFcitx","reload persists independent conversion policies");
    { Engine restarted(&instance);
      check(value(restarted,"HenkanKeyPolicy")=="IdleFcitxComposingConsume" &&
            value(restarted,"MuhenkanKeyPolicy")=="AlwaysFcitx","restart persists independent conversion policies"); }
    changed.setValueByPath("HenkanKeyPolicy","AlwaysAtok");
    changed.setValueByPath("MuhenkanKeyPolicy","IdleFcitxComposingAtok");
    engine.setConfig(changed); engine.reloadConfig();
    check(value(engine,"HenkanKeyPolicy")=="AlwaysAtok" &&
          value(engine,"MuhenkanKeyPolicy")=="IdleFcitxComposingAtok",
          "each key can independently select other policies");
    for (const auto *serializedValue : enumValues) {
        fcitx::RawConfig roundTrip;
        roundTrip.setValueByPath("HenkanKeyPolicy",serializedValue);
        engine.setConfig(roundTrip);
        check(value(engine,"HenkanKeyPolicy")==serializedValue,
              "each ASCII enum value must survive config serialization");
        engine.reloadConfig();
        check(value(engine,"HenkanKeyPolicy")==serializedValue,
              "each ASCII enum value must survive config reload");
    }
    fcitx::RawConfig localizedValue;
    localizedValue.setValueByPath("HenkanKeyPolicy","常にATOKを優先");
    engine.setConfig(localizedValue);
    check(value(engine,"HenkanKeyPolicy")=="AlwaysAtok",
          "localized display labels must not be accepted as serialized enum values");
    std::cout << "PASS independent conversion policy config default/save/reload/restart";
}
void engineTest() {
    Mock mock([](int fd) {
        for (auto type : {Create,Focus,Key,Key,Key,Key,Focus}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"engine request order");
            if (type==Key && u32(q.data()+20)==10) {
                // First Enter commits, second Enter is forwarded by LE.
                static unsigned enters=0;
                if (!enters++) { usleep(70000); writeBytes(fd,response(q,Commit,text({0x6f22,0x5b57}))); }
                else writeBytes(fd,response(q,Forward,integers({10,10,0})));
            } else if (type==Key && u32(q.data()+20)=='C') {
                writeBytes(fd,response(q,Forward,integers({'C','c',2})));
            } else if (type==Key) writeBytes(fd,response(q,Snapshot,state()));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"extra engine request");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
    char arg0[]="atok-test", arg1[]="--disable=all"; char *args[]={arg0,arg1};
    optind=0;
    fcitx::Instance instance(2,args); instance.initialize();
    TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn); engine.activate(entry,activation);
    TestContext second(instance.inputContextManager());
    fcitx::InputContextEvent secondActivation(&second,fcitx::EventType::InputContextFocusIn); engine.activate(entry,secondActivation);
    fcitx::KeyEvent secondKey(&second,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,secondKey);
    check(!secondKey.accepted(),"second context must pass through");
    auto key=[&](fcitx::Key raw,bool release=false) {
        fcitx::KeyEvent event(&ic,raw,release,123); engine.keyEvent(entry,event);
        check(event.accepted()&&event.filtered(),"engine must accept deferred key");
    };
    key(fcitx::Key(FcitxKey_a)); key(fcitx::Key(FcitxKey_Return));
    key(fcitx::Key(FcitxKey_c,fcitx::KeyState::Ctrl));
    key(fcitx::Key(FcitxKey_Return),true); key(fcitx::Key(FcitxKey_Return));
    bool sawPreedit=false, deactivated=false;
    auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
        [&](fcitx::EventSourceTime *timer,uint64_t) {
            if (deactivated) { instance.eventLoop().exit(); return true; }
            auto &visiblePreedit = ic.inputPanel().clientPreedit();
            if (visiblePreedit.toString()=="あ😀") {
                sawPreedit=true; check(visiblePreedit.cursor()==3,"Fcitx UTF8 cursor");
                check(visiblePreedit.size()==2 &&
                      visiblePreedit.formatAt(0).test(fcitx::TextFormatFlag::HighLight) &&
                      visiblePreedit.formatAt(1).test(fcitx::TextFormatFlag::Underline),"preedit decoration runs");
                check(ic.inputPanel().preedit().empty(),"panel preedit must remain empty in inline mode");
            }
            if (ic.forwards.size()==3) {
                check(sawPreedit && ic.commits==std::vector<std::string>({"漢字"}),"real commit route");
                check(ic.forwards[0].sym()==FcitxKey_c && ic.forwards[0].states().test(fcitx::KeyState::Ctrl),"shortcut ordering");
                check(ic.releases==std::vector<bool>({false,true,false}),"release/FORWARD no duplicate");
                auto count=ic.commits.size(); ic.focusOut();
                fcitx::InputContextEvent deactivation(&ic,fcitx::EventType::InputContextFocusOut);
                engine.deactivate(entry,deactivation);
                check(ic.commits.size()==count,"unfocus must not synthesize commit");
                check(ic.inputPanel().clientPreedit().empty(),"unfocus must clear client preedit");
                deactivated=true; timer->setNextInterval(20000); timer->setOneShot(); return true;
            }
            timer->setNextInterval(5000); timer->setOneShot(); return true;
        });
    run(instance.eventLoop());
    fcitx::KeyEvent afterReset(&ic,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,afterReset);
    check(!afterReset.accepted(),"inactive engine must pass through");
    }
    mock.wait();
    std::cout << "PASS headless Fcitx context: inline preedit / commit / ordered passthrough / FORWARD / unfocus / reset\n";
}
void lateReplyTest(bool resetPending=false) {
    Mock mock([resetPending](int fd) {
        auto types=resetPending ? std::vector<uint32_t>{Create,Focus,Key,Focus,State,Destroy} :
                                  std::vector<uint32_t>{Create,Focus,Key,Destroy};
        for (auto type : types) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"late reply request order");
            if (type==Key) { usleep(70000); writeBytes(fd,response(q,Commit,text({0x3042}))); }
            writeBytes(fd,response(q,Done,integers({0})));
        }
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"extra late reply request");
    });
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    {
        char arg0[]="atok-test", arg1[]="--disable=all"; char *args[]={arg0,arg1};
        optind=0;
        fcitx::Instance instance(2,args); instance.initialize(); Engine engine(&instance);
        auto ic=std::make_unique<TestContext>(instance.inputContextManager()); ic->focusIn();
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(ic.get(),fcitx::EventType::InputContextFocusIn); engine.activate(entry,activation);
        fcitx::KeyEvent event(ic.get(),fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,event);
        if (resetPending) engine.reset(entry,activation);
        auto destroy=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+10000,1,
            [&](fcitx::EventSourceTime *,uint64_t) { ic.reset(); return true; });
        auto finish=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+120000,1,
            [&](fcitx::EventSourceTime *,uint64_t) { check(!engine.busy(),"DESTROY must complete"); instance.eventLoop().exit(); return true; });
        run(instance.eventLoop());
    }
    mock.wait(); std::cout << "PASS context destroyed before COMMIT / late output ignored; resetPending=" << resetPending << '\n';
}
Bytes candidateState(uint32_t start=0, bool visible=true) {
    uint32_t count=start ? 3 : 9;
    uint32_t current=start ? 1 : 2;
    Bytes data=integers({1,uint32_t(visible),12,start+current,count,current,start,1});
    auto preedit=text({'a'}); data.insert(data.end(),preedit.begin(),preedit.end());
    for (uint32_t i=0; i<count; ++i) {
        auto value=text({uint16_t('a'+start+i)}); data.insert(data.end(),value.begin(),value.end());
    }
    auto feedback=integers({1,1}); data.insert(data.end(),feedback.begin(),feedback.end());
    for (uint32_t i=0;i<count;++i) {
        auto comment=text({'n','o','t','e',0xd83d,0xde00});
        data.insert(data.end(),comment.begin(),comment.end());
    }
    return data;
}
Bytes snapshotWithFlags(Bytes state, std::initializer_list<uint32_t> flags) {
    put(state,2); put(state,flags.size());
    for (auto flag : flags) put(state,flag);
    return state;
}
void candidateTest() {
    Mock mock([](int fd) {
        for (unsigned step=0; step<8; ++step) {
            auto q=readFrame(fd);
            auto type=std::array<uint32_t,8>{Create,Focus,Key,Lookup,Lookup,Lookup,Key,Focus}[step];
            check(u32(q.data()+8)==type,"candidate request order / stale callback sent a request");
            if (type==Lookup) {
                auto action=step==3 ? 6u : step==4 ? 7u : 1u;
                check(u32(q.data()+20)==action && u32(q.data()+24)==(step==5 ? 3u : 0u),
                      "candidate action / global ordinal");
                usleep(20000);
            }
            if (step==5) writeBytes(fd,response(q,Commit,text({'c'})));
            if (step==0) {
                writeBytes(fd,response(q,Snapshot,snapshotWithFlags(candidateState(0,true),
                    {0,3,0,0,0,2,0,0,0})));
            } else if (step<=2) {
                writeBytes(fd,response(q,Snapshot,snapshotWithFlags(candidateState(0,true),
                    {0,3,0,0,0,2,0,0,0})));
            } else writeBytes(fd,response(q,Snapshot,candidateState(step==3 ? 9 : 0,step<5)));
            writeBytes(fd,response(q,Done,integers({0})));
        }
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"extra candidate request");
    });
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    std::shared_ptr<fcitx::CandidateList> retained;
    {
        char arg0[]="atok-test", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        auto engine=std::make_unique<Engine>(&instance);
        TestContext ic(instance.inputContextManager()), other(instance.inputContextManager()); ic.focusIn();
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine->activate(entry,activation);
        unsigned stage=0;
        std::shared_ptr<fcitx::CandidateList> list, first, last;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine->busy()) {
                    if (stage==0) {
                        list=ic.inputPanel().candidateList();
                        check(list && list->size()==9 && list->cursorIndex()==1 && list->label(0).toString()=="1",
                              "candidate rendering / label / cursor");
                        for (int i=0;i<list->size();++i) {
                            check(list->candidate(i).hasCustomLabel() &&
                                  list->candidate(i).customLabel().toString()==std::to_string(i+1)+". ",
                                  "candidate display label includes separation");
                        }
                        check(list->candidate(0).text().toString()=="a" &&
                              list->candidate(0).textWithComment().toString()=="a note😀",
                              "candidate text and comment stay unchanged by label spacing");
                        check(list->candidate(0).comment().toString()=="note😀","candidate comment Unicode rendering");
                        check(list->candidate(1).text().toString()=="b" &&
                              list->candidate(1).comment().toString()=="note😀 ▶＞",
                              "homonym and electronic markers retain candidate text/comment");
                        check(list->candidate(5).comment().toString()=="note😀 ＞","electronic-only marker");
                        check(list->candidate(2).comment().toString()=="note😀",
                              "unflagged candidate comment stays byte exact (no blanket marker)");
                        check(list->toPageable() && !list->toPageable()->hasPrev() && list->toPageable()->hasNext(),"first page boundaries");
                        list->candidate(0).select(&other); // A different context must never commit.
                        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a)); engine->keyEvent(entry,key);
                        list->candidate(0).select(&ic); // Stale and busy.
                    } else if (stage==1) {
                        first=ic.inputPanel().candidateList();
                        list->candidate(0).select(&ic); // Stale, even after DONE.
                        first->toPageable()->prev(); // No page before the first.
                        first->toPageable()->next(); first->candidate(0).select(&ic); // No duplicates while busy.
                    } else if (stage==2) {
                        last=ic.inputPanel().candidateList();
                        check(last && last->size()==3 && last->cursorIndex()==0 && last->candidate(0).text().toString()=="j" &&
                              last->toPageable()->hasPrev() && !last->toPageable()->hasNext(),"partial last page");
                        first->candidate(0).select(&ic); // Old page must not select a new ordinal.
                        last->toPageable()->next(); // No page after the last.
                        last->toPageable()->prev();
                    } else if (stage==3) {
                        retained=ic.inputPanel().candidateList();
                        retained->candidate(2).select(&ic); retained->candidate(2).select(&ic);
                        check(ic.commits.empty(),"click must wait for LE COMMIT");
                    } else if (stage==4) {
                        check(ic.commits==std::vector<std::string>{"c"} && !ic.inputPanel().candidateList() &&
                              ic.inputPanel().clientPreedit().toString()=="a","hide must remove cached candidates without clearing preedit");
                        retained->candidate(0).select(&ic); // Hidden page.
                        fcitx::KeyEvent secondKey(&ic,fcitx::Key(FcitxKey_a)); engine->keyEvent(entry,secondKey);
                    } else if (stage==5) {
                        ic.focusOut(); retained->toPageable()->next();
                        fcitx::InputContextEvent deactivation(&ic,fcitx::EventType::InputContextFocusOut);
                        engine->deactivate(entry,deactivation);
                    } else if (stage==6) {
                        engine.reset();
                        retained->candidate(0).select(&ic); retained->toPageable()->next(); // Safe after engine destruction.
                        instance.eventLoop().exit(); return true;
                    }
                    ++stage;
                }
                timer->setNextInterval(1000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    retained->candidate(0).select(nullptr);
    retained->toPageable()->next(); // Both the context and engine have been destroyed.
    mock.wait();
    std::cout << "PASS candidate list / click LE commit / paging / hidden cache / stale, busy, wrong-context and lifetime guards\n";
}
Bytes candidatePolicyReply(uint32_t token,bool alphabet) {
    Bytes aux=integers({4,7,3,7,3,0x04300003,token,1,0,1});
    for (const Bytes &field : {text({0x5165,0x529b,0x30fb,0x5909,0x63db}),
                               text({0x5019,0x88dc,0x9078,0x629e,0x30ad,0x30fc}),
                               alphabet?text({0x82f1,0x5b57}):text({0x6570,0x5b57})})
        aux.insert(aux.end(),field.begin(),field.end());
    return aux;
}
void candidateKeyGenerationEngineTest() {
    char arg0[]="atok-candidate-key-generation",arg1[]="--disable=all";
    char *args[]={arg0,arg1}; optind=0;
    fcitx::Instance instance(2,args); instance.initialize();
    TestContext ic(instance.inputContextManager()); ic.focusIn();
    Engine engine(&instance);
    constexpr uint32_t session=42;
    constexpr uint64_t epoch=7;
    Request request{AuxGet,session,{},epoch};
    request.candidateKeyQuery=true;
    request.candidateKeyGeneration=4;
    request.candidateKeyInputGeneration=1;
    EngineQuarantineTestAccess::prepareCandidateKeyReply(engine,ic,session,epoch,1);
    Reply aux; aux.type=AuxReply; aux.session=session; aux.request=11;
    aux.opaqueBytes=candidatePolicyReply(30,true);
    EngineQuarantineTestAccess::candidateKeyReply(engine,request,aux);

    // Model an ordinary key arriving while the AUX readback is outstanding.
    EngineQuarantineTestAccess::setCandidateInputGeneration(engine,2);
    Reply stale; stale.type=Snapshot; stale.session=session; stale.request=11;
    stale.state=decode(response(encode({AuxGet,session,{}},11),Snapshot,candidateState())).state;
    EngineQuarantineTestAccess::candidateKeyReply(engine,request,stale);
    Reply done; done.type=Done; done.session=session; done.request=11;
    EngineQuarantineTestAccess::candidateKeyReply(engine,request,done);
    check(EngineQuarantineTestAccess::candidateKeyAlphabet(engine),
          "valid candidate-key setting must apply after an intervening ordinary key");
    check(!ic.inputPanel().candidateList(),
          "pre-key AUX snapshot must not redraw candidates after input generation changes");

    // A fresh snapshot may now be redrawn with the just-applied setting.
    EngineQuarantineTestAccess::prepareCandidateKeyReply(engine,ic,session,epoch,2);
    Request currentRequest=request; currentRequest.candidateKeyInputGeneration=2;
    Reply currentAux=aux; currentAux.request=14;
    Reply currentSnapshot=stale; currentSnapshot.request=14;
    EngineQuarantineTestAccess::candidateKeyReply(engine,currentRequest,currentAux);
    EngineQuarantineTestAccess::candidateKeyReply(engine,currentRequest,currentSnapshot);
    Reply currentDone=done; currentDone.request=14;
    EngineQuarantineTestAccess::candidateKeyReply(engine,currentRequest,currentDone);
    auto rendered=ic.inputPanel().candidateList();
    check(rendered && rendered->size()==9 && rendered->label(0).toString()=="A",
          "current snapshot must render using the newly applied candidate-key setting");

    // A transient failure must not erase the last successfully read setting.
    EngineQuarantineTestAccess::prepareCandidateKeyReply(engine,ic,session,epoch,2);
    EngineQuarantineTestAccess::setCandidateKeyAlphabet(engine,true);
    Request failedRequest{AuxGet,session,{},epoch};
    failedRequest.candidateKeyQuery=true; failedRequest.candidateKeyGeneration=4;
    failedRequest.candidateKeyInputGeneration=2;
    Reply failed; failed.type=Done; failed.session=session; failed.request=12; failed.code=1;
    EngineQuarantineTestAccess::candidateKeyReply(engine,failedRequest,failed);
    check(EngineQuarantineTestAccess::candidateKeyAlphabet(engine),
          "failed temporary readback must preserve the known candidate-key setting");

    // Old session/epoch replies remain rejected even though input generation
    // is intentionally no longer part of setting-value applicability.
    EngineQuarantineTestAccess::prepareCandidateKeyReply(engine,ic,session,epoch,2);
    Request oldSession=failedRequest; oldSession.session=session+1;
    Reply oldValue=aux; oldValue.session=session+1; oldValue.request=13;
    EngineQuarantineTestAccess::candidateKeyReply(engine,oldSession,oldValue);
    check(EngineQuarantineTestAccess::candidateKeyIsPending(engine) &&
          !EngineQuarantineTestAccess::candidateKeyAlphabet(engine),
          "old-session AUX reply must be ignored");
    Request oldEpoch=failedRequest; oldEpoch.epoch=epoch-1;
    oldValue.session=session;
    EngineQuarantineTestAccess::candidateKeyReply(engine,oldEpoch,oldValue);
    check(EngineQuarantineTestAccess::candidateKeyIsPending(engine) &&
          !EngineQuarantineTestAccess::candidateKeyAlphabet(engine),
          "old-epoch AUX reply must be ignored");
    std::cout<<"PASS candidate-key setting generation, stale snapshot, failure retention, session/epoch guards\n";
}
void auxEngineCoexistenceTest() {
    Mock mock([](int fd) {
        auto done=[&](const Bytes &q,uint32_t code=0) { writeBytes(fd,response(q,Done,integers({code}))); };
        auto next=[&]() { auto frame=readFrame(fd); while(u32(frame.data()+8)==State) {
            writeBytes(fd,responseSession(frame,Snapshot,u32(frame.data()+16),candidateState(0,true))); done(frame); frame=readFrame(fd);
        } return frame; };
        auto q=next(); check(u32(q.data()+8)==Create&&u32(q.data()+16)==1,"input session CREATE first"); done(q);
        q=next(); check(u32(q.data()+8)==Focus&&u32(q.data()+16)==1,"input FOCUS only");
        writeBytes(fd,responseSession(q,Snapshot,1,candidateState(0,true))); done(q);
        q=next(); check(u32(q.data()+8)==Key&&u32(q.data()+16)==1,"input key before GUI");
        writeBytes(fd,responseSession(q,Snapshot,1,candidateState(0,true))); done(q);
        q=next(); check(u32(q.data()+8)==Create&&u32(q.data()+16)==2,"GUI context allocated from shared ID sequence"); done(q);
        q=next(); check(u32(q.data()+8)==AuxGet&&u32(q.data()+16)==2,"GUI AUX GET targets GUI worker session");
        auto auxReply=integers({4,1,1,0x1234});
        auto utf16=text({0x3042}); auxReply.insert(auxReply.end(),utf16.begin(),utf16.end());
        Bytes events=responseSession(q,AuxReply,2,auxReply);
        auto stateFrame=responseSession(q,Snapshot,2,candidateState(0,true)); events.insert(events.end(),stateFrame.begin(),stateFrame.end());
        auto doneFrame=responseSession(q,Done,2,integers({0})); events.insert(events.end(),doneFrame.begin(),doneFrame.end()); writeBytes(fd,events);
        q=next(); check(u32(q.data()+8)==AuxGet&&u32(q.data()+16)==2,"second AUX GET remains on GUI worker session");
        auto error=responseSession(q,Error,2,integers({1})); writeBytes(fd,error); done(q,1);
        q=next(); check(u32(q.data()+8)==Destroy&&u32(q.data()+16)==2,"GUI destroy only"); done(q);
        q=next(); check(u32(q.data()+8)==Key&&u32(q.data()+16)==1,"input continues after GUI close");
        writeBytes(fd,responseSession(q,Commit,1,text({'o','k'}))); done(q);
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"GUI lifecycle must not STOP/destroy input worker");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    const auto auxPath=mock.directory+"/aux.sock"; setenv("ATOK_AUX_SOCKET",auxPath.c_str(),1);
    {
        char arg0[]="atok-aux-engine",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn); engine.activate(entry,activation);
        unsigned stage=0; pid_t guiChild=-1;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (stage==0 && !engine.busy()) {
                    fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,key); check(key.accepted(),"initial input key accepted"); stage=1;
                } else if (stage==1 && !engine.busy()) {
                    check(ic.hasFocus() && ic.inputPanel().clientPreedit().toString()=="a" && ic.inputPanel().candidateList(),
                          "input preedit/candidates established before GUI");
                    guiChild=fork(); check(guiChild>=0,"fork GUI mock");
                    if (!guiChild) {
                        try {
                            int gui=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0); check(gui>=0,"GUI socket");
                            sockaddr_un address{}; address.sun_family=AF_UNIX; std::strcpy(address.sun_path,auxPath.c_str());
                            check(connect(gui,reinterpret_cast<sockaddr *>(&address),sizeof(address))==0,"GUI service connect");
                            auto request=[&](uint32_t type,uint32_t id,uint32_t sid,const Bytes &payload=Bytes{}) { writeBytes(gui,encode({type,sid,payload},id)); };
                            auto expect=[&](uint32_t id,uint32_t type,uint32_t sid) { auto r=decode(readFrame(gui)); check(r.request==id&&r.type==type&&r.session==sid,"GUI reply mapping"); return r; };
                            request(Create,1,1); expect(1,Done,1);
                            Bytes batch=encode({Create,2,{}},2), f1=encode({Focus,1,integers({1})},3), f2=encode({Focus,2,integers({1})},4);
                            batch.insert(batch.end(),f1.begin(),f1.end()); batch.insert(batch.end(),f2.begin(),f2.end()); writeBytes(gui,batch);
                            expect(2,Done,2); expect(3,Done,1); expect(4,Done,2);
                            const Bytes get=integers({4,5,0,5,0,0xff200006,0,0});
                            request(AuxGet,5,2,get); expect(5,AuxReply,2); expect(5,Done,2);
                            request(AuxGet,6,2,get); auto failed=expect(6,Error,2); check(failed.code==1,"worker AUX error remains GUI-local");
                            expect(6,Done,2);
                            request(AuxGet,7,2,integers({4,5,0,5,0,0x04200004,0,0})); expect(7,Error,2); expect(7,Done,2);
                            request(Key,8,2,integers({65,97,0})); expect(8,Error,2); expect(8,Done,2);
                            request(Destroy,9,1); expect(9,Done,1);
                            request(Destroy,10,2); expect(10,Done,2);
                            close(gui); _exit(0);
                        } catch (const std::exception &e) { std::cerr<<"GUI mock: "<<e.what()<<'\n'; _exit(2); }
                    }
                    stage=2;
                } else if (stage==2) {
                    int status=0; auto waited=waitpid(guiChild,&status,WNOHANG);
                    if (waited==guiChild) {
                        check(WIFEXITED(status)&&WEXITSTATUS(status)==0,"GUI mock requests/replies passed");
                        check(ic.hasFocus() && ic.inputPanel().clientPreedit().toString()=="a" && ic.inputPanel().candidateList(),
                              "AUX requests preserve input focus/preedit/candidates");
                        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_b)); engine.keyEvent(entry,key); check(key.accepted(),"input after GUI close accepted"); stage=3;
                    }
                } else if (stage==3 && !engine.busy()) {
                    check(ic.commits==std::vector<std::string>({"ok"}),"actual worker commit remains input-owned");
                    check(ic.hasFocus(),"GUI metadata focus never stole Fcitx input focus");
                    instance.eventLoop().exit(); return true;
                }
                timer->setNextInterval(1000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop(),8000000);
    }
    unsetenv("ATOK_AUX_SOCKET"); mock.wait();
    std::cout << "PASS Engine/AuxService coexistence: input focus/preedit/candidates survive GUI AUX GET, GUI errors, close, and input commit\n";
}
void connectorConfigTest() {
    char temp[]="/tmp/opencode/atok-keymap-XXXXXX";
    const char *dir=mkdtemp(temp); check(dir,"keymap temp directory");
    std::string custom=std::string(dir)+"/custom.xkb";
    std::ifstream input(ATOK_TEST_KANA_TEMPLATE);
    std::string data((std::istreambuf_iterator<char>(input)),{});
    check(!data.empty(),"custom keymap template exists");
    KanaLayout templateLayout; std::string error;
    check(templateLayout.loadFile(ATOK_TEST_KANA_TEMPLATE,error),"template compiles");
    auto insert=data.find("// Example:"); check(insert!=std::string::npos,"template insertion point");
    data.insert(insert,"replace key <AC01> { [ kana_KA ] };\n");
    { std::ofstream out(custom); out << data; }
    KanaLayout layout;
    check(layout.loadFile(custom,error),"custom keymap compiles");
    check((*layout.map(fcitx::Key(FcitxKey_a,fcitx::KeyStates{},38)))[1]==0xff76,"custom A -> ka");
    const std::string fragment=
        "// xkb_keymap { is only a comment\n"
        "// xkb_symbols \"unused\" { }\n"
        "partial alphanumeric_keys xkb_symbols \"kana\" {\n"
        "include \"jp(kana)\"\n"
        "key <AC01> { [ kana_KA, kana_KA ] };\n"
        "key <TLDE> { [ voicedsound, voicedsound ] };\n"
        "key <BKSL> { [ kana_RO, kana_RO ] };\n"
        "};\n";
    { std::ofstream out(custom); out << fragment; }
    check(layout.loadFile(custom,error),"standalone named symbols section compiles");
    check((*layout.map(fcitx::Key(FcitxKey_a,fcitx::KeyStates{},38)))[1]==0xff76,"symbols A -> ka");
    check(*layout.map(fcitx::Key(FcitxKey_grave,fcitx::KeyStates{},49))==
          std::array<uint32_t,3>{192,0xff9e,0},"US grave-position dakuten");
    check((*layout.map(fcitx::Key(FcitxKey_backslash,fcitx::KeyStates{},51)))[1]==0xff9b,"US backslash-position ro");
    auto special=fragment;
    special.insert(special.rfind("};"),
        "key <AC04> { [ kana_HA, U308E ] };\n"
        "key <AB04> { [ kana_HI, U3090 ] };\n"
        "key <BKSL> { [ kana_HE, U3091 ] };\n"
        "key <AD05> { [ kana_KA, U30F5 ] };\n"
        "key <TLDE> { [ grave, asciitilde ] };\n");
    { std::ofstream out(custom); out << special; }
    check(layout.loadFile(custom,error),"extended custom kana symbols compile");
    for (auto [code,character] : {std::pair{41u,0x30eeu}, {55u,0x30f0u}, {51u,0x30f1u}, {28u,0x30f5u}, {49u,0x7eu}}) {
        auto key=layout.map(fcitx::Key(FcitxKey_a,fcitx::KeyState::Shift,code));
        check(key && (*key)[1]==character,"extended Shift kana or tilde wire character");
    }
    check((*layout.map(fcitx::Key(FcitxKey_grave,fcitx::KeyStates{},49)))[1]=='`',"custom grave ASCII for LE width conversion");
    // Custom kana layouts may place printable ASCII symbols on shifted levels.
    // These must keep the base key code for the LE, not fall through unshifted.
    const std::string symbolFragment=
        "partial alphanumeric_keys xkb_symbols \"kana\" {\n"
        "include \"jp(kana)\"\n"
        "key <AE04> { [ kana_U, dollar ] };\n"
        "key <AC11> { [ kana_KE, quotedbl ] };\n"
        "key <AE12> { [ kana_HE, asciitilde ] };\n"
        "};\n";
    { std::ofstream out(custom); out << symbolFragment; }
    check(layout.loadFile(custom,error),"custom kana symbol layout compiles");
    auto kanaDollar=layout.map(fcitx::Key(FcitxKey_dollar,fcitx::KeyState::Shift,13));
    check(kanaDollar && (*kanaDollar)[0]==52 && (*kanaDollar)[1]=='$' && (*kanaDollar)[2]==1,
          "custom kana dollar uses the digit base key");
    auto kanaQuote=layout.map(fcitx::Key(FcitxKey_quotedbl,fcitx::KeyState::Shift,48));
    check(kanaQuote && (*kanaQuote)[1]=='"' && (*kanaQuote)[2]==1,
          "custom kana quotedbl keeps shift and character");
    auto kanaTilde=layout.map(fcitx::Key(FcitxKey_asciitilde,fcitx::KeyState::Shift,21));
    check(kanaTilde && (*kanaTilde)[1]=='~' && (*kanaTilde)[2]==1,
          "custom kana asciitilde keeps shift and character");
    { std::ofstream out(custom); out << fragment; }
    check(layout.loadFile(custom,error),"restore base symbols test");
    check(!layout.loadFile("relative.xkb",error),"reject relative path");
    check(!layout.loadFile(std::string(dir)+"/missing.xkb",error),"reject missing file");
    auto invalid=std::string(dir)+"/invalid.xkb";
    { std::ofstream out(invalid); out << "invalid"; }
    check(!layout.loadFile(invalid,error),"reject invalid syntax");
    { std::ofstream out(invalid,std::ios::binary); out.write("bad\0map",7); }
    check(!layout.loadFile(invalid,error),"reject embedded NUL");
    { std::ofstream out(invalid); out << std::string(1048577,' '); }
    check(!layout.loadFile(invalid,error),"reject oversized keymap");
    auto fifo=std::string(dir)+"/fifo.xkb"; check(mkfifo(fifo.c_str(),0600)==0,"test FIFO");
    check(!layout.loadFile(fifo,error),"reject FIFO without blocking"); unlink(fifo.c_str());
    auto groups=data;
    groups.replace(groups.find("pc+jp(kana)+inet(evdev)"),std::strlen("pc+jp(kana)+inet(evdev)"),"pc+jp(kana)+us:2+inet(evdev)");
    { std::ofstream out(invalid); out << groups; }
    check(!layout.loadFile(invalid,error),"reject multiple layout groups");
    { std::ofstream out(invalid); out << fragment << fragment; }
    check(!layout.loadFile(invalid,error),"reject ambiguous multiple symbols sections");
    { std::ofstream out(invalid); out << "invalid"; }
    check((*layout.map(fcitx::Key(FcitxKey_a,fcitx::KeyStates{},38)))[1]==0xff76,"invalid keymap retains last working layout");
    char arg0[]="atok-config-test",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    {
        fcitx::Instance instance(2,args); instance.initialize(); Engine engine(&instance);
        auto current=[&] {
            fcitx::RawConfig raw; engine.getConfig()->save(raw);
            auto node=raw.get("KanaKeymap"); check(bool(node),"Fcitx kana option exported"); return node->value();
        };
        fcitx::RawConfig description; engine.getConfig()->dumpDescription(description);
        std::ostringstream output; check(fcitx::writeAsIni(description,output),"native configuration description");
        check(output.str().find("KanaMode")==std::string::npos &&
              output.str().find("KanaKeymap")!=std::string::npos &&
              output.str().find("カナ漢入力用XKB")!=std::string::npos,"native UI kana mode and keymap options exported");
        check(current().empty(),"default standard layout");
        fcitx::RawConfig legacy; legacy.setValueByPath("KanaMode","True");
        legacy.setValueByPath("KanaKeymap","");
        engine.setConfig(legacy);
        check(current().empty(),"legacy KanaMode setting ignored");
        fcitx::RawConfig raw; raw.setValueByPath("KanaKeymap",custom);
        engine.setConfig(raw); check(current()==custom,"Fcitx setConfig");
        engine.reloadConfig(); check(current()==custom,"Fcitx persisted reload");
        {
            Engine restarted(&instance); fcitx::RawConfig saved; restarted.getConfig()->save(saved);
            check(saved.get("KanaKeymap")->value()==custom,"new engine restores Fcitx option");
        }
        raw.setValueByPath("KanaKeymap",invalid); engine.setConfig(raw);
        check(current()==invalid,"invalid Fcitx setting falls back and is persisted");
        engine.reloadConfig(); check(current()==invalid,"invalid persisted path is restored without retaining old layout");
        raw.setValueByPath("KanaKeymap",""); engine.setConfig(raw);
        check(current().empty(),"restore standard through Fcitx");
    }
    unlink(custom.c_str()); unlink(invalid.c_str()); rmdir(dir);
    std::cout << "PASS Fcitx native connector config / custom template / validation / save-reload-restart / standard restore\n";
}
void kanaStartupTest(bool kana,bool custom=false,bool invalid=false) {
    std::string originalConfigHome=std::getenv("FCITX_CONFIG_HOME") ? std::getenv("FCITX_CONFIG_HOME") : "";
    setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    Mock mock([&](int fd) {
        auto q=readFrame(fd); check(u32(q.data()+8)==Create,"startup CREATE");
        writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd); check(u32(q.data()+8)==Focus,"startup FOCUS");
        writeBytes(fd,response(q,Snapshot,state())); writeBytes(fd,response(q,Done,integers({0})));
        q=readFrame(fd); check(u32(q.data()+8)==AuxGet,"automatic mode readback before first key");
        check(u32(q.data()+40)==0x04200003,"mode readback is read-only");
        writeBytes(fd,inputModeReply(q,kana)); writeBytes(fd,response(q,Done,integers({0})));
        answerDefaultCharacterTypeReadback(fd);
        q=readFrame(fd); check(u32(q.data()+8)==Key,"startup physical KEY");
        check(u32(q.data()+20)=='A' &&
              u32(q.data()+24)==(kana ? (custom && !invalid ? 0xff76u : 0xff81u) : uint32_t('a')),
              "readback mode maps first key");
        writeBytes(fd,response(q,Done,integers({0})));
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"startup extra request");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    auto testConfig=mock.directory+"/config"; check(mkdir(testConfig.c_str(),0700)==0,"kana test config directory");
    setenv("FCITX_CONFIG_HOME",testConfig.c_str(),1);
    char arg0[]="atok-test",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    {
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); Engine engine(&instance); ic.focusIn();
        fcitx::RawConfig customConfig;
        if (custom) {
            std::ifstream input(ATOK_TEST_KANA_TEMPLATE);
            std::string data((std::istreambuf_iterator<char>(input)),{});
            data.insert(data.find("// Example:"),"replace key <AC01> { [ kana_KA ] };\n");
            auto path=mock.directory+"/custom.xkb";
            { std::ofstream out(path); out << data; }
            customConfig.setValueByPath("KanaKeymap",path);
        } else if (invalid) {
            customConfig.setValueByPath("KanaKeymap",mock.directory+"/missing.xkb");
        }
        engine.setConfig(customConfig);
        if (custom && invalid) {
            fcitx::RawConfig broken; broken.setValueByPath("KanaKeymap",mock.directory+"/missing.xkb");
            engine.setConfig(broken);
        }
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        unsigned stage=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy() && stage==0) {
                    fcitx::KeyEvent event(&ic,fcitx::Key(FcitxKey_a,fcitx::KeyStates{},38));
                    engine.keyEvent(entry,event); check(event.accepted(),"startup key accepted"); stage=1;
                } else if (!engine.busy() && stage==1) { instance.eventLoop().exit(); return true; }
                timer->setNextInterval(1000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
        if (custom) unlink((mock.directory+"/custom.xkb").c_str());
    }
    setenv("FCITX_CONFIG_HOME",originalConfigHome.c_str(),1);
    unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    fcitx::RawConfig resetConfig;
    resetConfig.setValueByPath("KanaKeymap","");
    check(fcitx::safeSaveAsIni(resetConfig,"conf/atokx3.conf"),"restore isolated test kana config");
    mock.wait();
    std::cout << "PASS ATOK mode readback before first physical key; kana=" << kana << " custom=" << custom << " invalid=" << invalid << '\n';
}
void securityTest() {
    Mock mock([](int) {});
    fcitx::EventLoop loop; unsigned failures=0;
    AsyncClient client(loop,[](const Request &,const Reply &) {},[&](const std::string &) { ++failures; });
    chmod(mock.directory.c_str(),0755);
    check(!client.connect(mock.path) && failures==1,"public socket parent must be rejected");
    chmod(mock.directory.c_str(),0700); chmod(mock.path.c_str(),0666);
    check(!client.connect(mock.path) && failures==2,"public socket must be rejected");
    check(!client.connect("relative.sock") && failures==3,"relative socket must be rejected");
    std::cout << "PASS private-directory / socket-mode / absolute-path validation\n";
}
void realResetTest(const char *socket) {
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",socket,1);
    char arg0[]="atok-reset-real", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    fcitx::Instance instance(2,args); instance.initialize();
    TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
    engine.activate(entry,activation);
    auto key=[&](fcitx::KeySym sym) {
        fcitx::KeyEvent event(&ic,fcitx::Key(sym)); engine.keyEvent(entry,event);
        check(event.accepted(),"real reset connection lost");
    };
    auto type=[&](const std::string &word) { for (unsigned char c:word) key(static_cast<fcitx::KeySym>(c)); };
    unsigned stage=0, test=0; std::string expected;
    auto resetAndReturn=[&] {
        engine.reset(entry,activation); engine.reset(entry,activation);
        ic.focusOut();
        fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
        engine.deactivate(entry,out);
        ic.focusIn(); engine.activate(entry,activation);
        type("hashi"); key(FcitxKey_space); // Input arrives before STATE/Escape completes.
        stage=4;
    };
    auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+10000,1,
        [&](fcitx::EventSourceTime *timer,uint64_t) {
            if (!engine.busy()) {
                if (stage==0) {
                    type(test==3 ? "watashihanihongowonyuuryokushimasu" : "kanji");
                    if (test>=1) key(FcitxKey_space);
                    if (test>=2) key(FcitxKey_space);
                    stage=1;
                    if (test>=4) {
                        if (test==4) key(FcitxKey_Return); // Pending old COMMIT must not reach new focus.
                        resetAndReturn();
                    }
                } else if (stage==1) {
                    check(!ic.inputPanel().clientPreedit().empty(),"real reset initial inline composition");
                    resetAndReturn();
                } else if (stage==4) {
                    check(ic.commits.size()==test && ic.forwards.empty(),"old output / internal Escape leaked");
                    expected=ic.inputPanel().clientPreedit().toString(); check(!expected.empty(),"reinput after reset");
                    check(expected=="橋" || expected=="箸","old reading must not mix into immediate reinput");
                    key(FcitxKey_Return); stage=5;
                } else {
                    check(ic.commits.size()==test+1 && ic.commits.back()==expected && ic.forwards.empty(),"reinput LE commit once");
                    std::cout << "PASS real inline reset case=" << test << " / duplicate reset / unfocus / refocus / commit=" << expected << '\n';
                    if (++test==6) instance.eventLoop().exit();
                    else stage=0;
                }
            }
            timer->setNextInterval(10000); timer->setOneShot(); return true;
        });
    run(instance.eventLoop());
}
void realHomonymCasesTest(const char *socket) {
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",socket,1);
    char arg0[]="atok-homonym-test", arg1[]="--disable=all"; char *args[]={arg0,arg1};
    optind=0;
    fcitx::Instance instance(2,args); instance.initialize(); Engine engine(&instance);
    auto ic=std::make_unique<TestContext>(instance.inputContextManager()); ic->focusIn();
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(ic.get(),fcitx::EventType::InputContextFocusIn); engine.activate(entry,activation);
    auto key=[&](fcitx::KeySym sym,fcitx::KeyStates modifiers=fcitx::KeyStates()) {
        fcitx::KeyEvent event(ic.get(),fcitx::Key(sym,modifiers)); engine.keyEvent(entry,event);
        check(event.filtered()&&event.accepted(),"real worker unavailable / key not accepted");
    };
    auto convert=[&](const std::string &word) {
        for(unsigned char c:word) key(static_cast<fcitx::KeySym>(c));
        key(FcitxKey_space);key(FcitxKey_space);
    };
    const std::vector<std::pair<std::string,std::string>> cases={{"toru","執"},{"ijou","以上"}};
    size_t caseIndex=0;unsigned stage=0,moves=0,pages=0;
    convert(cases[caseIndex].first);
    auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+10000,1,
        [&](fcitx::EventSourceTime *event,uint64_t) {
            if(!engine.busy()) {
                if(stage==0) {
                    auto list=ic->inputPanel().candidateList();
                    check(list&&list->size()>0,"real homonym candidate list missing");
                    const auto reading=ic->inputPanel().clientPreedit().toString();
                    std::cout << "REAL homonym reading=" << cases[caseIndex].first << " preedit=" << reading
                              << " target=" << cases[caseIndex].second << '\n';
                    bool targetOnPage=false;
                    for(int i=0;i<list->size();++i) {
                        const auto candidate=list->candidate(i).text().toString();
                        std::cout << "REAL homonym candidate=" << candidate << '\n';
                        targetOnPage|=candidate==cases[caseIndex].second;
                    }
                    const int cursor=list->cursorIndex();
                    check(cursor>=0&&cursor<list->size(),"real homonym candidate cursor invalid");
                    if(list->candidate(cursor).text().toString()==cases[caseIndex].second) {
                        std::cout << "REAL homonym selected=" << cases[caseIndex].second
                                  << " moves=" << moves << " page=" << pages << '\n';
                        key(FcitxKey_End);stage=1;
                    } else if(targetOnPage) {
                        check(++moves<=64,"target candidate movement bound exceeded");
                        key(FcitxKey_Down);
                    } else {
                        check(list->toPageable()&&list->toPageable()->hasNext()&&++pages<=16,
                              "target homonym candidate not found on available pages");
                        list->toPageable()->next();moves=0;
                    }
                } else if(stage==1) {
                    /* End asks the LE to update its current homonym group.
                     * Follow immediately with ordinary input/cancellation;
                     * a worker fatal path must make key() fail or the process
                     * exit nonzero. The separate metadata-only worker log
                     * records the exact accepted group count. */
                    key(FcitxKey_Escape);stage=2;
                } else if(stage==2) {
                    check(ic->inputPanel().clientPreedit().empty(),"Escape after homonym notification did not cancel");
                    if(++caseIndex<cases.size()) {
                        moves=pages=0;convert(cases[caseIndex].first);stage=0;
                    } else {
                        key(static_cast<fcitx::KeySym>('a'));stage=3;
                    }
                } else if(stage==3) {
                    check(!ic->inputPanel().clientPreedit().empty(),"ordinary input failed after homonym notifications");
                    key(FcitxKey_Escape);stage=4;
                } else if(stage==4) {
                    check(ic->inputPanel().clientPreedit().empty(),"final Escape did not clear ordinary input");
                    ic.reset();stage=5;
                } else if(stage==5) {
                    instance.eventLoop().exit();return true;
                }
            }
            event->setTime(fcitx::now(CLOCK_MONOTONIC)+10000);event->setOneShot();return true;
        });
    auto guard=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+25000000,1,
        [](fcitx::EventSourceTime *,uint64_t)->bool { throw std::runtime_error("real homonym test hung"); });
    check(instance.eventLoop().exec(),"real homonym event loop failed");
    check(stage==5,"real homonym case sequence incomplete");
    std::cout << "PASS isolated real homonym candidate movement and post-notification ordinary input\n";
}
void realTest(const char *socket) {
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",socket,1);
    char arg0[]="atok-test", arg1[]="--disable=all"; char *args[]={arg0,arg1};
    optind=0;
    fcitx::Instance instance(2,args); instance.initialize(); Engine engine(&instance);
    auto ic=std::make_unique<TestContext>(instance.inputContextManager()); ic->focusIn();
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(ic.get(),fcitx::EventType::InputContextFocusIn); engine.activate(entry,activation);
    auto key=[&](fcitx::KeySym sym, fcitx::KeyStates modifiers=fcitx::KeyStates()) {
        fcitx::KeyEvent event(ic.get(),fcitx::Key(sym,modifiers)); engine.keyEvent(entry,event);
        check(event.filtered()&&event.accepted(),"real worker unavailable / key not accepted");
    };
    auto convert=[&](const std::string &word) {
        for (unsigned char c : word) key(static_cast<fcitx::KeySym>(c));
        key(FcitxKey_space); key(FcitxKey_space);
    };
    convert("kanji"); unsigned stage=0; uint64_t idleStart=0; std::string expected; int candidateCursor=0;
    auto highlighted=[&] {
        std::string result;
        const auto &preedit=ic->inputPanel().clientPreedit();
        for (size_t i=0;i<preedit.size();++i)
            if (preedit.formatAt(i).test(fcitx::TextFormatFlag::HighLight)) result+=preedit.stringAt(i);
        return result;
    };
    std::string originalSegment;
    auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+10000,1,
        [&](fcitx::EventSourceTime *timer,uint64_t) {
            if (!engine.busy()) {
                if (stage==0) {
                    expected=ic->inputPanel().clientPreedit().toString(); check(!expected.empty(),"real preedit missing");
                    check(ic->inputPanel().preedit().empty(),"panel preedit must be empty");
                    std::cout << "REAL preedit=" << expected << '\n'; key(FcitxKey_Return); ++stage;
                } else if (stage==1) {
                    check(ic->commits==std::vector<std::string>({expected}),"LE commit must match current preedit");
                    std::cout << "PASS real LE commit through Fcitx context=" << expected << '\n';
                    convert("hashi"); key(FcitxKey_Escape); ++stage;
                } else if (stage==2) {
                    std::cout << "REAL after Esc preedit=" << ic->inputPanel().clientPreedit().toString()
                              << " commits=" << ic->commits.size() << " forwards=" << ic->forwards.size() << '\n';
                    check(ic->inputPanel().clientPreedit().empty() && ic->commits.size()==1,"Esc must cancel without commit");
                    key(FcitxKey_Return); ++stage;
                } else if (stage==3) {
                    check(ic->forwards.size()==1 && ic->forwards[0].sym()==FcitxKey_Return && ic->commits.size()==1,"Enter FORWARD must occur once");
                    std::cout << "PASS real Esc / Enter FORWARD once\n";
                    idleStart=fcitx::now(CLOCK_MONOTONIC); ++stage;
                } else if (stage==4 && fcitx::now(CLOCK_MONOTONIC)-idleStart>=12000000) {
                    key(FcitxKey_a); ++stage;
                } else if (stage==5) {
                    check(!ic->inputPanel().clientPreedit().empty(),"heartbeat failed during idle");
                     std::cout << "PASS real 12-second idle / STATE heartbeat / resumed input\n";
                     key(FcitxKey_BackSpace); stage=50;
                 } else if (stage==50) {
                      check(ic->inputPanel().clientPreedit().empty(),"Backspace must delete the last preedit character");
                     check(ic->forwards.size()==1 && ic->commits.size()==1,"Backspace must not reach the document or commit");
                     std::cout << "PASS real Backspace removes preedit without document deletion\n";
                     key(FcitxKey_Escape); stage=6;
                 } else if (stage==6) {
                     convert("kanji"); ++stage;
                 } else if (stage==7) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->size()>0 && list->toPageable() && list->toPageable()->hasNext(),"real candidate first page missing");
                     unsigned comments=0;
                     for (int i=0;i<list->size();++i) {
                         if (!list->candidate(i).comment().toString().empty()) {
                             ++comments;
                             std::cout << "REAL candidate=" << list->candidate(i).text().toString()
                                       << " comment=" << list->candidate(i).comment().toString() << '\n';
                         }
                     }
                     std::cout << "REAL nonempty candidate comments=" << comments << '\n';
                     candidateCursor=list->cursorIndex(); key(FcitxKey_Up); stage=71;
                 } else if (stage==71) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->cursorIndex()!=candidateCursor,
                           "Up must move the LE candidate cursor from the current selection");
                      std::cout << "PASS real Up candidate navigation; Page keys are ATOK input\n";
                      list->toPageable()->next(); stage=8;
                  } else if (stage==8) {
                      auto list=ic->inputPanel().candidateList();
                      check(list && list->toPageable()->hasPrev(),"real next page missing");
                      list->toPageable()->prev(); ++stage;
                 } else if (stage==9) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && !list->toPageable()->hasPrev() && list->toPageable()->hasNext(),"real previous page did not return");
                     list->toPageable()->next(); ++stage;
                 } else if (stage==10) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->size()>0 && list->toPageable()->hasPrev(),"real second page missing");
                     expected=list->candidate(0).text().toString();
                     list->candidate(0).select(ic.get());
                     list->candidate(0).select(ic.get()); // Duplicate selection must be ignored.
                     ++stage;
                 } else if (stage==11) {
                     check(ic->commits.size()==2 && ic->commits.back()==expected,"real page-two click must commit current LE candidate exactly once");
                     check(!ic->inputPanel().candidateList(),"real click must hide candidates");
                     std::cout << "PASS real Fcitx candidate pages next / prev / page-two click commit=" << expected << '\n';
                     convert("watashihanihongowonyuuryokushimasu"); ++stage;
                 } else if (stage==12) {
                     originalSegment=highlighted();
                      std::cout << "REAL selected segment=" << originalSegment << " preedit=" << ic->inputPanel().clientPreedit().toString() << '\n';
                      check(!originalSegment.empty() && ic->inputPanel().clientPreedit().size()>1,"real multi-segment highlighting missing");
                     key(FcitxKey_Right,fcitx::KeyState::Shift); ++stage;
                 } else if (stage==13) {
                     std::cout << "REAL Shift+Right segment=" << highlighted() << '\n';
                     check(highlighted()!=originalSegment && !highlighted().empty(),"Shift+Right must move the selected segment");
                     key(FcitxKey_Left,fcitx::KeyState::Shift); ++stage;
                 } else if (stage==14) {
                     check(highlighted()==originalSegment,"Shift+Left must restore the selected segment");
                     key(FcitxKey_Right); stage=140;
                 } else if (stage==140) {
                     std::cout << "REAL Right extended segment=" << highlighted() << '\n';
                     check(highlighted()==originalSegment+"に","Right must extend the reading boundary by one kana");
                     key(FcitxKey_Left); stage=141;
                 } else if (stage==141) {
                     check(highlighted()==originalSegment,"Left must contract the reading boundary");
                     key(FcitxKey_space); stage=142;
                 } else if (stage==142) {
                      expected=ic->inputPanel().clientPreedit().toString(); key(FcitxKey_Return); stage=15;
                 } else if (stage==15) {
                     check(ic->commits.size()==3 && ic->commits.back()==expected,"segment conversion LE commit");
                     std::cout << "PASS real segment highlight / Shift arrows move / Right extends / Left contracts / LE commit\n";
                     convert("taishou"); ++stage;
                 } else if (stage==16) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->size()>0,"taishou candidates missing");
                     for (int i=0;i<list->size();++i)
                         std::cout << "REAL taishou candidate=" << list->candidate(i).text().toString()
                                   << " comment=" << list->candidate(i).comment().toString() << '\n';
                     key(FcitxKey_Up); stage=160;
                 } else if (stage==160) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->candidate(list->cursorIndex()).text().toString()=="対象","select taishou target");
                     key(FcitxKey_End); stage=161;
                 } else if (stage==161) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->size()>0,"homonym candidate list missing");
                     unsigned explained=0;
                     for (int i=0;i<list->size();++i) {
                         const auto word=list->candidate(i).text().toString();
                         const auto comment=list->candidate(i).comment().toString();
                         if (word=="対象" || word=="対照" || word=="対称") {
                             check(comment.find('\n')!=std::string::npos,"homonym meaning and example missing");
                             ++explained;
                             std::cout << "REAL homonym=" << word << " comment=" << comment << '\n';
                         }
                     }
                     check(explained==3,"taishou homonym explanations missing");
                     key(FcitxKey_End,fcitx::KeyState::Shift); stage=162;
                 } else if (stage==162) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && list->candidate(0).comment().toString().empty(),"Shift+End must hide homonym comments");
                     key(FcitxKey_End); stage=163;
                 } else if (stage==163) {
                     auto list=ic->inputPanel().candidateList();
                     check(list && !list->candidate(0).comment().toString().empty(),"End must reopen homonym comments");
                     list->candidate(0).select(ic.get()); stage=164;
                 } else if (stage==164) {
                     check(ic->commits.size()==4 && ic->commits.back()=="対象","homonym annotation must not enter commit");
                     std::cout << "PASS real taishou End / Shift+End homonym meaning+example and text-only click commit\n";
                     stage=17;
                 } else if (stage==17) {
                     ic.reset(); ++stage;
                 } else if (stage==18) {
                    instance.eventLoop().exit(); return true;
                }
            }
            timer->setNextInterval(10000); timer->setOneShot(); return true;
        });
    auto guard=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+20000000,1,
        [](fcitx::EventSourceTime *,uint64_t) -> bool { throw std::runtime_error("real worker test hung"); });
     check(instance.eventLoop().exec(),"real event loop failed"); check(stage==18,"real test incomplete");
     std::cout << "PASS real context destruction (headless; not GUI verification)\n";
}
void realAuxCoexistenceTest(const char *workerSocket,const char *auxSocket,const char *controlPath, const char *mode="converting") {
    struct stat dir{};
    check(lstat(controlPath,&dir)==0&&S_ISDIR(dir.st_mode)&&dir.st_uid==geteuid()&&(dir.st_mode&077)==0,
          "AUX control directory must be same-UID private 0700");
    const std::string control=controlPath;
    auto marker=[&](const char *name) {
        struct stat st{}; auto path=control+"/"+name;
        return lstat(path.c_str(),&st)==0&&S_ISREG(st.st_mode)&&st.st_uid==geteuid()&&(st.st_mode&077)==0;
    };
    for (const char *name:{"engine-ready","gui-ready","gui-closed","aux-input-checked"}) {
        struct stat st{}; auto path=control+"/"+name;
        check(lstat(path.c_str(),&st)<0&&errno==ENOENT,"AUX handshake markers must be fresh");
    }
    const auto readyPath=control+"/engine-ready";
    auto writeReady=[&] {
        int fd=open(readyPath.c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
        check(fd>=0,"engine-ready marker must not preexist");
        const std::string readyText=std::string(mode)=="cancel-before" ?
            "Escape cancelled input before GUI launch; focused empty input is ready\n" :
            "focused input composition is ready\n";
        check(write(fd,readyText.data(),readyText.size())==ssize_t(readyText.size()),"write engine-ready marker"); close(fd);
    };
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",workerSocket,1); setenv("ATOK_AUX_SOCKET",auxSocket,1);
    char arg0[]="atok-aux-real",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    fcitx::Instance instance(2,args); instance.initialize();
    TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn); engine.activate(entry,activation);
    auto key=[&](fcitx::KeySym sym) {
        fcitx::KeyEvent event(&ic,fcitx::Key(sym)); engine.keyEvent(entry,event);
        check(event.accepted()&&event.filtered(),"real AUX coexistence input key accepted");
    };
    auto type=[&](std::string_view value) { for (unsigned char c:value) key(static_cast<fcitx::KeySym>(c)); };
    const bool guiOnly=std::string(mode)=="gui-only";
    const bool empty=std::string(mode)=="empty";
    const bool cancelBeforeGui=std::string(mode)=="cancel-before";
    check(guiOnly||empty||cancelBeforeGui||std::string(mode)=="converting","unknown real AUX mode");
    if (!guiOnly && !empty) { type("kanji"); key(FcitxKey_space); key(FcitxKey_space); }
    if (guiOnly || empty) writeReady();
    enum class Stage { WaitComposition, WaitGuiOpen, WaitCancel, WaitGuiClosed, WaitCommit, Finished };
    Stage stage=(guiOnly||empty)?Stage::WaitGuiOpen:Stage::WaitComposition; std::string beforePreedit,expectedCommit;
    std::vector<std::string> beforeCandidates;
    auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
        [&](fcitx::EventSourceTime *timer,uint64_t) {
            if (!engine.busy()) {
                if (stage==Stage::WaitComposition) {
                    beforePreedit=ic.inputPanel().clientPreedit().toString();
                    auto list=ic.inputPanel().candidateList();
                    check(!beforePreedit.empty()&&list&&list->size()>0,"real worker must establish input preedit and candidates first");
                    for (int i=0;i<list->size();++i) beforeCandidates.push_back(list->candidate(i).text().toString());
                    if (cancelBeforeGui) {
                        std::cout << "PHASE composition-established preedit=" << beforePreedit << " candidates=" << beforeCandidates.size() << '\n';
                        key(FcitxKey_Escape);
                        stage=Stage::WaitCancel;
                        timer->setNextInterval(5000); timer->setOneShot(); return true;
                    }
                    writeReady();
                    stage=Stage::WaitGuiOpen;
                } else if (stage==Stage::WaitGuiOpen && marker("gui-ready")) {
                    auto list=ic.inputPanel().candidateList();
                    if (guiOnly||empty||cancelBeforeGui) check(ic.hasFocus()&&ic.inputPanel().clientPreedit().empty()&&!list,
                          "GUI-only AUX observation must preserve empty focused input state");
                    else {
                      check(ic.hasFocus()&&ic.inputPanel().clientPreedit().toString()==beforePreedit&&list&&
                            list->size()==int(beforeCandidates.size()),"GUI AUX requests preserve live input state/focus");
                      for (int i=0;i<list->size();++i) check(list->candidate(i).text().toString()==beforeCandidates[i],"GUI request preserves candidate page");
                    }
                    if (!guiOnly && !empty && !cancelBeforeGui) key(FcitxKey_Escape);
                    if (cancelBeforeGui) {
                        check(ic.commits.empty()&&ic.forwards.empty(),"GUI opening after cancellation must not synthesize input output");
                        int fd=open((control+"/aux-input-checked").c_str(),O_WRONLY|O_CREAT|O_EXCL|O_CLOEXEC|O_NOFOLLOW,0600);
                        check(fd>=0,"aux-input-checked marker must be fresh and safe");
                        constexpr char checked[]="gui-ready verified focused empty input after pre-GUI Escape; no commit or forward\n";
                        check(write(fd,checked,sizeof(checked)-1)==ssize_t(sizeof(checked)-1),"write aux-input-checked marker"); close(fd);
                        struct stat checkedStat{};
                        check(lstat((control+"/aux-input-checked").c_str(),&checkedStat)==0&&S_ISREG(checkedStat.st_mode)&&
                              checkedStat.st_uid==geteuid()&&(checkedStat.st_mode&0777)==0600,"aux-input-checked must be owner-only 0600");
                        stage=Stage::WaitGuiClosed; return true;
                    }
                    stage=Stage::WaitCancel;
                } else if (stage==Stage::WaitCancel) {
                    check(ic.commits.empty()&&ic.hasFocus()&&ic.inputPanel().clientPreedit().empty(),
                          "input Escape cancels without fake commit while GUI is open");
                    if (cancelBeforeGui) {
                        check(!ic.inputPanel().candidateList()&&ic.forwards.empty(),"Escape cancellation clears candidates without commit/forward");
                        std::cout << "PHASE cancel-before-gui-confirmed focus=1 preedit=empty candidates=absent commits=0 forwards=0\n";
                        stage=Stage::WaitGuiOpen;
                        writeReady();
                    } else {
                        stage=Stage::WaitGuiClosed;
                    }
                } else if (stage==Stage::WaitGuiClosed && marker("gui-closed")) {
                     if (guiOnly||empty) { instance.eventLoop().exit(); return true; }
                     type("hashi"); key(FcitxKey_space); key(FcitxKey_space); stage=Stage::WaitCommit;
                } else if (stage==Stage::WaitCommit) {
                    expectedCommit=ic.inputPanel().clientPreedit().toString();
                    check(!expectedCommit.empty()&&ic.hasFocus(),"input conversion resumes after GUI closes");
                    key(FcitxKey_Return); stage=Stage::Finished;
                } else if (stage==Stage::Finished) {
                    check(ic.commits==std::vector<std::string>({expectedCommit})&&ic.forwards.empty(),
                          "post-GUI result is exactly the real LE input commit");
                    if (cancelBeforeGui) std::cout << "PHASE post-close-real-commit text=" << expectedCommit << " commits=1 forwards=0\n";
                    instance.eventLoop().exit(); return true;
                }
            }
            timer->setNextInterval(5000); timer->setOneShot(); return true;
        });
    run(instance.eventLoop(),180000000);
    unsetenv("ATOK_AUX_SOCKET");
    std::cout<<"PASS real worker + Engine + AUX endpoint: input focus/preedit/candidates, Escape, close, resumed LE commit\n";
}
void realKanaSaveTest(const char *workerSocket, bool inactive=false, bool native=false) {
    char directory[]="/tmp/opencode/atok-kana-e2e-XXXXXX";
    check(mkdtemp(directory),"kana test private GUI endpoint");
    const std::string auxSocket=std::string(directory)+"/aux.sock";
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",workerSocket,1);
    setenv("ATOK_AUX_SOCKET",auxSocket.c_str(),1);
    if (native) {
        setenv("ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE","1",1);
        unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    } else setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    auto payload=[](bool save,bool kana) {
        Bytes result=integers({4,5,save ? 3u : 2u,5,save ? 3u : 2u,
                              save ? 0x04200004u : 0x04200003u,17,1});
        for (const auto &value : {text({0x5165,0x529b,0x30fb,0x5909,0x63db}),
                                  text({0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9})})
            result.insert(result.end(),value.begin(),value.end());
        if (save) {
            auto value=kana ? text({0x30ab,0x30ca,0x6f22}) : text({0xff32,0x6f22});
            result.insert(result.end(),value.begin(),value.end());
        }
        return result;
    };
    auto modeReply=[&](bool kana) {
        Bytes result=integers({4,7,3,7,3,0x04300003,17,1,0,1});
        auto fields=payload(true,kana);
        result.insert(result.end(),fields.begin()+32,fields.end());
        return result;
    };
    char arg0[]="atok-kana-real",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    fcitx::Instance instance(2,args); instance.initialize();
    TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
    engine.activate(entry,activation);
    auto key=[&](fcitx::KeySym symbol,uint32_t hardware) {
        fcitx::KeyEvent event(&ic,fcitx::Key(symbol,fcitx::KeyStates(),hardware));
        engine.keyEvent(entry,event); check(event.accepted(),"real kana test key accepted");
    };
    auto gui=[&](bool save,bool expectedBefore) {
        pid_t child=fork(); check(child>=0,"kana GUI protocol peer fork");
        if (child) return child;
        try {
            alarm(10);
            int peer=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0); check(peer>=0,"kana GUI socket");
            sockaddr_un address{}; address.sun_family=AF_UNIX; std::strcpy(address.sun_path,auxSocket.c_str());
            check(connect(peer,reinterpret_cast<sockaddr *>(&address),sizeof(address))==0,"kana GUI endpoint connect");
            uint32_t id=0;
            auto request=[&](uint32_t type,const Bytes &body=Bytes{}) {
                writeBytes(peer,encode({type,1,body},++id));
                Bytes actual;
                for (;;) {
                    auto r=decode(readFrame(peer));
                    check(r.request==id && r.session==1,"kana GUI response owner/id");
                    check(r.type!=Error,"kana GUI protocol must not fail");
                    if (r.type==AuxReply) { check(actual.empty(),"one real AUX response"); actual=r.opaqueBytes; }
                    else if (r.type==Done) { check(r.code==0,"successful real worker DONE"); return actual; }
                    else check(false,"unexpected GUI response kind");
                }
            };
            request(Create);
            check(request(AuxGet,payload(false,false))==modeReply(expectedBefore),"reopened GUI reads actual saved input method");
            if (save) {
                auto saved=request(native ? uint32_t(NativeAuxSave) : 9u,payload(true,true));
                check(saved.size()==36 && u32(saved.data()+20)==0x04300004 && u32(saved.data()+28)==1 && u32(saved.data()+32)==0,
                      "real Save reply success, not a synthesized acknowledgement");
                Bytes ignored=integers({4,5,1,5,1,0x04200004,31,0});
                auto ignoredSection=text({0x7701,0x5165,0x529b,0x30c7,0x30fc,0x30bf});
                ignored.insert(ignored.end(),ignoredSection.begin(),ignoredSection.end());
                auto noop=request(native ? uint32_t(NativeAuxSave) : 9u,ignored);
                check(noop.size()==36 && u32(noop.data()+20)==0x04300004 && u32(noop.data()+24)==31 &&
                      u32(noop.data()+28)==1 && u32(noop.data()+32)==0,
                      "real AuxService must route ignored-property no-op before Finish");
                if (native) {
                    Bytes styleFinish=integers({4,4,1,4,1,0x0420000b,0});
                    const std::string fixture="connector-native-fixture";
                    put(styleFinish,uint32_t(fixture.size()));
                    for (unsigned char c:fixture) { styleFinish.push_back(0); styleFinish.push_back(c); }
                    auto styleDone=request(NativeAuxSave,styleFinish);
                    check(styleDone.size()==36 && u32(styleDone.data()+20)==0x0430000b &&
                          u32(styleDone.data()+24)==0 && u32(styleDone.data()+28)==1 && u32(styleDone.data()+32)==0,
                          "real Style Finish acknowledgement before Main Finish");
                }
                auto finished=request(native ? uint32_t(NativeAuxSave) : 9u,integers({4,4,0,4,0,0x0420000a,0}));
                check(finished.size()>=36 && u32(finished.data()+20)==0x0430000a && u32(finished.data()+28)==1 && u32(finished.data()+32)==0,
                      "real Finish reply after verified readback");
                check(request(AuxGet,payload(false,false))==modeReply(true),"save readback is kana");
            }
            request(Destroy); close(peer); _exit(0);
        } catch (const std::exception &e) { std::cerr<<"kana GUI protocol peer: "<<e.what()<<'\n'; _exit(2); }
    };
    unsigned stage=0; pid_t child=-1;
    auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
        [&](fcitx::EventSourceTime *timer,uint64_t) {
            if (!engine.busy()) {
                if (stage==0) { key(FcitxKey_a,38); stage=1; }
                else if (stage==1) {
                    check(ic.inputPanel().clientPreedit().toString()=="あ","initial real LE roman input");
                    key(FcitxKey_Return,36); stage=2;
                } else if (stage==2) {
                    check(ic.commits==std::vector<std::string>{"あ"},"initial real roman commit");
                    if (inactive) {
                        ic.focusOut();
                        fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                        engine.deactivate(entry,out);
                    }
                    child=gui(true,false); stage=3;
                } else if (stage==3 || stage==4) {
                    int status=0;
                    if (waitpid(child,&status,WNOHANG)==child) {
                        child=-1;
                        check(WIFEXITED(status)&&WEXITSTATUS(status)==0,"real GUI save/readback peer success");
                        if (stage==3) { child=gui(false,true); stage=4; }
                        else {
                            if (inactive) { ic.focusIn(); engine.activate(entry,activation); }
                            key(FcitxKey_a,38); stage=5;
                        }
                    }
                } else if (stage==5) {
                    check(ic.inputPanel().clientPreedit().toString()=="ち","same input context automatically maps kana after GUI Finish");
                    key(FcitxKey_Return,36); stage=6;
                } else {
                    check(ic.commits==std::vector<std::string>({"あ","ち"}) && ic.forwards.empty(),"actual LE commits after mode change, no guessed text");
                    check(ic.hasFocus(),"GUI protocol must not steal input focus");
                    instance.eventLoop().exit();
                }
            }
            timer->setNextInterval(5000); timer->setOneShot(); return true;
        });
    run(instance.eventLoop(),15000000);
    if (child>0) { kill(child,SIGTERM); waitpid(child,nullptr,0); }
    if (native) unsetenv("ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE");
    std::cout<<"PASS real Engine/AuxService "<<(native?"native ":"")<<"Save/Finish/reopen readback: roman あ -> kana ち inactive="<<inactive<<"\n";
}

// Input character type is independent of 漢字入力モード.  Both alphabet
// choices override kana mapping without turning ATOK off; kana choices retain
// the verified underlying input mode.
void propertyAuxCharacterTypeTest(const std::string &choice, bool kana) {
    const bool cancel=choice=="focus-cancel";
    int ready[2]={-1,-1},resume[2]={-1,-1};
    if (cancel) check(pipe2(ready,O_CLOEXEC|O_NONBLOCK)==0 && pipe2(resume,O_CLOEXEC)==0,"character cancellation handshake");
    const bool alphabet=choice=="wide-alpha" || choice=="half-alpha" || choice=="wide-alpha-no-code";
    const bool invalid=choice=="unknown" || choice=="missing" || choice=="wrong-token" || choice=="failed" || choice=="truncated";
    Bytes label;
    if (choice=="hiragana") label=text({0x3072,0x3089,0x304c,0x306a});
    else if (choice=="wide-kana") label=text({0x5168,0x89d2,0x30ab,0x30bf,0x30ab,0x30ca});
    else if (choice=="half-kana") label=text({0x534a,0x89d2,0x30ab,0x30bf,0x30ab,0x30ca});
    else if (choice=="wide-alpha" || choice=="wide-alpha-no-code") label=text({0x5168,0x89d2,0x82f1,0x6570});
    else if (choice=="half-alpha") label=text({0x534a,0x89d2,0x82f1,0x6570});
    else if (invalid || cancel) label=choice=="unknown" ? text({0x003f}) : text({0x5168,0x89d2,0x82f1,0x6570});
    else check(false,"unknown character type fixture");
    Mock mock([&](int fd) {
        for (auto type : {Create,Focus}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"character type initialization order");
            writeBytes(fd,response(q,Done,integers({0})));
        }
        auto mode=readFrame(fd);
        writeBytes(fd,inputModeReply(mode,kana));
        writeBytes(fd,response(mode,Done,integers({0})));
        auto get=readFrame(fd);
        check(u32(get.data()+8)==AuxGet,"first key must wait for input character type readback");
        check(u32(get.data()+40)==0x04200003,"character type synchronization is read-only");
        const auto section=text({0x5165,0x529b,0x30fb,0x5909,0x63db});
        const auto key=text({0x5165,0x529b,0x6587,0x5b57,0x7a2e});
        Bytes suffix=section; suffix.insert(suffix.end(),key.begin(),key.end());
        check(get.size()>=suffix.size() && std::equal(suffix.rbegin(),suffix.rend(),get.rbegin()),
              "character type query must name 入力・変換/入力文字種 exactly");
        if (cancel) {
            char byte='x'; check(write(ready[1],&byte,1)==1,"signal character query in flight");
            check(read(resume[0],&byte,1)==1,"wait for focus cancellation before replying");
        }
        Bytes aux=integers({4,7,3,7,3,0x04300003,u32(get.data()+44)+(choice=="wrong-token" ? 1u : 0u),1,0,1});
        for (const auto &value : {section,key,label}) aux.insert(aux.end(),value.begin(),value.end());
        if (choice=="truncated") aux=integers({4,7,3});
        if (choice!="missing") writeBytes(fd,response(get,AuxReply,aux));
        // Done is the readback boundary, not merely receiving the AUX label.
        writeBytes(fd,response(get,Done,integers({choice=="failed" ? 1u : 0u})));
        if (invalid || cancel) {
            if (cancel) {
                auto focus=readFrame(fd); check(u32(focus.data()+8)==Focus && u32(focus.data()+20)==0,"cancel must retain ordered focus-out");
                writeBytes(fd,response(focus,Done,integers({0})));
            }
            uint8_t probe; auto received=recv(fd,&probe,1,0);
            check(received==0 || (choice=="truncated" && received<0 && errno==ECONNRESET),
                  "unverified character type must not guess or replay queued input");
            return;
        }
        auto first=readFrame(fd);
        check(u32(first.data()+8)==Key && u32(first.data()+24)==(kana && !alphabet ? 0xff81u : uint32_t('a')),
              "alphabet character types must override kana layout, kana types must preserve actual input mode");
        writeBytes(fd,response(first,Commit,text({0x0078})));
        writeBytes(fd,response(first,Done,integers({0})));
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"character type readback must not mutate ATOK or disable it");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    {
        char a0[]="atok-character-type-test",a1[]="--disable=all"; char *args[]={a0,a1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        fcitx::KeyEvent first(&ic,fcitx::Key(FcitxKey_a,fcitx::KeyStates(),choice=="wide-alpha-no-code" ? 0 : 38)); engine.keyEvent(entry,first);
        check(first.accepted(),"first character waits for both verified settings");
        bool focusCancelled=false;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (cancel && !focusCancelled) {
                    char byte; if (read(ready[0],&byte,1)==1) {
                        ic.focusOut(); fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                        engine.deactivate(entry,out); focusCancelled=true;
                        check(write(resume[1],&byte,1)==1,"release stale character reply");
                    }
                }
                if (!engine.busy()) {
                    check(!cancel || focusCancelled,"focus cancellation must precede stale reply");
                    check(ic.commits==(invalid || cancel ? std::vector<std::string>{} : std::vector<std::string>{"x"}) && ic.forwards.empty(),
                          "character type override must keep ATOK active and process its output");
                    instance.eventLoop().exit();
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE"); mock.wait();
    if (cancel) for (int fd : {ready[0],ready[1],resume[0],resume[1]}) close(fd);
    std::cout << "PASS character type " << choice << " kana=" << kana << '\n';
}
void propertyAuxCharacterTypeSaveTest() {
    char directory[]="/tmp/opencode/atok-character-save-XXXXXX";
    check(mkdtemp(directory),"character type GUI endpoint");
    const std::string auxSocket=std::string(directory)+"/aux.sock";
    const auto section=text({0x5165,0x529b,0x30fb,0x5909,0x63db});
    const auto key=text({0x5165,0x529b,0x6587,0x5b57,0x7a2e});
    const std::vector<Bytes> labels={text({0x3072,0x3089,0x304c,0x306a}),
        text({0x5168,0x89d2,0x82f1,0x6570}),text({0x534a,0x89d2,0x82f1,0x6570}),
        text({0x3072,0x3089,0x304c,0x306a})};
    Mock mock([&](int fd) {
        unsigned saved=0,keys=0,characterReads=0; uint32_t inputSession=0;
        for (;;) {
            uint8_t probe; auto n=recv(fd,&probe,1,MSG_PEEK); check(n>=0,"character save socket peek");
            if (!n) break;
            auto q=readFrame(fd); const auto type=u32(q.data()+8);
            if (type==Create) { check(!inputSession,"save must retain existing input session"); inputSession=u32(q.data()+16); }
            else if (type==AuxGet) {
                check(u32(q.data()+40)==0x04200003,"save synchronization only uses GetProperty");
                if (q.size()>=key.size() && std::equal(key.rbegin(),key.rend(),q.rbegin())) {
                    check(u32(q.data()+16)==inputSession,"character type must be read for existing input session");
                    Bytes aux=integers({4,7,3,7,3,0x04300003,u32(q.data()+44),1,0,1});
                    for (const auto &s : {section,key,labels.at(saved)}) aux.insert(aux.end(),s.begin(),s.end());
                    writeBytes(fd,response(q,AuxReply,aux)); ++characterReads;
                } else writeBytes(fd,inputModeReply(q,true));
            } else if (type==NativeAuxSave || type==AuxSave) {
                const auto command=u32(q.data()+40);
                check(command==0x04200004 || command==0x0420000a,"only native Save and Finish are expected");
                if (command==0x04200004) {
                    check(saved+1<labels.size(),"bounded character type saves"); ++saved;
                    check(q.size()>=labels[saved].size() && std::equal(labels[saved].rbegin(),labels[saved].rend(),q.rbegin()),
                          "save exact requested input character type");
                }
                writeBytes(fd,response(q,AuxReply,integers({4,6,0,6,0,command+0x100000,u32(q.data()+44),1,0})));
            } else if (type==Key) {
                check(keys==saved && characterReads>=saved+1,"each saved character type needs verified readback before input");
                check(u32(q.data()+16)==inputSession && u32(q.data()+24)==(saved==0 || saved==3 ? 0xff81u : uint32_t('a')),
                      "same live input session must switch kana -> wide alphabet -> half alphabet -> kana");
                ++keys; writeBytes(fd,response(q,Commit,text({uint16_t('0'+saved)})));
            } else {
                if (type!=CreateGui && type!=Focus && type!=Destroy)
                    std::cerr << "character save unexpected operation=" << type << '\n';
                check(type==CreateGui || type==Focus || type==Destroy,
                      "unexpected character type save operation");
            }
            writeBytes(fd,response(q,Done,integers({0})));
        }
        check(keys==4 && saved==3,"all saved transitions must be exercised");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1); setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_AUX_SOCKET",auxSocket.c_str(),1); setenv("ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE","1",1);
    unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    {
        char a0[]="atok-character-save-test",a1[]="--disable=all"; char *args[]={a0,a1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn); engine.activate(entry,activation);
        auto sendKey=[&] { fcitx::KeyEvent e(&ic,fcitx::Key(FcitxKey_a,fcitx::KeyStates(),38)); engine.keyEvent(entry,e); check(e.accepted(),"character save key accepted"); };
        auto gui=[&](unsigned target) {
            pid_t pid=fork(); check(pid>=0,"character save GUI fork"); if (pid) return pid;
            try {
                alarm(10); int fd=socket(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0); check(fd>=0,"character save GUI socket");
                sockaddr_un address{}; address.sun_family=AF_UNIX; std::strcpy(address.sun_path,auxSocket.c_str());
                check(connect(fd,reinterpret_cast<sockaddr *>(&address),sizeof(address))==0,"character save GUI connect");
                uint32_t id=0;
                auto request=[&](uint32_t type,const Bytes &payload=Bytes{}) {
                    writeBytes(fd,encode({type,1,payload},++id));
                    for (;;) {
                        auto r=decode(readFrame(fd)); check(r.request==id && r.session==1,"character save GUI response identity");
                        check(r.type!=Error,"character type native Save must succeed");
                        if (r.type==Done) { check(r.code==0,"character save DONE success"); break; }
                        check(r.type==AuxReply,"character save only AUX replies");
                    }
                };
                request(Create);
                Bytes payload=integers({4,5,3,5,3,0x04200004,17,1});
                for (const auto &s : {section,key,labels.at(target)}) payload.insert(payload.end(),s.begin(),s.end());
                request(NativeAuxSave,payload);
                request(NativeAuxSave,integers({4,4,0,4,0,0x0420000a,0}));
                request(Destroy); close(fd); _exit(0);
            } catch (const std::exception &e) { std::cerr << "character save GUI: " << e.what() << '\n'; _exit(2); }
        };
        unsigned target=0; pid_t child=-1; bool waitingKey=true; sendKey();
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy()) {
                    if (waitingKey) {
                        check(ic.commits.size()==target+1 && ic.commits.back()==std::to_string(target),"mapped input still uses ATOK output");
                        check(ic.forwards.empty() && ic.hasFocus(),"character type must not disable ATOK or steal focus");
                        if (target==3) { instance.eventLoop().exit(); return true; }
                        child=gui(++target); waitingKey=false;
                    } else {
                        int status=0; if (waitpid(child,&status,WNOHANG)==child) {
                            child=-1; check(WIFEXITED(status)&&WEXITSTATUS(status)==0,"character save GUI success");
                            sendKey(); waitingKey=true;
                        }
                    }
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop(),15000000);
        if (child>0) { kill(child,SIGTERM); waitpid(child,nullptr,0); }
    }
    unsetenv("ATOK_AUX_SOCKET"); unsetenv("ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE"); mock.wait();
    std::filesystem::remove_all(directory);
    std::cout << "PASS character type native Save/Finish same-session alphabet override and kana restoration\n";
}
void propertyAuxAutomaticModeTest(bool kana, bool invalid=false) {
    // This fixture models the legacy-worker E_REQUEST compatibility response
    // explicitly because it also asserts EOF immediately after its last key.
    allowPredictionRequests=true;
    Mock mock([kana,invalid](int fd) {
        for (auto type : {Create,Focus}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"automatic mode initialization order");
            writeBytes(fd,response(q,Done,integers({0})));
        }
        auto get=readFrame(fd);
        check(u32(get.data()+8)==AuxGet,"automatic mode comes from real LE property query");
        check(u32(get.data()+40)==0x04200003,"mode query must be read-only GetProperty");
        uint32_t token=u32(get.data()+44);
        Bytes aux=integers({4,7,3,7,3,0x04300003,token,1,0,1});
        for (const Bytes &value : {text({0x5165,0x529b,0x30fb,0x5909,0x63db}),
                                  text({0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9}),
                                  invalid ? text({0x003f}) : kana ? text({0x30ab,0x30ca,0x6f22}) : text({0xff32,0x6f22})})
            aux.insert(aux.end(),value.begin(),value.end());
        writeBytes(fd,response(get,AuxReply,aux));
        writeBytes(fd,response(get,Done,integers({0})));
        if (!invalid) {
            answerDefaultCharacterTypeReadback(fd);
            auto key=readFrame(fd);
            check(u32(key.data()+8)==Key && u32(key.data()+24)==(kana ? 0xff81u : uint32_t('a')),
                  "deferred first key uses verified mode, not the manual default");
            Bytes snap=integers({1,0,0,0,0,0,0,1});
            auto value=kana ? text({0x3061}) : text({0x3042});
            snap.insert(snap.end(),value.begin(),value.end());
            auto decoration=integers({1,2}); snap.insert(snap.end(),decoration.begin(),decoration.end());
            writeBytes(fd,response(key,Snapshot,snap));
            writeBytes(fd,response(key,Done,integers({0})));
            auto prediction=readFrame(fd);
            check(u32(prediction.data()+8)==QueryPrediction,"raw page-less state may request prediction");
            writeBytes(fd,response(prediction,Error,integers({1})));
            writeBytes(fd,response(prediction,Done,integers({1})));
        }
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"unknown mode must not guess or replay a key");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    {
        char arg0[]="atok-mode-test",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        fcitx::KeyEvent first(&ic,fcitx::Key(FcitxKey_a,fcitx::KeyStates(),38));
        engine.keyEvent(entry,first);
        check(first.accepted(),"first key is held until actual input mode is known");
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy()) {
                    check(ic.inputPanel().clientPreedit().toString()==(invalid ? "" : kana ? "ち" : "あ"),
                          "verified mode controls frontend kana mapping");
                    check(ic.commits.empty() && ic.forwards.empty(),"mode probe must not create input output");
                    instance.eventLoop().exit();
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    mock.wait();
    allowPredictionRequests=false;
    std::cout<<"PASS verified automatic input mode kana="<<kana<<" invalid="<<invalid<<"\n";
}

/* Application exit destroys the FE InputContext and its LE session.  The next
   application (a new context) must not inherit the previous session's verified
   input mode as still-known: after Create/Focus it has to re-read
   漢字入力モード and hold every key until that readback completes.  Otherwise
   the FE keeps using the FE config default, which is a different value from the
   stored LE mode.  This fixture models the カナ漢 LE: the first session proves
   the kana mapping, destroy must force a second readback, and the deferred key
   must still map to halfwidth kana. */
void destroyedContextForcesModeReadbackTest(bool omitSecondReadback=false) {
    for (const char *key : {"ATOK_AUX_SOCKET","ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE",
                            "ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY","ATOK_FCITX_ENABLE_NATIVE",
                            "ATOKX3_NATIVE_WORKER","ATOKX3_LE_MODULE","ATOK_FCITX_DETAIL_HELPER"})
        unsetenv(key);
    Mock mock([omitSecondReadback](int fd) {
        uint32_t firstSession=0, secondSession=0;
        for (auto type : {Create,Focus}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"first session Create/Focus order");
            if (type==Create) firstSession=u32(q.data()+16);
            writeBytes(fd,response(q,Done,integers({0})));
        }
        auto first=readFrame(fd);
        check(u32(first.data()+8)==AuxGet,"first focus must read the actual input mode");
        check(u32(first.data()+40)==0x04200003,"mode query must be read-only GetProperty");
        writeBytes(fd,inputModeReply(first,/*kana=*/true));
        writeBytes(fd,response(first,Done,integers({0})));
        answerDefaultCharacterTypeReadback(fd);
        auto kana=readFrame(fd);
        check(u32(kana.data()+8)==Key && u32(kana.data()+24)==0xff81u,
              "verified カナ漢 must map the physical key to halfwidth kana");
        writeBytes(fd,response(kana,Done,integers({0})));
        auto out=readFrame(fd);
        check(u32(out.data()+8)==Focus && u32(out.data()+20)==0,"context destroy flow starts with focus-out");
        writeBytes(fd,response(out,Done,integers({0})));
        auto destroy=readFrame(fd);
        check(u32(destroy.data()+8)==Destroy,"the ended context must destroy its LE session");
        check(u32(destroy.data()+16)==firstSession,"destroy must target the first session");
        writeBytes(fd,response(destroy,Done,integers({0})));
        for (auto type : {Create,Focus}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"new context must create and focus a new LE session");
            if (type==Create) secondSession=u32(q.data()+16);
            writeBytes(fd,response(q,Done,integers({0})));
        }
        check(secondSession!=firstSession,"a destroyed context cannot be reused as a new session");
        auto second=readFrame(fd);
        const uint32_t secondType=u32(second.data()+8);
        std::string observed="type="+std::to_string(secondType);
        if (secondType==Key && second.size()>=28) observed+=" keyChar="+std::to_string(u32(second.data()+24));
        check(secondType==AuxGet,
              ("new LE session after context destroy must re-read 漢字入力モード before any key; observed "+observed).c_str());
        check(u32(second.data()+40)==0x04200003,"new-session mode query must be read-only GetProperty");
        if (omitSecondReadback) {
            // A successful transaction boundary without the matching AUX_REPLY
            // is not a usable mode readback. The queued key must be discarded,
            // never sent using the FE default or the destroyed session's mode.
            writeBytes(fd,response(second,Done,integers({0})));
            uint8_t probe;
            check(recv(fd,&probe,1,0)==0,"missing new-session mode reply must not release a queued KEY");
            return;
        }
        writeBytes(fd,inputModeReply(second,/*kana=*/true));
        writeBytes(fd,response(second,Done,integers({0})));
        answerDefaultCharacterTypeReadback(fd);
        auto deferred=readFrame(fd);
        check(u32(deferred.data()+8)==Key && u32(deferred.data()+24)==0xff81u,
              "key deferred until the new-session readback must use the verified kana mapping");
        writeBytes(fd,response(deferred,Done,integers({0})));
        auto finish=readFrame(fd);
        check(u32(finish.data()+8)==Destroy,"the second context must destroy its own LE session");
        check(u32(finish.data()+16)==secondSession,"second destroy must target the second session");
        writeBytes(fd,response(finish,Done,integers({0})));
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"destroyed context test must not leave extra requests");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    {
        char arg0[]="atok-destroy-mode",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        fcitx::KeyEvent first(&ic,fcitx::Key(FcitxKey_a,fcitx::KeyStates(),38));
        engine.keyEvent(entry,first);
        check(first.accepted(),"first key must be held for the initial mode readback");
        std::unique_ptr<TestContext> next;
        unsigned stage=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy()) {
                    if (stage==0) {
                        check(ic.inputPanel().clientPreedit().empty() && ic.commits.empty(),
                              "mode-gated key must not synthesize input output");
                        ic.focusOut();
                        fcitx::InputContextEvent out(&ic,fcitx::EventType::InputContextFocusOut);
                        engine.deactivate(entry,out);
                        stage=1;
                    } else if (stage==1) {
                        ic.destroyForTest();
                        stage=2;
                    } else if (stage==2) {
                        next=std::make_unique<TestContext>(instance.inputContextManager());
                        next->focusIn();
                        fcitx::InputContextEvent in(next.get(),fcitx::EventType::InputContextFocusIn);
                        engine.activate(entry,in);
                        fcitx::KeyEvent deferred(next.get(),fcitx::Key(FcitxKey_a,fcitx::KeyStates(),38));
                        engine.keyEvent(entry,deferred);
                        check(deferred.accepted(),"new-session key must be held until the mode readback completes");
                        stage=3;
                    } else if (stage==3) {
                        check(next->inputPanel().clientPreedit().empty() && next->commits.empty() &&
                              next->forwards.empty(),"new-session readback path must not synthesize input output");
                        if (omitSecondReadback) {
                            check(!engine.busy(),"missing mode readback must fail closed rather than stay busy");
                            check(next->commits.empty() && next->forwards.empty(),
                                  "missing mode readback must not commit or forward the deferred key");
                            instance.eventLoop().exit();
                            stage=4;
                            return true;
                        }
                        // Tear the second context down while the worker mock is still
                        // connected so its DESTROY is acknowledged instead of leaving a
                        // pending request during Engine destruction.
                        next->destroyForTest();
                        stage=4;
                    } else {
                        check(next->commits.empty() && next->forwards.empty(),
                              "second context destruction must not synthesize input output");
                        instance.eventLoop().exit();
                    }
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    mock.wait();
    std::cout<<"PASS destroyed context requires a fresh input-mode readback before keys"
             <<(omitSecondReadback?"; missing reply drops deferred key":"")<<"\n";
}

void escapeRecoveryForcesModeReadbackTest(bool queuePressure=false,bool resetBlocked=false,
                                          bool saveBlocked=false,bool unmappable=false,
                                          bool conversionPlaceholder=false,bool staleEpoch=false,
                                          bool staleFocus=false,bool failPriority=false) {
    for(const char *key:{"ATOK_AUX_SOCKET","ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE",
                         "ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY","ATOK_FCITX_ENABLE_NATIVE",
                         "ATOKX3_NATIVE_WORKER","ATOKX3_LE_MODULE","ATOK_FCITX_DETAIL_HELPER"})
        unsetenv(key);
    Mock mock([queuePressure,resetBlocked,saveBlocked,unmappable,conversionPlaceholder,
               staleEpoch,staleFocus,failPriority](int fd) {
        for(auto type:{Create,Focus}) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==type,"Escape recovery fixture starts with Create/Focus");
            writeBytes(fd,response(q,Done,integers({0})));
        }
        auto mode=readFrame(fd);
        check(u32(mode.data()+8)==AuxGet,"initial activation reads input mode");
        writeBytes(fd,inputModeReply(mode,!unmappable));
        writeBytes(fd,response(mode,Done,integers({0})));
        answerDefaultCharacterTypeReadback(fd);
        auto initialKey=readFrame(fd);
        check(u32(initialKey.data()+8)==Key&&
              u32(initialKey.data()+24)==(unmappable?0x61u:0xff81u),
              "initial verified mode maps the first key correctly");
        writeBytes(fd,response(initialKey,Done,integers({0})));
        if(conversionPlaceholder) {
            auto active=readFrame(fd);
            check(u32(active.data()+8)==State,
                  "decision-followup fixture holds an active request");
            writeBytes(fd,response(active,Done,integers({0})));
            auto decision=readFrame(fd);
            check(u32(decision.data()+8)==State,
                  "decision callback result is sent before its followup KEY");
            writeBytes(fd,response(decision,Done,integers({0})));
            auto followup=readFrame(fd);
            check(u32(followup.data()+8)==Key&&u32(followup.data()+24)==0x61,
                  "queued decisionFollowups_ KEY uses the re-based mode mapping");
            writeBytes(fd,response(followup,Done,integers({0})));
            auto destroy=readFrame(fd);
            check(u32(destroy.data()+8)==Destroy,
                  "decision-followup fixture tears down after the rewritten KEY");
            writeBytes(fd,response(destroy,Done,integers({0})));
            uint8_t probe;check(recv(fd,&probe,1,0)==0,
                                "decision-followup fixture leaves no queued work");
            return;
        }

        const unsigned drainCount=queuePressure?1u:(resetBlocked||saveBlocked)?1u:0u;
        if(drainCount) {
            for(unsigned i=0;i<drainCount;i++) {
                auto stateRequest=readFrame(fd);
                check(u32(stateRequest.data()+8)==State,
                      "barrier/queue work drains before recovery readback retry");
                if(failPriority) return;
                writeBytes(fd,response(stateRequest,Done,integers({0})));
            }
        }
        mode=readFrame(fd);
        check(u32(mode.data()+8)==AuxGet&&u32(mode.data()+40)==0x04200003,
              queuePressure ? "full queue recovery readback takes the bounded priority slot" :
              (resetBlocked||saveBlocked) ? "reset/save completion drain retries recovery readback" :
                              "Escape recovery re-reads input mode before queued KEY");
        writeBytes(fd,inputModeReply(mode,unmappable));
        writeBytes(fd,response(mode,Done,integers({0})));
        auto character=readFrame(fd);
        check(u32(character.data()+8)==AuxGet&&u32(character.data()+40)==0x04200003,
              "recovered input mode is followed by character type readback");
        const auto section=text({0x5165,0x529b,0x30fb,0x5909,0x63db});
        const auto key=text({0x5165,0x529b,0x6587,0x5b57,0x7a2e});
        Bytes aux=integers({4,7,3,7,3,0x04300003,u32(character.data()+44),1,0,1});
        const auto characterLabel=unmappable
            ? text({0x3072,0x3089,0x304c,0x306a})
            : text({0x5168,0x89d2,0x82f1,0x6570});
        for(const auto &part:{section,key,characterLabel})
            aux.insert(aux.end(),part.begin(),part.end());
        writeBytes(fd,response(character,AuxReply,aux));
        writeBytes(fd,response(character,Done,integers({0})));
        if(queuePressure) {
            if(conversionPlaceholder) {
                auto conversion=readFrame(fd);
                check(u32(conversion.data()+8)==Key,
                      "conversion decision is resolved after readback; its placeholder is not rewritten");
                writeBytes(fd,response(conversion,Done,integers({0})));
            }
            const unsigned stateCount=conversionPlaceholder?254u:255u;
            for(unsigned i=0;i<stateCount;i++) {
                auto stateRequest=readFrame(fd);
                check(u32(stateRequest.data()+8)==State,
                      "priority readback stays ahead of the remaining saturated queue");
                writeBytes(fd,response(stateRequest,Done,integers({0})));
            }
            if(!unmappable && !staleEpoch && !staleFocus) {
                auto encodedKey=readFrame(fd);
                check(u32(encodedKey.data()+8)==Key&&u32(encodedKey.data()+24)==0x61,
                      "already-encoded KEY is rebased to the fresh recovered mode before send");
                writeBytes(fd,response(encodedKey,Done,integers({0})));
            }
        }
        auto deferred=readFrame(fd);
        check(u32(deferred.data()+8)==Key&&
              u32(deferred.data()+24)==(unmappable?0xff81u:0x61u),
              ("deferred KEY is released only after both fresh readbacks; type="+
               std::to_string(u32(deferred.data()+8))+" value="+
               std::to_string(u32(deferred.data()+24))).c_str());
        writeBytes(fd,response(deferred,Done,integers({0})));
        auto end=readFrame(fd);
        while(u32(end.data()+8)!=Destroy) {
            if(u32(end.data()+8)==Focus || u32(end.data()+8)==State) {
                writeBytes(fd,response(end,Done,integers({0})));
            } else if(u32(end.data()+8)==AuxGet) {
                const auto section=text({0x5165,0x529b,0x30fb,0x5909,0x63db});
                Bytes settings=integers({4,7,5,7,5,0x04300003,u32(end.data()+44),1,0,2});
                const auto key1=text({0x540c,0x97f3,0x8a9e,0x7528,0x4f8b,0x306e,0x8868,0x793a});
                const auto key2=text({0x540c,0x97f3,0x8a9e,0x7528,0x4f8b,0x306e,0x9045,0x5ef6,0x8868,0x793a});
                const auto enabled=text({0x3059,0x308b});
                for(const auto &part:{section,key1,enabled,key2,enabled})
                    settings.insert(settings.end(),part.begin(),part.end());
                writeBytes(fd,response(end,AuxReply,settings));
                writeBytes(fd,response(end,Done,integers({0})));
            } else {
                check(false,("unexpected fixture teardown request type="+
                             std::to_string(u32(end.data()+8))).c_str());
            }
            end=readFrame(fd);
        }
        writeBytes(fd,response(end,Done,integers({0})));
        uint8_t probe;check(recv(fd,&probe,1,0)==0,"recovery fixture leaves no queued work");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    {
        char arg0[]="atok-escape-readback",arg1[]="--disable=all";char *args[]={arg0,arg1};optind=0;
        fcitx::Instance instance(2,args);instance.initialize();
        TestContext ic(instance.inputContextManager());ic.focusIn();
        Engine engine(&instance);fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        fcitx::KeyEvent first(&ic,fcitx::Key(FcitxKey_a,fcitx::KeyStates(),38));
        engine.keyEvent(entry,first);check(first.accepted(),"initial key waits for verified mode");
        unsigned stage=0;
        auto timer=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,
            fcitx::now(CLOCK_MONOTONIC)+5000,0,[&](fcitx::EventSourceTime *event,uint64_t) {
                if(!stage&&!engine.busy()) {
                    check(EngineQuarantineTestAccess::modeKnown(engine)&&
                          EngineQuarantineTestAccess::kanaMode(engine)==!unmappable&&
                          EngineQuarantineTestAccess::characterTypeKnown(engine)&&
                          !EngineQuarantineTestAccess::alphabetCharacterType(engine),
                          "initial mode and character type are known");
                    if(queuePressure) {
                        if(conversionPlaceholder) {
                            check(EngineQuarantineTestAccess::enqueueState(engine),
                                  "decision-followup fixture starts an active request");
                            check(EngineQuarantineTestAccess::enqueueFollowupRebaseDecision(engine),
                                  "decision callback queues a tagged KEY behind itself");
                        } else {
                            check(EngineQuarantineTestAccess::fillReadbackQueue(engine,256),
                                  "fixture fills the bounded request queue");
                        }
                        if(!conversionPlaceholder)
                            check(EngineQuarantineTestAccess::enqueueAlreadyEncodedKanaKey(
                                      engine,unmappable,staleEpoch,staleFocus),
                                  "fixture queued an already-encoded KEY with explicit epoch/focus origin");
                    }
                    if(resetBlocked)EngineQuarantineTestAccess::setResetChecking(engine,true);
                    if(saveBlocked)EngineQuarantineTestAccess::setSavePending(engine,true);
                    if(!conversionPlaceholder) {
                        EngineQuarantineTestAccess::armEscapeRecovery(engine);
                        check(!EngineQuarantineTestAccess::modeKnown(engine)&&
                              !EngineQuarantineTestAccess::characterTypeKnown(engine),
                              "recovery notice invalidates both cached settings");
                    }
                    if(resetBlocked) {
                        check(EngineQuarantineTestAccess::enqueueState(engine),
                              "queue reset-boundary drain marker");
                        EngineQuarantineTestAccess::setResetChecking(engine,false);
                    }
                    if(saveBlocked) {
                        check(EngineQuarantineTestAccess::enqueueState(engine),
                              "queue save-boundary drain marker");
                        EngineQuarantineTestAccess::setSavePending(engine,false);
                    }
                    if(!conversionPlaceholder) {
                        fcitx::KeyEvent next(&ic,fcitx::Key(FcitxKey_a,fcitx::KeyStates(),38));
                        engine.keyEvent(entry,next);check(next.accepted(),"post-recovery key is deferred");
                    }
                    stage=1;
                } else if(stage==1&&!engine.busy()) {
                    if(conversionPlaceholder) {
                        check(!EngineQuarantineTestAccess::kanaMode(engine),
                              "decision-followup rebase used the callback's updated mode");
                        ic.destroyForTest();stage=2;
                    } else {
                    if(failPriority) {
                        check(EngineQuarantineTestAccess::failed(engine),
                              "worker disconnect while recovery readback is reserved marks failure");
                        check(!EngineQuarantineTestAccess::recoveryPriorityReserved(engine),
                              "worker failure releases the bounded recovery priority slot");
                        instance.eventLoop().exit();stage=3;return false;
                    }
                    EngineQuarantineTestAccess::deliverStaleModeQueryReply(engine);
                    check(EngineQuarantineTestAccess::modeKnown(engine)&&
                          EngineQuarantineTestAccess::kanaMode(engine)==unmappable&&
                          EngineQuarantineTestAccess::characterTypeKnown(engine)&&
                          EngineQuarantineTestAccess::alphabetCharacterType(engine)==!unmappable,
                          "fresh mode and character type replace stale cached settings");
                    check(!EngineQuarantineTestAccess::recoveryPriorityReserved(engine),
                          "successful readback clears its one-slot priority reservation");
                    if(unmappable)
                        check(!ic.forwards.empty(),
                              "unmappable queued kana key is forwarded instead of aborting or entering LE");
                    ic.destroyForTest();stage=2;
                    }
                } else if(stage==2&&!engine.busy()) {
                    instance.eventLoop().exit();stage=3;return false;
                }
                event->setNextInterval(5000);event->setOneShot();return true;
            });
        run(instance.eventLoop(),6000000);
        check(stage==3,"Escape recovery readback fixture completed");
    }
    unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    mock.wait();
    std::cout<<"PASS Escape recovery refreshes mode and character type"
             <<(queuePressure?"; full-queue priority":"")
             <<(resetBlocked?"; reset-deferred":"")
             <<(saveBlocked?"; save-deferred":"")
             <<(unmappable?"; kana-map fallback":"")
             <<(conversionPlaceholder?"; conversion placeholder":"")
             <<(staleEpoch?"; stale epoch":"")
             <<(staleFocus?"; stale focus":"")
             <<(failPriority?"; failure releases priority slot":"")<<"\n";
}

void escapeRecoveryRebasesActualKeyEventTest()
{
    Mock mock([](int fd) {
        for(auto type:{Create,Focus}) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==type,"actual-key recovery starts with Create/Focus");
            writeBytes(fd,response(q,Done,integers({0})));
        }
        auto mode=readFrame(fd);
        check(u32(mode.data()+8)==AuxGet,"initial mode readback");
        writeBytes(fd,inputModeReply(mode,false));
        writeBytes(fd,response(mode,Done,integers({0})));
        answerDefaultCharacterTypeReadback(fd);
        auto initial=readFrame(fd);
        check(u32(initial.data()+8)==Key&&u32(initial.data()+24)==0x61,
              "initial actual key uses the verified non-kana mode");
        writeBytes(fd,response(initial,Done,integers({0})));

        auto escape=readFrame(fd);
        while(u32(escape.data()+8)!=Key) {
            check(u32(escape.data()+8)==AuxGet,
                  "only auxiliary readback may precede the actual Escape");
            writeBytes(fd,response(escape,Error,integers({1})));
            writeBytes(fd,response(escape,Done,integers({1})));
            escape=readFrame(fd);
        }
        check(u32(escape.data()+8)==Key&&u32(escape.data()+20)==27&&
              u32(escape.data()+24)==0xff1b&&u32(escape.data()+28)==0,
              ("actual Escape keyEvent reaches the worker, type="+
               std::to_string(u32(escape.data()+8))+" code="+
               std::to_string(u32(escape.data()+20))+" char="+
               std::to_string(u32(escape.data()+24))).c_str());
        writeBytes(fd,responseSession(escape,InputQuarantined,
                    u32(escape.data()+16),integers({1,2})));
        writeBytes(fd,response(escape,Done,integers({0})));

        mode=readFrame(fd);
        check(u32(mode.data()+8)==AuxGet&&u32(mode.data()+40)==0x04200003,
              "Escape reason 2 forces a fresh mode readback");
        writeBytes(fd,inputModeReply(mode,true));
        writeBytes(fd,response(mode,Done,integers({0})));
        answerDefaultCharacterTypeReadback(fd);
        auto rebased=readFrame(fd);
        while(u32(rebased.data()+8)!=Key) {
            check(u32(rebased.data()+8)==AuxGet,
                  "only auxiliary readback may precede the rebased ordinary key");
            writeBytes(fd,response(rebased,Error,integers({1})));
            writeBytes(fd,response(rebased,Done,integers({1})));
            rebased=readFrame(fd);
        }
        check(u32(rebased.data()+8)==Key&&u32(rebased.data()+24)==0xff81,
              "ordinary keyEvent queued before recovery is rebased and sent");
        writeBytes(fd,response(rebased,Done,integers({0})));

        auto end=readFrame(fd);
        check(u32(end.data()+8)==Destroy,"actual-key recovery destroys its session");
        writeBytes(fd,response(end,Done,integers({0})));
        uint8_t probe;
        check(recv(fd,&probe,1,0)==0,"actual-key recovery leaves no queued work");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    unsetenv("ATOK_FCITX_DETAIL_HELPER");
    {
        char arg0[]="atok-escape-actual-key-recovery",arg1[]="--disable=all";
        char *args[]={arg0,arg1};optind=0;
        fcitx::Instance instance(2,args);instance.initialize();
        TestContext ic(instance.inputContextManager());ic.focusIn();
        Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        fcitx::KeyEvent initial(&ic,fcitx::Key(FcitxKey_a,fcitx::KeyStates(),38));
        engine.keyEvent(entry,initial);
        check(initial.accepted(),"initial key waits for verified input mode");
        unsigned stage=0;
        auto timer=instance.eventLoop().addTimeEvent(
            CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *event,uint64_t) {
                if(!engine.busy()) {
                    if(stage==0) {
                        check(EngineQuarantineTestAccess::focusGeneration(engine)!=0,
                              "actual-key recovery fixture needs a nonzero focus generation");
                        EngineQuarantineTestAccess::arm(engine);
                        fcitx::KeyEvent escape(&ic,fcitx::Key(FcitxKey_Escape),false,124);
                        engine.keyEvent(entry,escape);
                        check(escape.accepted(),"Escape is sent through actual keyEvent");
                        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a,fcitx::KeyStates(),38),
                                           false,125);
                        engine.keyEvent(entry,key);
                        check(key.accepted(),"ordinary keyEvent queues behind Escape recovery");
                        stage=1;
                    } else if(stage==1) {
                        check(EngineQuarantineTestAccess::kanaMode(engine),
                              "post-recovery mode is observed before the queued key completes");
                        ic.destroyForTest();
                        stage=2;
                    } else {
                        instance.eventLoop().exit();
                        stage=3;
                    }
                }
                event->setNextInterval(5000);event->setOneShot();return true;
            });
        run(instance.eventLoop(),2000000);
        check(stage==3,"actual-key recovery scenario completed");
    }
    unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    mock.wait();
    std::cout<<"PASS actual keyEvent Escape recovery rebases queued ordinary key\n";
}

/* Regression guard for the normal case: a plain focus handoff between two live
   contexts reuses one LE session and must NOT issue another mode readback or
   drop the verified kana mapping.  Only context destruction invalidates it. */
void contextHandoffKeepsVerifiedModeTest() {
    for (const char *key : {"ATOK_AUX_SOCKET","ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE",
                            "ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY","ATOK_FCITX_ENABLE_NATIVE",
                            "ATOKX3_NATIVE_WORKER","ATOKX3_LE_MODULE","ATOK_FCITX_DETAIL_HELPER"})
        unsetenv(key);
    Mock mock([](int fd) {
        uint32_t session=0;
        for (auto type : {Create,Focus}) {
            auto q=readFrame(fd); check(u32(q.data()+8)==type,"handoff session Create/Focus order");
            if (type==Create) session=u32(q.data()+16);
            writeBytes(fd,response(q,Done,integers({0})));
        }
        auto get=readFrame(fd);
        check(u32(get.data()+8)==AuxGet,"handoff fixture starts with the initial mode readback");
        writeBytes(fd,inputModeReply(get,/*kana=*/true));
        writeBytes(fd,response(get,Done,integers({0})));
        answerDefaultCharacterTypeReadback(fd);
        auto aKey=readFrame(fd);
        check(u32(aKey.data()+8)==Key && u32(aKey.data()+24)==0xff81u,
              "handoff fixture verifies the kana mapping in context A");
        writeBytes(fd,response(aKey,Done,integers({0})));
        auto out=readFrame(fd);
        check(u32(out.data()+8)==Focus && u32(out.data()+20)==0,"handoff starts with focus-out");
        writeBytes(fd,response(out,Done,integers({0})));
        auto in=readFrame(fd);
        check(u32(in.data()+8)==Focus && u32(in.data()+20)==1,
              "focus handoff must re-focus the retained LE session, not create one");
        check(u32(in.data()+16)==session,"focus handoff must not switch LE sessions");
        writeBytes(fd,response(in,Done,integers({0})));
        answerDefaultCharacterTypeReadback(fd);
        auto bKey=readFrame(fd);
        check(u32(bKey.data()+8)==Key && u32(bKey.data()+24)==0xff81u,
              "focus handoff must keep the verified kana mapping without another readback");
        writeBytes(fd,response(bKey,Done,integers({0})));
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"ordinary focus handoff must not issue a redundant mode readback");
    });
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    {
        char arg0[]="atok-handoff-mode",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext a(instance.inputContextManager()), b(instance.inputContextManager());
        Engine engine(&instance);
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        a.focusIn(); fcitx::InputContextEvent first(&a,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,first);
        fcitx::KeyEvent aKey(&a,fcitx::Key(FcitxKey_a,fcitx::KeyStates(),38));
        engine.keyEvent(entry,aKey);
        check(aKey.accepted(),"context A key must be held for the initial mode readback");
        unsigned stage=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!engine.busy()) {
                    if (stage==0) {
                        check(a.inputPanel().clientPreedit().empty() && a.commits.empty(),
                              "handoff fixture key must not synthesize input output");
                        a.focusOut();
                        fcitx::InputContextEvent out(&a,fcitx::EventType::InputContextFocusOut);
                        engine.deactivate(entry,out);
                        stage=1;
                    } else if (stage==1) {
                        b.focusIn();
                        fcitx::InputContextEvent in(&b,fcitx::EventType::InputContextFocusIn);
                        engine.activate(entry,in);
                        fcitx::KeyEvent bKey(&b,fcitx::Key(FcitxKey_a,fcitx::KeyStates(),38));
                        engine.keyEvent(entry,bKey);
                        check(bKey.accepted(),"handoff key to B must be accepted");
                        stage=2;
                    } else {
                        check(a.commits.empty() && b.commits.empty() && b.forwards.empty(),
                              "handoff must not synthesize input output");
                        instance.eventLoop().exit();
                    }
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    mock.wait();
    std::cout<<"PASS ordinary focus handoff keeps the verified mode without another readback\n";
}

void propertyAuxMenuTest(bool dicut=false) {
    unsetenv("ATOK_DICUT_ALLOW_INITIAL_VIEW");
    autoCandidateKeyReadback=false;
    Mock mock([](int fd) {
        for (auto type : {Create,Focus}) {
            auto q=readFrame(fd);
            check(u32(q.data()+8)==type,"menu test initial worker requests");
            writeBytes(fd,response(q,Done,integers({0})));
        }
        auto candidate=readFrame(fd);
        check(isCandidateKeyQuery(candidate),"candidate setting readback must be the only extra startup request");
        answerCandidateKeyReadback(fd,candidate);
        uint8_t probe; check(recv(fd,&probe,1,0)==0,"menu must not send extra worker operations");
    });
    char trial[]="/tmp/opencode/atok-gui-menu-XXXXXX";
    check(mkdtemp(trial),"menu fixture trial");
    std::string session=trial, ipc=session+"/ipc", launcher=session+"/launcher with spaces.sh";
    std::string capture=session+"/argv.txt", authority=session+"/X authority";
    check(mkdir(ipc.c_str(),0700)==0,"menu fixture ipc");
    { std::ofstream out(launcher); out<<"#!/bin/sh\nprintf '%s\\n' \"$@\" > '"<<capture<<"'\n"; }
    { std::ofstream out(authority); out<<"test fixture only"; }
    setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
    setenv("ATOK_FCITX_SOCKET",mock.path.c_str(),1);
    setenv("ATOK_AUX_SOCKET",(ipc+"/aux.sock").c_str(),1);
    setenv("ATOK_PROPERTYAUX_SESSION",session.c_str(),1);
    setenv("ATOK_PROPERTYAUX_LAUNCHER",launcher.c_str(),1);
    setenv("ATOK_PROPERTYAUX_PYTHON","/bin/sh",1);
    if(dicut) {
        setenv("ATOK_DICUT_SESSION",session.c_str(),1);
        setenv("ATOK_DICUT_LAUNCHER",launcher.c_str(),1);
        setenv("ATOK_DICUT_PYTHON","/bin/sh",1);
    }
    if(dicut)setenv("ATOK_DICUT_ALLOW_INITIAL_VIEW","1",1);
    setenv("DISPLAY",":99",1);
    setenv("XAUTHORITY",authority.c_str(),1);
    {
        char arg0[]="atok-menu-test", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        {
            unsetenv("ATOK_FCITX_ALLOW_ISOLATED");
            Engine disabled(&instance);
            check(!instance.userInterfaceManager().lookupAction(dicut?"atokx3-dicut":"atokx3-propertyaux"),"menu needs explicit isolated opt-in");
        }
        setenv("ATOK_FCITX_ALLOW_ISOLATED","1",1);
        if(dicut){
            unsetenv("ATOK_DICUT_ALLOW_INITIAL_VIEW");
            { Engine notEnabled(&instance);
              check(!instance.userInterfaceManager().lookupAction("atokx3-dicut"),"DicUT menu needs its own opt-in"); }
            setenv("ATOK_DICUT_ALLOW_INITIAL_VIEW","1",1);
        }
        Engine engine(&instance);
        auto *action=instance.userInterfaceManager().lookupAction(dicut?"atokx3-dicut":"atokx3-propertyaux");
        check(action,"PropertyAux action registered");
        if(dicut) {
            auto *propertyAction=instance.userInterfaceManager().lookupAction("atokx3-propertyaux");
            check(propertyAction && propertyAction->shortText(&ic)=="ATOKプロパティ（閲覧）",
                  "DicUT trial also exposes the independent PropertyAux menu action");
        }
        check(action->shortText(&ic)==(dicut?"ATOK辞書ユーティリティ":"ATOKプロパティ（閲覧）"),"stable tool-specific menu label");
        action->activate(&ic); // No input session yet: must not launch.
        check(access(capture.c_str(),F_OK)!=0,"menu blocks uninitialized worker");
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        auto actions=ic.statusArea().actions(fcitx::StatusGroup::InputMethod);
        check(std::find(actions.begin(),actions.end(),action)!=actions.end(),"PropertyAux action attached to input status menu");
        if(dicut) {
            auto *propertyAction=instance.userInterfaceManager().lookupAction("atokx3-propertyaux");
            check(std::find(actions.begin(),actions.end(),propertyAction)!=actions.end(),
                  "both tool actions share the Fcitx input status menu");
        }
        int stage=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!stage && !engine.busy()) { action->activate(&ic); stage=1; }
                if (stage && access(capture.c_str(),F_OK)==0) {
                    std::ifstream input(capture); std::vector<std::string> argv; std::string line;
                    while (std::getline(input,line)) argv.push_back(line);
                    check(argv==std::vector<std::string>({session,":99",authority,"--from-menu","--owner-pid",std::to_string(getpid())}),"direct argv with private session, spaced authority, menu mode and owner");
                    instance.eventLoop().exit();
                }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop());
    }
    mock.wait();
    autoCandidateKeyReadback=true;
    for (const char *key : {"ATOK_AUX_SOCKET","ATOK_PROPERTYAUX_SESSION","ATOK_PROPERTYAUX_LAUNCHER","ATOK_PROPERTYAUX_PYTHON","ATOK_DICUT_SESSION","ATOK_DICUT_LAUNCHER","ATOK_DICUT_PYTHON","ATOK_DICUT_ALLOW_INITIAL_VIEW","DISPLAY","XAUTHORITY"}) unsetenv(key);
    unlink(launcher.c_str()); unlink(authority.c_str()); unlink(capture.c_str()); rmdir(ipc.c_str()); rmdir(session.c_str());
    std::cout<<"PASS PropertyAux menu: isolated action, guarded launch, direct argv\n";
}

void installedPropertyMenuTest() {
    char scratch[]="/tmp/opencode/atok-installed-menu-XXXXXX";
    check(mkdtemp(scratch),"installed menu scratch");
    std::string script=std::string(scratch)+"/atokx3-tool.py";
    { std::ofstream file(script); file << "#!/usr/bin/python3\nraise SystemExit(0)\n"; }
    check(chmod(script.c_str(),0700)==0,"installed launcher mode");
    for (const char *key : {"ATOK_FCITX_ALLOW_ISOLATED","ATOK_FCITX_SOCKET","ATOK_AUX_SOCKET",
                           "ATOK_PROPERTYAUX_LAUNCHER","ATOK_PROPERTYAUX_SESSION","ATOK_PROPERTYAUX_PYTHON"}) unsetenv(key);
    setenv("XDG_RUNTIME_DIR",scratch,1);
    setenv("ATOKX3_GUI_LAUNCHER",script.c_str(),1);
    setenv("ATOK_FCITX_ENABLE_NATIVE","1",1);
    char arg0[]="atok-installed-menu",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    fcitx::Instance instance(2,args); instance.initialize();
    Engine engine(&instance);
    auto *action=instance.userInterfaceManager().lookupAction("atokx3-propertyaux");
    check(action,"installed settings menu must not require an isolated trial session");
    std::string endpoint=std::string(scratch)+"/atokx3/aux.sock";
    struct stat st{};
    check(lstat(endpoint.c_str(),&st)==0 && S_ISSOCK(st.st_mode) && st.st_uid==geteuid() && !(st.st_mode&0077),
          "installed GUI endpoint must be a private same-UID socket");
    std::cout << "PASS installed PropertyAux menu and private endpoint\n";
}
// The installed dictionary action must activate the standalone launcher with an
// explicit dictionary tool selection and its own private endpoint; it may not
// fall back to the fresh-trial argv or borrow the settings save capability.
void installedDicutMenuActivationTest() {
    char scratch[]="/tmp/opencode/atok-installed-dicut-XXXXXX";
    check(mkdtemp(scratch),"installed dicut scratch");
    const std::string base=scratch, runtime=base+"/runtime", data=base+"/data";
    check(mkdir(runtime.c_str(),0700)==0 && mkdir(data.c_str(),0700)==0,"installed dicut private dirs");
    const std::string launcher=base+"/atokx3-tool.py", capture=base+"/argv.txt";
    const std::string worker=base+"/worker", le=base+"/le";
    { std::ofstream file(launcher); file << "import sys\nopen('" << capture
        << "','w').write('\\n'.join(sys.argv[1:])+'\\n')\n"; }
    { std::ofstream file(worker); file << "#!/bin/sh\nexec /usr/bin/python3 \"" << ATOK_TEST_NATIVE_MOCK << "\" \"$@\"\n"; }
    { std::ofstream file(le); file << "synthetic LE placeholder"; }
    check(chmod(launcher.c_str(),0700)==0,"installed dicut launcher mode");
    check(chmod(worker.c_str(),0700)==0,"installed dicut worker mode");
    for (const char *key : {"ATOK_FCITX_ALLOW_ISOLATED","ATOK_FCITX_SOCKET","ATOK_AUX_SOCKET",
                            "ATOK_PROPERTYAUX_LAUNCHER","ATOK_PROPERTYAUX_SESSION","ATOK_PROPERTYAUX_PYTHON",
                            "ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE",
                            "ATOK_DICUT_LAUNCHER","ATOK_DICUT_SESSION","ATOK_DICUT_PYTHON",
                            "ATOK_DICUT_ALLOW_INITIAL_VIEW"}) unsetenv(key);
    setenv("XDG_RUNTIME_DIR",runtime.c_str(),1);
    setenv("XDG_DATA_HOME",data.c_str(),1);
    setenv("ATOKX3_NATIVE_WORKER",worker.c_str(),1);
    setenv("ATOKX3_LE_MODULE",le.c_str(),1);
    setenv("ATOKX3_GUI_LAUNCHER",launcher.c_str(),1);
    setenv("ATOK_FCITX_ENABLE_NATIVE","1",1);
    {
        char arg0[]="atok-installed-dicut",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        Engine engine(&instance);
        auto *action=instance.userInterfaceManager().lookupAction("atokx3-dicut");
        check(action,"installed dictionary menu must not require a fresh trial session");
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        int stage=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (stage==0) {
                    auto actions=ic.statusArea().actions(fcitx::StatusGroup::InputMethod);
                    const bool attached=std::find(actions.begin(),actions.end(),action)!=actions.end();
                    if (attached && !engine.busy()) { action->activate(&ic); stage=1; }
                }
                if (stage==1 && access(capture.c_str(),F_OK)==0) { instance.eventLoop().exit(); return false; }
                timer->setNextInterval(1000000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop(),5000000);
        std::ifstream input(capture); std::vector<std::string> argv; std::string line;
        while (std::getline(input,line)) argv.push_back(line);
        const std::string endpoint=runtime+"/atokx3/aux.sock";
        check(argv==std::vector<std::string>({"--tool","dicut","--socket",endpoint,
              "--owner-pid",std::to_string(getpid())}),
              "installed dictionary action must launch the launcher with --tool dicut and its private endpoint");
    }
    unsetenv("ATOK_FCITX_ENABLE_NATIVE"); unsetenv("ATOKX3_NATIVE_WORKER");
    unsetenv("ATOKX3_LE_MODULE"); unsetenv("ATOKX3_GUI_LAUNCHER");
    std::filesystem::remove_all(base);
    std::cout << "PASS installed dictionary action launches the standalone launcher with --tool dicut\n";
}
// The installed menu must append Help directly after the dictionary tool in
// both status-area attachment paths.  Its fixed opener is the only process
// started; the settings/dictionary launchers must remain untouched.
void installedHelpMenuActivationTest() {
    char scratch[]="/tmp/opencode/atok-installed-help-XXXXXX";
    check(mkdir("/tmp/opencode",0700)==0 || errno==EEXIST,"help test temp root");
    check(mkdtemp(scratch),"installed help scratch");
    const std::string base=scratch, runtime=base+"/runtime", data=base+"/data";
    check(mkdir(runtime.c_str(),0700)==0 && mkdir(data.c_str(),0700)==0,"installed help private dirs");
    const std::string launcher=base+"/atokx3-tool.py";
    const std::string guiCapture=base+"/gui-argv.txt";
    const std::string helpCapture=base+"/help-argv.txt";
    const std::string helpEnvironment=base+"/help-env.txt";
    const std::string worker=base+"/worker", le=base+"/le";
    const std::string helper=ATOK_DEFAULT_HELP_OPENER;
    { std::ofstream file(launcher); file << "import sys\nopen('" << guiCapture
        << "','w').write('\\n'.join(sys.argv[1:])+'\\n')\n"; }
    { std::ofstream file(worker); file << "#!/bin/sh\nexec /usr/bin/python3 \"" << ATOK_TEST_NATIVE_MOCK << "\" \"$@\"\n"; }
    { std::ofstream file(le); file << "synthetic LE placeholder"; }
    { std::ofstream file(helper); file << "#!/bin/sh\nif [ \"$#\" -gt 0 ]; then printf '%s\\n' \"$@\" > '" << helpCapture
        << "'; else : > '" << helpCapture << "'; fi\n"
        << "printf '%s\\n' \"${DISPLAY-}\" \"${XDG_RUNTIME_DIR-}\" \"${LD_PRELOAD-}\" > '" << helpEnvironment << "'\n"; }
    check(chmod(launcher.c_str(),0700)==0,"installed help launcher mode");
    check(chmod(worker.c_str(),0700)==0,"installed help worker mode");
    check(chmod(helper.c_str(),0700)==0,"installed help opener mode");
    for (const char *key : {"ATOK_FCITX_ALLOW_ISOLATED","ATOK_FCITX_SOCKET","ATOK_AUX_SOCKET",
                            "ATOK_PROPERTYAUX_LAUNCHER","ATOK_PROPERTYAUX_SESSION","ATOK_PROPERTYAUX_PYTHON",
                            "ATOK_DICUT_LAUNCHER","ATOK_DICUT_SESSION","ATOK_DICUT_PYTHON",
                            "ATOK_DICUT_ALLOW_INITIAL_VIEW"}) unsetenv(key);
    setenv("XDG_RUNTIME_DIR",runtime.c_str(),1);
    setenv("XDG_DATA_HOME",data.c_str(),1);
    setenv("ATOKX3_NATIVE_WORKER",worker.c_str(),1);
    setenv("ATOKX3_LE_MODULE",le.c_str(),1);
    setenv("ATOKX3_GUI_LAUNCHER",launcher.c_str(),1);
    setenv("ATOK_FCITX_ENABLE_NATIVE","1",1);
    setenv("DISPLAY",":99",1);
    {
        char arg0[]="atok-installed-help",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        TestContext ic(instance.inputContextManager()); ic.focusIn();
        Engine engine(&instance);
        auto *help=instance.userInterfaceManager().lookupAction("atokx3-help");
        check(help,"installed Help action must be registered with a safe opener");
        check(help->shortText(&ic)=="ATOKヘルプ","stable Help menu label");
        auto *property=instance.userInterfaceManager().lookupAction("atokx3-propertyaux");
        auto *dicut=instance.userInterfaceManager().lookupAction("atokx3-dicut");
        check(property && dicut,"existing installed menu actions must remain registered");
        fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
        engine.activate(entry,activation);
        int stage=0;
        auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000000,0,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (stage==0) {
                    auto actions=ic.statusArea().actions(fcitx::StatusGroup::InputMethod);
                    const auto propertyAt=std::find(actions.begin(),actions.end(),property);
                    const auto dicutAt=std::find(actions.begin(),actions.end(),dicut);
                    const auto helpAt=std::find(actions.begin(),actions.end(),help);
                    if (propertyAt!=actions.end() && dicutAt!=actions.end() && helpAt!=actions.end()) {
                        check(propertyAt<dicutAt && dicutAt<helpAt,
                              "Help must follow the dictionary tool in the input status menu");
                        check(access(helpCapture.c_str(),F_OK)!=0 &&
                              access(guiCapture.c_str(),F_OK)!=0,
                              "menu attachment alone must not execute any launcher");
                        if (!engine.busy()) { help->activate(&ic); stage=1; }
                    }
                }
                if (stage==1 && access(helpCapture.c_str(),F_OK)==0) {
                    std::ifstream argv(helpCapture); std::string line;
                    check(!std::getline(argv,line),"Help opener receives no URL or shell string");
                    check(access(guiCapture.c_str(),F_OK)!=0,
                          "Help must not execute the settings or dictionary launcher");
                    std::ifstream environment(helpEnvironment);
                    std::string display, xdg, preload;
                    std::getline(environment,display); std::getline(environment,xdg); std::getline(environment,preload);
                    check(display==":99","Help helper receives the Fcitx session DISPLAY");
                    check(xdg==runtime,"Help helper receives the Fcitx session XDG_RUNTIME_DIR");
                    check(preload.empty(),"Help helper environment is not a product bridge environment");
                    instance.eventLoop().exit(); return false;
                }
                timer->setNextInterval(1000000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop(),5000000);
        check(access(helpCapture.c_str(),F_OK)==0,"installed Help action must start the opener");
    }
    unsetenv("ATOK_FCITX_ENABLE_NATIVE"); unsetenv("ATOKX3_NATIVE_WORKER");
    unsetenv("ATOKX3_LE_MODULE"); unsetenv("ATOKX3_GUI_LAUNCHER");
    unsetenv("DISPLAY"); unsetenv("XAUTHORITY");
    unlink(helper.c_str());
    std::filesystem::remove_all(base);
    std::cout << "PASS installed Help menu follows DicUT, starts only the fixed opener, and keeps existing tools\n";
}

void installedHelpMenuMissingTest() {
    char scratch[]="/tmp/opencode/atok-installed-help-missing-XXXXXX";
    check(mkdtemp(scratch),"installed help missing scratch");
    const std::string base=scratch, runtime=base+"/runtime", data=base+"/data";
    check(mkdir(runtime.c_str(),0700)==0 && mkdir(data.c_str(),0700)==0,"installed help missing dirs");
    const std::string launcher=base+"/atokx3-tool.py";
    { std::ofstream file(launcher); file << "import sys\nraise SystemExit(0)\n"; }
    check(chmod(launcher.c_str(),0700)==0,"installed help missing launcher mode");
    for (const char *key : {"ATOK_FCITX_ALLOW_ISOLATED","ATOK_FCITX_SOCKET","ATOK_AUX_SOCKET",
                            "ATOK_PROPERTYAUX_LAUNCHER","ATOK_PROPERTYAUX_SESSION","ATOK_PROPERTYAUX_PYTHON",
                            "ATOK_DICUT_LAUNCHER","ATOK_DICUT_SESSION","ATOK_DICUT_PYTHON",
                            "ATOK_DICUT_ALLOW_INITIAL_VIEW"}) unsetenv(key);
    setenv("XDG_RUNTIME_DIR",runtime.c_str(),1);
    setenv("XDG_DATA_HOME",data.c_str(),1);
    setenv("ATOKX3_GUI_LAUNCHER",launcher.c_str(),1);
    setenv("ATOK_FCITX_ENABLE_NATIVE","1",1);
    // The compiled installed path is absent in this fixture, so Help remains
    // unavailable without offering an environment-controlled executable path.
    {
        char arg0[]="atok-installed-help-missing",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize();
        Engine engine(&instance);
        check(!instance.userInterfaceManager().lookupAction("atokx3-help"),
              "unsafe or missing help opener must not register the Help action");
        check(instance.userInterfaceManager().lookupAction("atokx3-propertyaux"),
              "the safe settings entry must remain available without Help");
    }
    unsetenv("ATOK_FCITX_ENABLE_NATIVE"); unsetenv("ATOKX3_GUI_LAUNCHER");
    std::filesystem::remove_all(base);
    std::cout << "PASS unsafe help opener is omitted without disturbing the settings menu\n";
}

void nativeStartupTimeoutTest() {
    char scratch[]="/tmp/opencode/native-timeout-XXXXXX";
    check(mkdtemp(scratch),"native timeout scratch");
    const std::string base=scratch, script=base+"/worker", le=base+"/le";
    { std::ofstream file(script); file << "#!/bin/sh\nexec sleep 30\n"; }
    { std::ofstream file(le); file << "synthetic LE placeholder"; }
    check(chmod(script.c_str(),0700)==0,"native timeout mock executable");
    unsetenv("ATOK_FCITX_ALLOW_ISOLATED"); unsetenv("ATOK_FCITX_SOCKET");
    setenv("ATOK_FCITX_ENABLE_NATIVE","1",1);
    setenv("XDG_RUNTIME_DIR",scratch,1); setenv("XDG_DATA_HOME",scratch,1);
    setenv("ATOKX3_NATIVE_WORKER",script.c_str(),1); setenv("ATOKX3_LE_MODULE",le.c_str(),1);
    char arg0[]="atok-native-timeout", arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
    fcitx::Instance instance(2,args); instance.initialize();
    TestContext ic(instance.inputContextManager()); ic.focusIn(); Engine engine(&instance);
    fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
    fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn);
    engine.activate(entry,activation);
    auto monitor=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+6000000,0,
        [&](fcitx::EventSourceTime *,uint64_t) {
            fcitx::KeyEvent event(&ic,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,event);
            check(!event.accepted(),"native startup must time out, not swallow keys forever");
            instance.eventLoop().exit(); return false;
        });
    run(instance.eventLoop(),8000000);
    std::cout << "PASS native startup has a bounded failure path\n";
}
void nativeEngineStartupTest() {
    char scratch[]="/tmp/opencode/native-engine-XXXXXX";
    check(mkdtemp(scratch),"native engine scratch");
    const std::string base=scratch, runtime=base+"/runtime", data=base+"/data";
    check(mkdir(runtime.c_str(),0700)==0 && mkdir(data.c_str(),0700)==0,"native engine private dirs");
    const std::string wrapper=base+"/worker", le=base+"/le";
    { std::ofstream file(wrapper); file << "#!/bin/sh\nexec /usr/bin/python3 \"" << ATOK_TEST_NATIVE_MOCK << "\" \"$@\"\n"; }
    { std::ofstream file(le); file << "synthetic LE placeholder"; }
    check(chmod(wrapper.c_str(),0700)==0,"native mock launcher executable");
    unsetenv("ATOK_FCITX_ALLOW_ISOLATED"); unsetenv("ATOK_FCITX_SOCKET");
    setenv("ATOK_FCITX_ENABLE_NATIVE","1",1); setenv("ATOKX3_NATIVE_WORKER",wrapper.c_str(),1);
    setenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE","1",1);
    setenv("ATOKX3_LE_MODULE",le.c_str(),1); setenv("XDG_RUNTIME_DIR",runtime.c_str(),1);
    setenv("XDG_DATA_HOME",data.c_str(),1);
    {
        char arg0[]="atok-native-engine",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
        fcitx::Instance instance(2,args); instance.initialize(); TestContext ic(instance.inputContextManager());
        ic.focusIn(); Engine engine(&instance); fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
        fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn); engine.activate(entry,activation);
        fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,key);
        check(key.accepted(),"initial key must be buffered during native worker startup");
        auto finish=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+5000,1,
            [&](fcitx::EventSourceTime *timer,uint64_t) {
                if (!ic.commits.empty()) { instance.eventLoop().exit(); return false; }
                timer->setNextInterval(5000); timer->setOneShot(); return true;
            });
        run(instance.eventLoop(),3000000);
        check(ic.commits==std::vector<std::string>({"a"}),"native mock current IPC key commit");
    }
    unsetenv("ATOK_FCITX_ENABLE_NATIVE"); unsetenv("ATOKX3_NATIVE_WORKER"); unsetenv("ATOKX3_LE_MODULE");
    unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
    std::filesystem::remove_all(base);
    std::cout << "PASS actual Engine native startup: CREATE/FOCUS/AUX-capable mock and buffered key\n";
}
void nativeWorkerExitDiagnosticTest() {
    struct Scenario { const char *action; const char *delay; int exitCode; int signal; };
    for (const auto &scenario : {Scenario{"7",nullptr,7,0},Scenario{"signal",nullptr,-1,15},
                                 Scenario{"9","250",9,0}}) {
        const char *action=scenario.action;
        char scratch[]="/tmp/opencode/native-exit-XXXXXX";
        check(mkdtemp(scratch),"native exit scratch");
        const std::string base=scratch, runtime=base+"/runtime", data=base+"/data";
        check(mkdir(runtime.c_str(),0700)==0 && mkdir(data.c_str(),0700)==0,"native exit private dirs");
        const std::string wrapper=base+"/worker", le=base+"/le";
        { std::ofstream file(wrapper); file << "#!/bin/sh\nexec /usr/bin/python3 \"" << ATOK_TEST_NATIVE_MOCK << "\" \"$@\"\n"; }
        { std::ofstream file(le); file << "synthetic LE placeholder"; }
        check(chmod(wrapper.c_str(),0700)==0,"native exit mock executable");
        unsetenv("ATOK_FCITX_ALLOW_ISOLATED"); unsetenv("ATOK_FCITX_SOCKET");
        unsetenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE"); unsetenv("ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE");
        setenv("ATOK_FCITX_ENABLE_NATIVE","1",1); setenv("ATOKX3_NATIVE_WORKER",wrapper.c_str(),1);
        setenv("ATOKX3_LE_MODULE",le.c_str(),1); setenv("XDG_RUNTIME_DIR",runtime.c_str(),1);
        setenv("XDG_DATA_HOME",data.c_str(),1); setenv("ATOK_IPC_DIAG","1",1);
        setenv("ATOK_TEST_MOCK_EXIT",action,1);
        if (scenario.delay) setenv("ATOK_TEST_MOCK_EXIT_DELAY_MS",scenario.delay,1);
        else unsetenv("ATOK_TEST_MOCK_EXIT_DELAY_MS");
        FILE *capture=tmpfile(); check(capture,"native exit capture");
        int saved=dup(STDERR_FILENO); check(saved>=0,"save stderr");
        check(dup2(fileno(capture),STDERR_FILENO)>=0,"redirect stderr");
        std::string logs;
        try {
            {
                char arg0[]="atok-native-exit",arg1[]="--disable=all"; char *args[]={arg0,arg1}; optind=0;
                fcitx::Instance instance(2,args); instance.initialize(); TestContext ic(instance.inputContextManager());
                ic.focusIn(); Engine engine(&instance); fcitx::InputMethodEntry entry("atokx3","ATOK","ja","atokx3");
                fcitx::InputContextEvent activation(&ic,fcitx::EventType::InputContextFocusIn); engine.activate(entry,activation);
                fcitx::KeyEvent key(&ic,fcitx::Key(FcitxKey_a)); engine.keyEvent(entry,key);
                check(key.accepted(),"native exit key must be buffered during startup");
                auto finish=instance.eventLoop().addTimeEvent(CLOCK_MONOTONIC,fcitx::now(CLOCK_MONOTONIC)+1000000,0,
                    [&](fcitx::EventSourceTime *,uint64_t) {
                        check(!ic.commits.empty(),"native exit fixture must commit before exiting");
                        instance.eventLoop().exit(); return false;
                    });
                run(instance.eventLoop(),2000000);
            }
            check(dup2(saved,STDERR_FILENO)>=0,"restore stderr"); close(saved);
            std::rewind(capture); char buffer[512];
            while (auto n=std::fread(buffer,1,sizeof(buffer),capture)) logs.append(buffer,n);
            std::fclose(capture);
        } catch (...) {
            unsetenv("ATOK_IPC_DIAG"); unsetenv("ATOK_TEST_MOCK_EXIT");
            unsetenv("ATOK_TEST_MOCK_EXIT_DELAY_MS");
            dup2(saved,STDERR_FILENO); close(saved); std::fclose(capture); throw;
        }
        unsetenv("ATOK_IPC_DIAG"); unsetenv("ATOK_TEST_MOCK_EXIT");
        unsetenv("ATOK_TEST_MOCK_EXIT_DELAY_MS");
        check(logs.find("component=engine event=worker_exit context=failure observed=1")!=std::string::npos,
              "Engine failure must reap the native worker");
        if (scenario.signal) {
            check(logs.find("signaled=1 signal="+std::to_string(scenario.signal))!=std::string::npos,
                  "Engine failure must report the terminating signal");
        } else {
            check(logs.find("exited=1 exit_code="+std::to_string(scenario.exitCode))!=std::string::npos,
                  "Engine failure must report the worker exit code");
        }
        unsetenv("ATOK_FCITX_ENABLE_NATIVE"); unsetenv("ATOKX3_NATIVE_WORKER"); unsetenv("ATOKX3_LE_MODULE");
        std::filesystem::remove_all(base);
    }
    std::cout << "PASS native worker exit/signal diagnostics via actual Engine failure supervision\n";
}
int main(int argc, char **argv) {
    // Never read or write the caller's existing Fcitx configuration in tests.
    if (mkdir("/tmp/opencode",0700)<0 && errno!=EEXIST) {
        std::cerr << "FAIL test temporary root\n"; return 1;
    }
    char home[]="/tmp/opencode/atok-test-config-XXXXXX";
    if (!mkdtemp(home)) { std::cerr << "FAIL test config directory\n"; return 1; }
    setenv("FCITX_CONFIG_HOME",home,1);
    std::cout << std::unitbuf;
    try {
        if (argc==2 && std::string(argv[1])=="--ordinary-queue-pressure") {
            ordinaryQueuePressureTest(); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--lifecycle-queue-reservation") {
            lifecycleQueueReservationTest(); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--lifecycle-queue-overflow") {
            lifecycleQueueReservationOverflowTest(); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--lifecycle-decision-reentry") {
            lifecycleDecisionReentryOrderTest(); return 0;
        }
        if (argc==3 && std::string(argv[1])=="--engine-lifecycle-pressure") {
            const std::string mode=argv[2];
            check(mode=="reset" || mode=="deactivate" || mode=="destroy",
                  "unknown lifecycle pressure mode");
            engineLifecycleQueuePressureTest(mode); return 0;
        }
        if (argc==3 && std::string(argv[1])=="--engine-readback-pressure") {
            const std::string mode=argv[2];
            check(mode=="reactivate-character" || mode=="reactivate-mode-cycles" ||
                  mode=="mode-reply-character" || mode=="save",
                  "unknown readback pressure mode");
            engineReadbackQueuePressureTest(mode); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--character-type-save") { propertyAuxCharacterTypeSaveTest(); return 0; }
        if (argc==2 && std::string(argv[1])=="--reset-queue-drain-256") {
            resetQueueDrain256Test(); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--frontend-replay-fifo") {
            frontendReplayFifoTest(); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--reset-barrier-lifecycle") {
            destroyingContextMustNotUpdateUITest(); return 0;
        }
        if (argc==4 && std::string(argv[1])=="--character-type") {
            propertyAuxCharacterTypeTest(argv[2],std::string(argv[3])=="kana"); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--conversion-policy-config") { conversionPolicyConfigTest(); return 0; }
        if (argc==3 && std::string(argv[1])=="--native-forward-modifiers") {
            const std::string mode=argv[2];
            check(mode=="forward" || mode=="prefix" || mode=="consume" || mode=="composing" ||
                  mode=="copy-consume" || mode=="shift" || mode=="multiple" || mode=="delayed" ||
                  mode=="no-code" || mode=="legacy" || mode=="focus-cancel" || mode=="repeat","unknown native modifier mode");
            nativeForwardModifiersTest(mode); return 0;
        }
        if (argc==3 && std::string(argv[1])=="--conversion-trigger") {
            const std::string mode=argv[2];
            check(mode=="idle-cycle" || mode=="compose-henkan" || mode=="compose-muhenkan" ||
                  mode=="pending-compose" || mode=="pending-clear" || mode=="pending-order" ||
                  mode=="idle-remapped" || mode=="idle-unassigned" || mode=="pending-cancel" ||
                  mode=="pending-unassigned" || mode=="pending-off-following" || mode=="pending-refocus" ||
                  mode=="mode-deferred" || mode=="native-prefix-barrier" || mode=="idle-unassigned-shift" ||
                  mode=="policy-1-empty-muhenkan" || mode=="policy-1-empty-henkan" ||
                  mode=="policy-1-compose-muhenkan" || mode=="policy-1-compose-henkan" ||
                  mode=="policy-2-empty-muhenkan" || mode=="policy-2-empty-henkan" ||
                  mode=="policy-2-compose-muhenkan" || mode=="policy-2-compose-henkan" ||
                  mode=="policy-3-empty-muhenkan" || mode=="policy-3-empty-henkan" ||
                  mode=="policy-3-compose-muhenkan" || mode=="policy-3-compose-henkan" ||
                  mode=="policy-3-compose-repeat-muhenkan" || mode=="policy-3-compose-repeat-henkan" ||
                  mode=="policy-4-empty-muhenkan" || mode=="policy-4-empty-henkan" ||
                  mode=="policy-4-compose-muhenkan" || mode=="policy-4-compose-henkan" ||
                  mode=="policy-2-empty-unassigned-muhenkan" ||
                  mode=="policy-3-empty-unassigned-muhenkan" ||
                  mode=="policy-4-empty-unassigned-muhenkan" ||
                  mode=="policy-4-compose-unassigned-muhenkan",
                  "unknown conversion trigger test mode");
            conversionTriggerTest(mode); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--conversion-keymap") { conversionKeyMappingTest(); return 0; }
        if (argc==3 && std::string(argv[1])=="--ctrl-copy-routing") {
            const std::string mode=argv[2];
            check(mode=="idle" || mode=="idle-atok" || mode=="composition" || mode=="pending-clear" || mode=="pending-compose" ||
                  mode=="idle-owned" || mode=="idle-modified" || mode=="mode-deferred" ||
                  mode=="pending-cancel" || mode=="idle-locks",
                  "unknown copy routing test mode");
            ctrlCopyRoutingTest(mode); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--installed-menu") { installedPropertyMenuTest(); return 0; }
        if (argc==2 && std::string(argv[1])=="--installed-dicut-menu") { installedDicutMenuActivationTest(); return 0; }
        if (argc==2 && std::string(argv[1])=="--installed-help-menu") { installedHelpMenuActivationTest(); return 0; }
        if (argc==2 && std::string(argv[1])=="--installed-help-menu-missing") { installedHelpMenuMissingTest(); return 0; }
        if (argc==2 && std::string(argv[1])=="--native-startup-timeout") { nativeStartupTimeoutTest(); return 0; }
        if (argc==3 && std::string(argv[1])=="--check-kana-file") {
            KanaLayout layout; std::string error;
            check(layout.loadFile(argv[2],error),error.c_str());
            for (auto code : {49u,10u,11u,12u,13u,14u,15u,16u,17u,18u,19u,20u,21u,
                              24u,25u,26u,27u,28u,29u,30u,31u,32u,33u,34u,35u,51u,
                              38u,39u,40u,41u,42u,43u,44u,45u,46u,47u,48u,
                              52u,53u,54u,55u,56u,57u,58u,59u,60u,61u}) {
              for (auto modifier : {0u,1u}) {
                auto mapped=layout.map(fcitx::Key(FcitxKey_a,fcitx::KeyStates(modifier),code));
                check(bool(mapped),"selected physical key cannot be mapped");
                std::cout << "keycode=" << code << " shift=" << modifier << " LE keyCode=" << (*mapped)[0]
                          << " keyChar=U+" << std::hex << (*mapped)[1] << std::dec << '\n';
              }
            }
            std::cout << "PASS custom kana file compiled read-only\n"; return 0;
        }
        if (argc==2 && std::string(argv[1])=="--schema2-115-tests") {
            quarantineNoticeIsCorrelatedAndBestEffortTest();
            schema2UnsupportedWorkerErrorIsLocalTest();
            escapeQuarantineNoticeIsBestEffortTest();
            spanLinkQuarantineNoticeIsDeliveredTest();
            quarantineCapabilityIsClearedOnSessionDestroyTest();
            return 0;
        }
        if (argc==2 && std::string(argv[1])=="--q27-quarantine-notice") {
            spanLinkQuarantineNoticeIsDeliveredTest();
            return 0;
        }
        if (argc==2 && std::string(argv[1])=="--reset-escape-quarantine") {
            emptyResetTest(8); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--reset-two-escapes") {
            emptyResetTest(9); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--reset-three-escapes") {
            emptyResetTest(10); return 0;
        }
        if (argc==3 && std::string(argv[1])=="--real") { realTest(argv[2]); return 0; }
        if (argc==3 && std::string(argv[1])=="--real-homonym-cases") { realHomonymCasesTest(argv[2]); return 0; }
        if (argc==3 && std::string(argv[1])=="--real-reset") { realResetTest(argv[2]); return 0; }
        if (argc==3 && std::string(argv[1])=="--real-kana-save") { realKanaSaveTest(argv[2]); return 0; }
        if (argc==3 && std::string(argv[1])=="--real-kana-save-inactive") { realKanaSaveTest(argv[2],true); return 0; }
        if (argc==3 && std::string(argv[1])=="--real-native-save") { realKanaSaveTest(argv[2],false,true); return 0; }
        if (argc==3 && std::string(argv[1])=="--real-native-save-inactive") { realKanaSaveTest(argv[2],true,true); return 0; }
        if (argc==2 && std::string(argv[1])=="--aux-coexist") { auxEngineCoexistenceTest(); return 0; }
        if (argc==5 && std::string(argv[1])=="--real-aux") { realAuxCoexistenceTest(argv[2],argv[3],argv[4]); return 0; }
        if (argc==5 && std::string(argv[1])=="--real-aux-gui-only") { realAuxCoexistenceTest(argv[2],argv[3],argv[4],"gui-only"); return 0; }
        if (argc==5 && std::string(argv[1])=="--real-aux-empty") { realAuxCoexistenceTest(argv[2],argv[3],argv[4],"empty"); return 0; }
        if (argc==5 && std::string(argv[1])=="--real-aux-cancel-before") { realAuxCoexistenceTest(argv[2],argv[3],argv[4],"cancel-before"); return 0; }
        if (argc==2 && std::string(argv[1])=="--unsolicited-after-done") { unsolicitedAfterDoneTest(); return 0; }
        if (argc==2 && std::string(argv[1])=="--destroy-mode-readback") { destroyedContextForcesModeReadbackTest(); return 0; }
        if (argc==2 && std::string(argv[1])=="--destroy-mode-missing-readback") { destroyedContextForcesModeReadbackTest(true); return 0; }
        if (argc==2 && std::string(argv[1])=="--escape-mode-recovery") {
            escapeRecoveryForcesModeReadbackTest(); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--escape-mode-recovery-queue") {
            escapeRecoveryForcesModeReadbackTest(true); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--escape-mode-recovery-reset") {
            escapeRecoveryForcesModeReadbackTest(false,true); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--escape-mode-recovery-save") {
            escapeRecoveryForcesModeReadbackTest(false,false,true); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--escape-mode-recovery-unmappable") {
            escapeRecoveryForcesModeReadbackTest(true,false,false,true); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--escape-mode-recovery-placeholder") {
            escapeRecoveryForcesModeReadbackTest(true,false,false,false,true); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--escape-mode-recovery-stale-epoch") {
            escapeRecoveryForcesModeReadbackTest(true,false,false,false,false,true,false); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--escape-mode-recovery-stale-focus") {
            escapeRecoveryForcesModeReadbackTest(true,false,false,false,false,false,true); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--escape-mode-recovery-priority-failure") {
            escapeRecoveryForcesModeReadbackTest(true,false,false,false,false,false,false,true); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--escape-mode-recovery-actual-key") {
            escapeRecoveryRebasesActualKeyEventTest(); return 0;
        }
        if (argc==2 && std::string(argv[1])=="--handoff-mode") { contextHandoffKeepsVerifiedModeTest(); return 0; }
        propertyAuxMenuTest(); propertyAuxMenuTest(true);
        nativeEngineStartupTest(); nativeWorkerExitDiagnosticTest();
        propertyAuxAutomaticModeTest(false); propertyAuxAutomaticModeTest(true); propertyAuxAutomaticModeTest(false,true);
        destroyedContextForcesModeReadbackTest(); destroyedContextForcesModeReadbackTest(true);
        contextHandoffKeepsVerifiedModeTest();
        escapeRecoveryRebasesActualKeyEventTest();
        unsolicitedAfterDoneTest();
        malformedOptionalDoneTest();
        malformedCorrectionCacheTest();
        miscorrelatedCorrectionCacheMustFailClosedTest();
        currentSpanCacheNormalThenKeyTest();
        currentSpanCacheSchema2ThenKeyTest();
        currentSpanCacheSchemaMismatchThenKeyTest();
        quarantineNoticeIsCorrelatedAndBestEffortTest();
        schema2UnsupportedWorkerErrorIsLocalTest();
        escapeQuarantineNoticeIsBestEffortTest();
        spanLinkQuarantineNoticeIsDeliveredTest();
        currentSpanQuarantineCapabilityTest();
        currentSpanSchema2UnsupportedWorkerIsLocalTest();
        malformedCorrectionMustNotSwallowInputRepliesTest();
        currentSpanCacheTypeMismatchMustFailTest();
        malformedCurrentSpanDoneMustRemainFatalTest();
        protocolTests(); macKanaSampleTest(); connectorConfigTest(); normalTest(); diagnosticIdTest(); kanaStartupTest(false); kanaStartupTest(true);
        kanaStartupTest(false,true); kanaStartupTest(true,true); kanaStartupTest(true,false,true);
        kanaStartupTest(true,true,true);
        for (auto mode : {"id","session","error","oversize","partial","commit-eof","timeout"}) failureTest(mode);
        queueTest(); lifecycleQueueReservationTest(); lifecycleQueueReservationOverflowTest();
        lifecycleDecisionReentryOrderTest();
        cancelQueuedAuxTest(); coreLifecycleTest();
        for (int mode=0;mode<=8;++mode) emptyResetTest(mode);
        for (int mode=0;mode<=8;++mode) resetRaceTest(mode);
        resetQueueLimitTest();
        ordinaryQueuePressureTest();
        resetQueueDrain256Test();
        destroyingContextMustNotUpdateUITest(); ximPresentationAndFocusReturnTest(true); ximPresentationAndFocusReturnTest(false); serialContextHandoffTest(); engineTest(); lateReplyTest(); lateReplyTest(true); candidateTest(); candidateKeyGenerationEngineTest(); auxEngineCoexistenceTest(); securityTest();
        return 0;
    } catch (const std::exception &e) { std::cerr << "FAIL: " << e.what() << '\n'; return 1; }
}
