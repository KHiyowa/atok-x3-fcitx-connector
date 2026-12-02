#ifndef ATOK_FCITX_ENGINE_H
#define ATOK_FCITX_ENGINE_H
#include "async_client.h"
#include "aux_service.h"
#include "kana_layout.h"
#include "connector_config.h"
#include "native_worker.h"
#include "detail_bridge.h"
#include "insert_nonce.h"
#include "home_release.h"
#ifdef ATOK_DETAIL_KWIN_PLACEMENT
#include "wayland_detail_anchor_controller.h"
#endif
#include <fcitx/inputmethodengine.h>
#include <fcitx/inputcontext.h>
#include <fcitx/instance.h>
#include <fcitx/action.h>
#include <unordered_map>

namespace atok {
class Engine : public fcitx::InputMethodEngine {
    friend struct EngineQuarantineTestAccess;
public:
    explicit Engine(fcitx::Instance *instance);
    ~Engine() override;
    void activate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &) override;
    void deactivate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &) override;
    void reset(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &) override;
    void keyEvent(const fcitx::InputMethodEntry &, fcitx::KeyEvent &) override;
    bool busy() const { return client_.busy(); }
    // Kana/native-save trials and the installed settings GUI require an LE
    // readback. Keep this separate from native-save payload permission.
    bool modeReadbackEnabled() const {
        return propertyModeOptIn_ || propertyNativeSaveOptIn_ || installedGui_;
    }
    const fcitx::Configuration *getConfig() const override { return &config_; }
    void setConfig(const fcitx::RawConfig &) override;
    void reloadConfig() override;
private:
    struct PendingKey {
        fcitx::Key raw;
        int time;
        std::array<uint32_t, 3> wire;
        bool forwarded=false;
        uint64_t token=0;
        uint64_t recoveryKeyId=0;
    };
    // Stable reasons for the opt-in detail diagnostics.  They are emitted as
    // short names so a field report can distinguish a normal empty lookup from
    // a stale reply or a fail-closed protocol fault without logging any body,
    // heading, key text, path or user data.
    enum class DetailReason {
        HelperStarted, HelperUnavailable, FeatureOff,
        Insert, InsertCancelled,
        SettingsChanged,
        KeyPress, Lookup,
        SnapshotHidden, SnapshotUnfocused, Commit, Reset, Deactivate, Destroy, ContextChange,
        WorkerFailure,
        FetchInvalidated, QueryIssued, QueryQueueFailed, ReplyReceived,
        Displayable, KindEmpty, HomonymSuppressed, InvalidOrdinal, SnapshotNotCurrent, NoReply,
        StaleTicket, StaleEpoch,
        DuplicateReply, ReplySessionMismatch, ReplySideEffect, WorkerError, UnexpectedReply,
        EnsureIssued, EnsureComplete, HiddenHeartbeat, CacheReplyMalformed
    };
    static const char *detailReasonName(DetailReason);
    void traceDetail(const char *event, DetailReason, int kind=-1, uint32_t request=0,
                     uint32_t ordinal=0, uint64_t generation=0, uint64_t ticket=0);
    void traceCursor(const char *reason, fcitx::InputContext *ic);
    // Fixed, content-private settings readback/GUI diagnostics.  Event and
    // reason are caller-selected fixed literals/enums; no dynamic error text,
    // mode value, profile label, path or user setting is emitted.
    void traceSettings(const char *event, const char *reason, uint32_t request=0);
    // Separate fixed schema for the optional electronic-dictionary transaction.
    // The homonym `kind` field is never reused as a dictionary entry count.
    void traceDictionary(const char *state, uint32_t request, uint32_t ordinal,
                         size_t entries, int replySeen, uint32_t code, uint64_t ticket);
    void reply(const Request &, const Reply &);
    // Feature-local reply handlers. reply() is only the fixed arbitration
    // order; ownership/staleness checks remain with the transaction handler.
    void handlePredictionReply(const Request &, const Reply &);
    void handleAudioChunkReply(const Request &, const Reply &);
    void handleCurrentSpanReply(const Request &, const Reply &);
    void handleDetailSettingsProbeReply(const Request &, const Reply &);
    void handleDetailSettingsQueryReply(const Request &, const Reply &);
    void handleCandidateKeyReply(const Request &, const Reply &);
    void refreshCandidateKeyPolicy();
    void handleDictionaryAvailabilityReply(const Request &, const Reply &);
    void handleEnsureDetailReply(const Request &, const Reply &);
    void handleGetDetailReply(const Request &, const Reply &);
    void handleQueryDictionariesReply(const Request &, const Reply &);
    void handleSearchDictionaryReply(const Request &, const Reply &);
    void handleInputReply(const Request &, const Reply &);
    void failure(const std::string &);
    void observeNativeWorkerExit(const char *);
    void clearPanel();
    void clearInputQuarantineStatus();
    void detachInputQuarantineStatus();
    void syncInputQuarantineStatus();
    void destroyContext(fcitx::InputContext *);
    void showCandidates(const SnapshotData &);
    void lookup(uint64_t generation, uint32_t action, uint32_t ordinal);
    void clearPrediction(bool updateUI=true);
    // Returns true when the query was enqueued. A false result caused by a
    // temporary busy/snapshot condition keeps predictionLookupPending_ armed
    // for the client's idle drain; a permanent ineligibility clears it.
    bool maybeQueryPrediction(const Request &);
    // Proofreading explanation (0x87 ExplainView) is a separate optional,
    // read-only cache query issued once after a KEY transaction. It is not
    // gated by the homonym-detail setting: the LE's own 0x87 emission decides
    // whether an explanation exists. Failures close only this pane.
    void maybeQueryExplain(const Request &);
    void explainReply(const Request &, const Reply &);
    void failExplainClosed(const char *reason);
    void closeExplainPane(const char *reason);
    void traceExplain(const char *event, const char *reason, uint64_t revision,
                      size_t lines, int visible);
    // One-shot re-evaluation of the prediction lookup on the client's drain
    // boundary: a queued local key release/passthrough can busy the client
    // exactly where the final KEY's Done would issue the query.
    void retryPredictionLookup();
    // Fetch invalidation only abandons the pending GetDetail request.  The
    // already displayed body belongs to a separate lifetime and survives
    // candidate movement; hideDetail() is reserved for real close boundaries.
    void clearDetailFetch();
    // A user SHOW notification selects rather than replaces an existing detail
    // snapshot. The request survives the asynchronous first display and is
    // dropped by any fetch/close invalidation boundary.
    void requestDetailSelection(uint32_t family, const std::string &targetDictionaryId,
                                const SnapshotData &expectedSnapshot);
    void applyDetailSelection();
    void clearDetailSelection();
    void hideDetail(DetailReason);
    void syncDetailAnchor();
#ifdef ATOK_DETAIL_KWIN_PLACEMENT
    DetailAnchorRequest detailAnchorRequest();
#endif
    void stopDetailAudio();
    void failDetailClosed(DetailReason);
    void maybeQueryDetail(const Request &);
    void scheduleDetailRetry();
    void issueDetailRequest();
    void issueDetailEnsure();
    void issueDetailQuery();
    void requestDictionaryAvailability();
    // Explicit internal-link traversal. The viewer's authenticated click is
    // the only trigger; an obsolete/stale action is ignored without disabling
    // the optional detail feature.
    void navigationAction(const DetailNavigationAction &);
    void navigationApplied(const DetailNavigationApplied &);
    void detailInsertAction(const DetailInsertAction &);
    void clearDetailInsert();
    void cancelDetailInsert(const char *why, uint32_t request=0);
    void commitDetailInsert();
    void clearDictionarySearch();
    void sendNavigationCancel();
    void sendNavigationCancel(const DetailNavigationAction &);
    void clearSpanLinkLedger();
    void retainDisplayedDictionaries(const std::vector<DictionaryEntry> &entries, bool includeHomonym);
    void syncDetailFeature();
    bool ensureDetailBridge();
    void refreshDetailSettings();
    void queueDetailSettingsProbe();
    void completeDetailReadback(bool valid, const char *queryDoneReason=nullptr,
                                uint32_t request=0);
    void drainDeferredKeysIfReady();
    void retryRecoveryModeReadback();
    void rebaseQueuedKeysAfterRecovery();
    void tryResumePendingHandoff();
    void handlePropertySaveCompletion(bool ok);
    enum class ReadbackEnqueue { Queued, Deferred, Failed };
    ReadbackEnqueue queueModeReadback(bool recovery);
    ReadbackEnqueue queueCharacterTypeReadback(bool recovery);
    bool retryDeferredReadbacks();
    void traceLifecycle(const char *, fcitx::InputContext *, fcitx::EventType);
    void routeConversionTrigger(fcitx::KeyEvent &, bool barrierReserved=false,
                                uint64_t capturedFocusGeneration=0);
    void routeQueuedFrontendKey(fcitx::KeyEvent &, bool barrierReserved=false,
                                uint64_t capturedFocusGeneration=0);
    void openPropertyAux();
    void openDicUT();
    void openHelp();
    bool startAuxService(const std::string &path, bool allowKanaSave, bool allowNativeSave,
                         bool allowDicut, bool installed);
    struct DeferredKey {
        fcitx::Key raw; bool release; int time; uint64_t epoch;
        bool conversionTrigger=false, frontendReplay=false;
        uint64_t focusGeneration=0;
    };
    bool dispatchDeferredKey(const DeferredKey &);
    void discardDeferredKeys();
    bool deferForQueuePressure(DeferredKey key, bool front=false);
    bool drainingDeferredKeys_=false;
    bool queuePressureDeferred_=false;
    bool submitKey(const DeferredKey &);
    bool nativeWayland(const fcitx::InputContext *ic) const;
    void forwardRawKey(fcitx::InputContext *ic, const fcitx::Key &key, bool release, int time);
    fcitx::Instance *instance_;
    AsyncClient client_;
    std::unique_ptr<NativeWorker> nativeWorker_;
    std::unique_ptr<DetailChildReaper> detailChildReaper_;
    std::unique_ptr<DetailBridge> detailBridge_;
    uint64_t lastDetailHelperRestartNs_=0;
#ifdef ATOK_DETAIL_KWIN_PLACEMENT
    std::unique_ptr<WaylandDetailAnchor> waylandDetailAnchor_;
#endif
    // An explicit helper path selects the executable only; ATOK's detail mode
    // readback remains authoritative and may still disable the feature.
    bool detailEnvExplicit_=false;
    std::string detailHelperPath_;
    std::unique_ptr<fcitx::EventSourceTime> workerRetryTimer_;
    uint64_t workerRetryDelay_=1000000;
    bool workerRetryInCallback_=false;
    bool workerRetryEligible_=false;
    void armWorkerRetry();
    bool restartWorker(fcitx::InputContext *ic);
    bool startSession(fcitx::InputContext *ic);
    void finishActivate(fcitx::InputContext *ic, bool handoff=false);
    void restartAuxAfterRecovery();
    std::unique_ptr<fcitx::EventSourceTime> workerReadyTimer_;
    uint64_t workerReadyDeadline_=0;
    bool workerStarting_=false;
    std::deque<DeferredKey> startupKeys_;
    std::unique_ptr<AuxService> auxService_;
    std::string auxServicePath_;
    bool auxServiceKanaSave_=false, auxServiceNativeSave_=false;
    bool auxServiceDicut_=false, auxServiceInstalled_=false;
    bool auxServiceNeedsRestart_=false;
    std::unique_ptr<fcitx::SimpleAction> propertyAuxAction_;
    std::unique_ptr<fcitx::SimpleAction> dicutAction_;
    std::unique_ptr<fcitx::SimpleAction> helpAction_;
    std::unique_ptr<fcitx::SimpleAction> quarantineAction_;
    bool inputQuarantined_=false;
    uint32_t inputQuarantineSession_=0;
    std::string propertyAuxLauncher_, propertyAuxSession_, propertyAuxPython_, propertyAuxDisplay_, propertyAuxXauthority_;
    std::string dicutLauncher_, dicutSession_, dicutPython_, dicutDisplay_, dicutXauthority_;
    std::string helpOpener_;
    bool installedGui_=false, installedDicut_=false, nativeRequested_=false;
    std::string guiLauncher_, guiPython_, installedSocketPath_;
    bool compositionActive_=false;
    ConnectorConfig config_;
    std::unique_ptr<KanaLayout> kanaLayout_=std::make_unique<KanaLayout>();
    bool kanaMode_=false;
    bool alphabetCharacterType_=false, characterTypeKnown_=false, characterTypeQueryPending_=false, characterTypeReplySeen_=false, characterTypeFailed_=false;
    Bytes characterTypeReplyBytes_;
    bool propertyModeOptIn_=false, propertyNativeSaveOptIn_=false, modeQueryPending_=false, modeKnown_=false;
    bool modeQueryDeferred_=false, characterTypeQueryDeferred_=false;
    bool recoveryModeReadbackPending_=false, recoveryCharacterReadbackPending_=false;
    bool recoveryKeyRebasePending_=false;
    // Epoch owning each pending readback; stale DONE replies must not clear newer work.
    uint64_t modeQueryEpoch_=0, characterTypeQueryEpoch_=0;
    bool modeReplySeen_=false;
    int queriedMode_=-1;
    Bytes modeReplyBytes_;
    enum class DetailMode { Unknown, Disabled, Manual, Automatic, Failed };
    // The optional detail feature has deliberately separate lifetimes:
    //  - detailFetch_ owns the in-flight request/ensure/current-span
    //    transaction and its staged reply/audio. Any input or close boundary
    //    abandons it.
    //  - detailDisplay_ owns what the helper currently shows and the identity
    //    captured when it was shown. It survives fetch invalidation.
    //  - detailSelection_ is a one-shot SHOW notification waiting for a
    //    matching display; it never replaces the visible body by itself.
    struct DetailFetchState {
        // Same width as compositionGeneration_ and Request::auxTag. A
        // truncating ticket would stop matching the local AuxService route.
        uint64_t ticket=0;
        uint32_t requestId=0;
        uint32_t expectedOrdinal=0;
        std::string expectedPageKey, expectedPreedit;
        bool replySeen=false;
        DetailData detail;
        DictionariesData dictionaries;
        bool dictionaryReplySeen=false, dictionaryQueryActive=false;
        uint32_t dictionaryRequestId=0;
        AudioAssembly audio;
        bool audioFailed=false;
        uint32_t audioRequestId=0;
        bool ensureSent=false, ensuring=false, ensureSnapshotSeen=false;
        bool currentSpanPending=false;
        uint64_t spanInputGeneration=0;
        std::string spanExpectedPreedit;
        int spanExpectedCaret=0;
        bool spanSnapshotSeen=false, spanReplySeen=false;
        // One-shot quiet reservation for the read-only cache query. A
        // completed press may still have local pass-through work (its key
        // release) queued, so the query is deferred until that work drains.
        std::unique_ptr<fcitx::EventSourceTime> queryTimer;
        bool queryPending=false, immediateRequested=false;
        uint64_t pendingEpoch=0;
        uint32_t pendingSession=0, pendingOrdinal=0;
        uint64_t pendingGeneration=0;
        int queryRetries=0;
    };
    // Error replies precede DONE. Keep the narrowly recoverable local ENSURE
    // rejection outside DetailFetchState: hideDetail() clears that state, but
    // the matching DONE still has to be consumed without touching a newer pane.
    struct LocalEnsureReject {
        bool pending=false;
        uint64_t ticket=0, epoch=0;
        uint32_t session=0, errorCode=0, request=0;
    } localEnsureReject_;
    // Snapshot receipt belongs to a wire transaction, not the fetch lifetime:
    // input can invalidate that ticket before its ERROR/DONE arrives.
    struct EnsureReplyObservation {
        bool valid=false, snapshotSeen=false;
        uint64_t ticket=0, epoch=0;
        uint32_t session=0, request=0;
    } ensureReplyObservation_;
    struct DetailDisplayState {
        bool displayed=false;
        SnapshotData snapshot;
        bool snapshotValid=false;
        uint64_t generation=0;
        uint32_t ordinal=0;
        bool currentSpan=false;
        std::string dictionary="homonym";
        std::vector<std::string> dictionaryIds;
        uint64_t contextGeneration=1;
        std::string preferredDictionary;
        // Provenance from the q26 correction-span root. It is discarded when
        // input/display identity changes and after a result whose viewer-side
        // consumption cannot be acknowledged.
        uint32_t spanLinkOriginRequest=0;
        uint32_t spanLinkRootSourceIndex=0;
        uint64_t spanLinkInputGeneration=0;
        uint64_t spanLinkEpoch=0;
        bool spanLinkCorrection=false;
        bool spanRootValid=false, spanLinkNavigated=false;
        std::string spanRootTitle, spanRootDictionary;
        std::vector<DictionaryEntry> spanRootEntries;
        struct AppliedPage {
            std::string pageToken;
            std::string displayToken;
            std::string requestToken;
            std::string dictionaryId;
            std::string expectedDictionaryId;
            uint64_t revision=0;
            uint64_t epoch=0;
            uint32_t originRequest=0, sourceIndex=0;
            std::vector<std::string> words;
            std::string acknowledgedWord;
            bool applied=false;
        };
        std::vector<AppliedPage> appliedPages;
    };
    struct DetailSelectionState {
        bool pending=false;
        uint32_t family=0;
        std::string dictionaryId;
        SnapshotData snapshot;
        bool snapshotValid=false;
    };
    struct DetailSettingsState {
        DetailMode mode=DetailMode::Unknown;
        bool pending=false, attempted=false;
        bool probeSeen=false, probeIdle=false, probeError=false;
        bool replySeen=false, queryError=false;
        bool querySnapshotSeen=false, querySnapshotIdle=false;
        uint64_t generation=1;
        Bytes replyBytes;
        bool available=false;
    };
    struct CandidateKeyState {
        bool alphabet=false;
        bool pending=false;
        uint64_t generation=1;
        uint64_t inputGeneration=0;
        uint32_t token=30;
        bool replySeen=false, error=false;
        bool snapshotSeen=false;
        SnapshotData snapshot;
        Bytes replyBytes;
    };
    struct DictionaryAvailabilityState {
        uint64_t serial=0, inputGeneration=0;
        uint64_t pendingInputGeneration=0, pendingEpoch=0;
        uint32_t pendingSession=0, pendingOrdinal=0;
        bool pending=false;
        std::string pendingPage, lastPage;
    };
    // Narrow SearchDictionary transaction. It is internal (never an AUX
    // command) and is issued only from a viewer click.
    struct DictionarySearchState {
        bool pending=false;
        bool spanLink=false;
        bool requiresApplyAck=false;
        uint64_t ticket=0, epoch=0, contextGeneration=0, generation=0;
        uint32_t session=0, ordinal=0, requestId=0, replyOrdinal=0;
        bool replySeen=false, miss=false;
        uint32_t spanOriginRequest=0, spanRootSourceIndex=0;
        uint64_t spanLinkInputGeneration=0;
        std::string word, sourceId;
        std::string sourcePageToken;
        uint64_t sourcePageRevision=0;
        std::vector<std::string> chainWords;
        std::string token, requestToken;
        DictionaryEntry entry;
        Text headword;
    };
    struct DetailInsertState {
        bool pending=false;
        bool escapeIssued=false;
        std::string text;
        std::string requestToken;
        uint32_t session=0;
        uint64_t epoch=0, focusGeneration=0, contextGeneration=0, compositionGeneration=0;
        uint32_t ordinal=0;
        std::string dictionaryId;
        bool currentSpan=false;
        SnapshotData sourceState;
        SnapshotData verifiedState;
        bool verifiedValid=false;
    };
    struct PredictionState {
        bool visible=false, replySeen=false, snapshotSeen=false, poisoned=false;
        bool disabled=false;
        uint64_t generation=0, inputGeneration=0;
        bool lookupPending=false;
        uint32_t lookupRetries=0;
        uint32_t requestId=0, revisionHi=0, revisionLo=0;
        SnapshotData snapshot, expectedSnapshot;
        std::vector<Text> candidates;
        uint32_t cursor=0, kind=0;
    };
    DetailSettingsState detailSettings_;
    CandidateKeyState candidateKeys_;
    fcitx::TrackableObjectReference<fcitx::InputContext> context_;
    uint32_t session_=0, nextSession_=1;
    bool active_=false, created_=false, failed_=false;
    bool handoffReady_=false;
    fcitx::TrackableObjectReference<fcitx::InputContext> pendingHandoffTarget_;
    bool handoffCancel_=false;
    bool traceLifecycle_=false;
    bool traceDetail_=false;
    bool resetChecking_=false, resetEmpty_=false;
    bool resetCancel_=false, resetSawState_=false;
    unsigned resetEscapeAttempts_=0;
    uint64_t epoch_=1;
    uint64_t focusGeneration_=1;
    uint64_t conversionOffFromEpoch_=0, conversionOffToEpoch_=0;
    uint64_t conversionOffFocusGeneration_=0;
    uint32_t conversionOffSession_=0;
    uint64_t compositionGeneration_=1;
    // The fixed BasicAux ensure is sent at most once per composition lifetime
    // (first automatic display, or after a real close/session boundary). The
    // read-only GetDetail remains the only per-candidate cache read.
    // The body currently shown by the helper is retained independently of the
    // in-flight request; an empty/invalid reply never tears it down.
    DetailFetchState detailFetch_;
    DetailDisplayState detailDisplay_;
    uint64_t lastWindowActionSequence_=0;
    SnapshotData keyActionSnapshot_;
    uint32_t keyActionSnapshotSession_=0;
    uint64_t keyActionSnapshotEpoch_=0;
    SnapshotData keyActionPreviousSnapshot_;
    bool keyActionPreviousSnapshotValid_=false;
    bool keyActionSnapshotPending_=false;
    // A product HIDE closes the detail window, but the same KEY's authenticated
    // snapshot still owns the independent q23/q25 queries in this transaction.
    // Keep it aside so the close cannot suppress the correction tooltip or the
    // explanation query; the detail auto-open path must not consume it.
    SnapshotData keyActionHideQuerySnapshot_;
    bool keyActionHideQuerySnapshotValid_=false;
    bool explainKeyClosePending_=false;
    DetailSelectionState detailSelection_;
    DictionaryAvailabilityState dictionaryAvailability_;
    // The displayed dictionary cache retains just the ids needed to validate
    // the source tab identity, including the combined homonym identity.
    DictionarySearchState dictionarySearch_;
    DetailInsertState detailInsert_;
    uint32_t cancelledInsertRequest_=0;
    uint64_t insertBlockedDisplay_=0;
    InsertNonceTracker insertNonceTracker_;
    bool detailInsertEnabled_=false, detailInsertSpanEnabled_=false;
    uint64_t navigationSerial_=0;
    // A completed press may still have local pass-through work (its key
    // release) queued.  Defer one query until that work has drained instead
    // of losing the description or refreshing an older snapshot.
    SnapshotData latestSnapshot_;
    bool latestSnapshotValid_=false;
    std::deque<DeferredKey> deferredKeys_;
    HomeReleaseGuard spanHomeRelease_;
    bool candidatesVisible_=false;
    PredictionState prediction_;
    // One fixed explanation query per KEY press Done. Only one is in flight at
    // any time (the client is strictly serialized); a stale or malformed reply
    // never changes the last displayed pane.
    bool explainDisabled_=false, explainQueryPending_=false;
    uint32_t explainTransientFailureCode_=0;
    bool explainReplySeen_=false, explainSnapshotSeen_=false, explainFault_=false;
    bool explainDisplayed_=false;
    uint64_t explainInputGeneration_=0, explainExpectedEpoch_=0;
    uint64_t explainAppliedRevision_=0, explainAppliedSession_=0;
    uint64_t explainDisplaySerial_=0;
    uint32_t explainRequestId_=0;
    std::string explainExpectedPreedit_;
    SnapshotData explainExpectedSnapshot_;
    ExplainData pendingExplain_;
    uint64_t candidateGeneration_=0;
    std::shared_ptr<int> candidateLifetime_=std::make_shared<int>(0);
    std::deque<PendingKey> keys_;
    std::deque<uint32_t> nativeForwardedCodes_;
    uint64_t nextPendingKeyToken_=1;
    uint64_t nextRecoveryModeKeyId_=1;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> destroyWatcher_;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> cursorWatcher_;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> conversionTriggerWatcher_;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> focusInWatcher_, focusOutWatcher_;
    bool replayingConversionTrigger_=false;
    bool replayingConversionGlobalOnly_=false;
    fcitx::InputContext *frontendReplayContext_=nullptr;
    fcitx::Key frontendReplayRaw_;
    bool frontendReplayRelease_=false;
    int frontendReplayTime_=0;
    uint64_t frontendReplayEpoch_=0, frontendReplayFocusGeneration_=0;
    std::unordered_map<uint32_t, ConversionKeyAction> conversionPressActions_;
    uint64_t conversionReplayToken_=0;
    std::optional<Request> conversionReplayRequest_;
    size_t conversionBarrierPending_=0;
    std::string lastCursorSample_;
    uint32_t cursorSamples_=0;
    std::unique_ptr<fcitx::EventSourceTime> heartbeat_;
    // Nonblocking, bounded waitpid observation for native-worker diagnostics.
    std::unique_ptr<fcitx::EventSourceTime> workerExitTimer_;
    std::string workerExitContext_;
    pid_t workerExitPid_=-1;
    int workerExitAttempts_=0;
};
} // namespace atok
#endif
