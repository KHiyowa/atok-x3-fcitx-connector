#ifndef ATOK_FCITX_ENGINE_H
#define ATOK_FCITX_ENGINE_H
#include "async_client.h"
#include "aux_service.h"
#include "kana_layout.h"
#include "connector_config.h"
#include "native_worker.h"
#include "detail_bridge.h"
#ifdef ATOK_DETAIL_KWIN_PLACEMENT
#include "wayland_detail_anchor_controller.h"
#endif
#include <fcitx/inputmethodengine.h>
#include <fcitx/inputcontext.h>
#include <fcitx/instance.h>
#include <fcitx/action.h>

namespace atok {
class Engine : public fcitx::InputMethodEngine {
public:
    explicit Engine(fcitx::Instance *instance);
    ~Engine() override;
    void activate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &) override;
    void deactivate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &) override;
    void reset(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &) override;
    void keyEvent(const fcitx::InputMethodEntry &, fcitx::KeyEvent &) override;
    bool busy() const { return client_.busy(); }
    // True whenever the Engine must read the LE input mode back: the explicit
    // kana/native-save trials and the installed settings GUI (which owns the
    // real save role without any environment opt-in).  This is the Engine-side
    // readback permission and is deliberately separate from the service-only
    // native-save payload permission passed to startAuxService().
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
    };
    // Stable reasons for the opt-in detail diagnostics.  They are emitted as
    // short names so a field report can distinguish a normal empty lookup from
    // a stale reply or a fail-closed protocol fault without logging any body,
    // heading, key text, path or user data.
    enum class DetailReason {
        HelperStarted, HelperUnavailable, FeatureOff,
        SettingsChanged,
        KeyPress, Lookup,
        SnapshotHidden, SnapshotUnfocused, Commit, Reset, Deactivate, Destroy, ContextChange,
        WorkerFailure,
        FetchInvalidated, QueryIssued, QueryQueueFailed, ReplyReceived,
        Displayable, KindEmpty, HomonymSuppressed, InvalidOrdinal, SnapshotNotCurrent, NoReply,
        StaleTicket, StaleEpoch,
        DuplicateReply, ReplySessionMismatch, ReplySideEffect, WorkerError, UnexpectedReply,
        EnsureIssued, EnsureComplete, HiddenHeartbeat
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
    void failure(const std::string &);
    void observeNativeWorkerExit(const char *);
    void clearPanel();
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
    void clearDictionarySearch();
    void sendNavigationCancel();
    void retainDisplayedDictionaries(const std::vector<DictionaryEntry> &entries, bool includeHomonym);
    void syncDetailFeature();
    bool ensureDetailBridge();
    void refreshDetailSettings();
    void queueDetailSettingsProbe();
    void completeDetailReadback(bool valid, const char *queryDoneReason=nullptr,
                                uint32_t request=0);
    void drainDeferredKeysIfReady();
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
    void dispatchDeferredKey(const DeferredKey &);
    bool submitKey(const DeferredKey &);
    bool nativeWayland(const fcitx::InputContext *ic) const;
    void forwardRawKey(fcitx::InputContext *ic, const fcitx::Key &key, bool release, int time);
    fcitx::Instance *instance_;
    AsyncClient client_;
    std::unique_ptr<NativeWorker> nativeWorker_;
    std::unique_ptr<DetailBridge> detailBridge_;
#ifdef ATOK_DETAIL_KWIN_PLACEMENT
    std::unique_ptr<WaylandDetailAnchor> waylandDetailAnchor_;
#endif
    // An explicit helper path selects the executable only; ATOK's detail mode
    // readback remains authoritative and may still disable the feature.
    bool detailEnvExplicit_=false;
    bool detailSettingsAvailable_=false;
    std::string detailHelperPath_;
    std::unique_ptr<fcitx::EventSourceTime> workerReadyTimer_;
    uint64_t workerReadyDeadline_=0;
    bool workerStarting_=false;
    std::deque<DeferredKey> startupKeys_;
    std::unique_ptr<AuxService> auxService_;
    std::unique_ptr<fcitx::SimpleAction> propertyAuxAction_;
    std::unique_ptr<fcitx::SimpleAction> dicutAction_;
    std::unique_ptr<fcitx::SimpleAction> helpAction_;
    std::string propertyAuxLauncher_, propertyAuxSession_, propertyAuxPython_, propertyAuxDisplay_, propertyAuxXauthority_;
    std::string dicutLauncher_, dicutSession_, dicutPython_, dicutDisplay_, dicutXauthority_;
    std::string helpOpener_;
    bool installedGui_=false, installedDicut_=false, nativeRequested_=false;
    std::string guiLauncher_, guiPython_, installedSocketPath_;
    bool compositionActive_=false;
    ConnectorConfig config_;
    std::unique_ptr<KanaLayout> kanaLayout_=std::make_unique<KanaLayout>();
    bool layoutConfigValid_=true;
    bool kanaMode_=false;
    bool alphabetCharacterType_=false, characterTypeKnown_=false, characterTypeQueryPending_=false, characterTypeReplySeen_=false, characterTypeFailed_=false;
    Bytes characterTypeReplyBytes_;
    bool propertyModeOptIn_=false, propertyNativeSaveOptIn_=false, modeQueryPending_=false, modeKnown_=false;
    bool modeReplySeen_=false;
    int queriedMode_=-1;
    Bytes modeReplyBytes_;
    enum class DetailMode { Unknown, Disabled, Manual, Automatic, Failed };
    DetailMode detailMode_=DetailMode::Unknown;
    bool detailSettingsPending_=false, detailSettingsAttempted_=false;
    bool detailSettingsProbeSeen_=false, detailSettingsProbeIdle_=false, detailSettingsProbeError_=false;
    bool detailSettingsReplySeen_=false, detailSettingsQueryError_=false;
    bool detailSettingsQuerySnapshotSeen_=false, detailSettingsQuerySnapshotIdle_=false;
    uint64_t detailSettingsGeneration_=1;
    Bytes detailSettingsReplyBytes_;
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
    uint64_t epoch_=1;
    uint64_t focusGeneration_=1;
    uint64_t conversionOffFromEpoch_=0, conversionOffToEpoch_=0;
    uint64_t conversionOffFocusGeneration_=0;
    uint32_t conversionOffSession_=0;
    uint64_t compositionGeneration_=1, detailTicket_=0, detailContextGeneration_=1;
    uint32_t detailRequestId_=0;
    uint32_t detailExpectedOrdinal_=0;
    std::string detailExpectedPageKey_, detailExpectedPreedit_;
    bool detailReplySeen_=false;
    DetailData pendingDetail_;
    DictionariesData pendingDictionaries_;
    AudioAssembly pendingAudio_;
    bool pendingAudioFailed_=false;
    uint32_t pendingAudioRequestId_=0;
    bool dictionaryReplySeen_=false, dictionaryQueryActive_=false;
    uint32_t dictionaryRequestId_=0;
    // The fixed BasicAux ensure is sent at most once per composition lifetime
    // (first automatic display, or after a real close/session boundary).  The
    // read-only GetDetail remains the only per-candidate cache read.
    bool detailEnsureSent_=false;
    bool detailEnsuring_=false;
    bool detailEnsureSnapshotSeen_=false;
    // The body currently shown by the helper is retained independently of the
    // in-flight request.  An empty/invalid reply never tears it down.
    bool detailDisplayed_=false;
    SnapshotData detailDisplaySnapshot_;
    bool detailDisplaySnapshotValid_=false;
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
    std::string preferredElectronicDictionary_;
    bool detailSelectionPending_=false;
    uint32_t detailSelectionFamily_=0;
    std::string detailSelectionDictionaryId_;
    SnapshotData detailSelectionSnapshot_;
    bool detailSelectionSnapshotValid_=false;
    uint64_t detailDisplayGeneration_=0;
    uint32_t detailDisplayOrdinal_=0;
    bool detailDisplayCurrentSpan_=false, detailCurrentSpanPending_=false;
    uint64_t detailSpanInputGeneration_=0;
    std::string detailSpanExpectedPreedit_;
    int detailSpanExpectedCaret_=0;
    bool detailSpanSnapshotSeen_=false, detailSpanReplySeen_=false;
    std::string detailDisplayDictionary_="homonym";
    uint64_t dictionaryAvailabilitySerial_=0, dictionaryAvailabilityInputGeneration_=0;
    uint64_t dictionaryAvailabilityPendingInputGeneration_=0, dictionaryAvailabilityPendingEpoch_=0;
    uint32_t dictionaryAvailabilityPendingSession_=0, dictionaryAvailabilityPendingOrdinal_=0;
    bool dictionaryAvailabilityPending_=false;
    std::string dictionaryAvailabilityPendingPage_, dictionaryAvailabilityLastPage_;
    // Narrow SearchDictionary transaction. It is internal (never an AUX
    // command) and is issued only from a viewer click. The displayed
    // dictionary cache retains just the ids needed to validate the source tab
    // identity, including the combined homonym identity.
    bool dictionarySearchPending_=false;
    uint64_t dictionarySearchTicket_=0;
    uint64_t dictionarySearchEpoch_=0;
    uint64_t dictionarySearchContextGeneration_=0;
    uint64_t dictionarySearchGeneration_=0;
    uint32_t dictionarySearchSession_=0;
    uint32_t dictionarySearchOrdinal_=0;
    uint32_t dictionarySearchRequestId_=0;
    uint32_t dictionarySearchReplyOrdinal_=0;
    bool dictionarySearchReplySeen_=false, dictionarySearchMiss_=false;
    std::string dictionarySearchWord_, dictionarySearchSourceId_;
    std::string dictionarySearchToken_, dictionarySearchRequestToken_;
    DictionaryEntry pendingDictionarySearchEntry_;
    Text pendingDictionarySearchHeadword_;
    std::vector<std::string> detailDisplayDictionaryIds_;
    uint64_t navigationSerial_=0;
    // A completed press may still have local pass-through work (its key
    // release) queued.  Defer one query until that work has drained instead
    // of losing the description or refreshing an older snapshot.
    std::unique_ptr<fcitx::EventSourceTime> detailQueryTimer_;
    bool detailQueryPending_=false;
    bool detailImmediateRequested_=false;
    uint64_t detailPendingEpoch_=0;
    uint32_t detailPendingSession_=0;
    uint32_t detailPendingOrdinal_=0;
    uint64_t detailPendingGeneration_=0;
    int detailQueryRetries_=0;
    SnapshotData latestSnapshot_;
    bool latestSnapshotValid_=false;
    std::deque<DeferredKey> deferredKeys_;
    bool candidatesVisible_=false;
    bool predictionVisible_=false, predictionReplySeen_=false, predictionSnapshotSeen_=false, predictionPoisoned_=false;
    bool predictionDisabled_=false;
    uint64_t predictionGeneration_=0, predictionInputGeneration_=0;
    bool predictionLookupPending_=false;
    uint32_t predictionLookupRetries_=0;
    uint32_t predictionRequestId_=0, predictionRevisionHi_=0, predictionRevisionLo_=0;
    SnapshotData predictionSnapshot_;
    SnapshotData predictionExpectedSnapshot_;
    std::vector<Text> predictionCandidates_;
    uint32_t predictionCursor_=0, predictionKind_=0;
    // One fixed explanation query per KEY press Done. Only one is in flight at
    // any time (the client is strictly serialized); a stale or malformed reply
    // never changes the last displayed pane.
    bool explainDisabled_=false, explainQueryPending_=false;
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
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> destroyWatcher_;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> cursorWatcher_;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> conversionTriggerWatcher_;
    std::unique_ptr<fcitx::HandlerTableEntry<fcitx::EventHandler>> focusInWatcher_, focusOutWatcher_;
    bool replayingConversionTrigger_=false;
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
