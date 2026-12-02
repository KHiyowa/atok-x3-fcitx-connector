#include "engine.h"
#include "engine_internal_helpers.h"
#ifdef ATOK_DETAIL_KWIN_PLACEMENT
#include <fcitx/inputpanel.h>
#include <fcitx-utils/capabilityflags.h>
#include <fcitx/userinterfacemanager.h>
#endif
#include "keymap.h"
#include "kana_save_policy.h"
#include "trace_flags.h"
#include <fcitx/inputpanel.h>
#include <fcitx/candidatelist.h>
#include <fcitx-utils/log.h>
#include <fcitx-utils/misc.h>
#include <fcitx/statusarea.h>
#include <fcitx-config/iniparser.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <limits>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <string_view>
#include <vector>

#ifndef ATOK_DEFAULT_GUI_LAUNCHER
#define ATOK_DEFAULT_GUI_LAUNCHER "/usr/lib/atokx3/atokx3-tool.py"
#endif
#ifndef ATOK_DEFAULT_GUI_PYTHON
#define ATOK_DEFAULT_GUI_PYTHON "/usr/bin/python3"
#endif
#ifndef ATOK_DEFAULT_HELP_OPENER
#define ATOK_DEFAULT_HELP_OPENER "/usr/lib/atokx3/atokx3-help-opener"
#endif
// Installed standalone detail viewer.  The explicit ATOK_FCITX_DETAIL_HELPER
// override stays available for isolated trials; otherwise the addon option
// enables this installed artifact through the same safety check.
#ifndef ATOK_DEFAULT_DETAIL_VIEWER
#define ATOK_DEFAULT_DETAIL_VIEWER "/usr/lib/atokx3/atok-detail-viewer"
#endif

namespace atok {
using namespace detail_internal;
namespace {
bool nativeModifierKey(fcitx::KeySym sym) {
    return sym==FcitxKey_Shift_L || sym==FcitxKey_Shift_R ||
        sym==FcitxKey_Control_L || sym==FcitxKey_Control_R ||
        sym==FcitxKey_Alt_L || sym==FcitxKey_Alt_R ||
        sym==FcitxKey_Meta_L || sym==FcitxKey_Meta_R ||
        sym==FcitxKey_Super_L || sym==FcitxKey_Super_R ||
        sym==FcitxKey_Hyper_L || sym==FcitxKey_Hyper_R;
}
// Installed settings GUI: an absolute, real (lstat, so a final symlink is
// rejected) file owned by root or this user, never group/other writable.
// lstat still resolves symlinked directories such as the merged-/usr lib path,
// which is what lets a root-installed launcher live under /usr/lib.
// The loader interpreter must also be executable; the launcher script is read.
bool safeInstalledFile(const std::string &path, bool requireExecutable) {
    struct stat st{};
    if (path.empty() || path[0]!='/' || lstat(path.c_str(),&st)<0 || !S_ISREG(st.st_mode)) return false;
    if (st.st_uid!=0 && st.st_uid!=geteuid()) return false;
    if (st.st_mode & 0022) return false;
    if (requireExecutable) return (st.st_mode & 0111) && access(path.c_str(),X_OK)==0;
    return access(path.c_str(),R_OK)==0;
}
// Distro interpreters are commonly symlinks into merged /usr (for example
// /usr/bin/python3 -> python3.14), so the resolved target is validated here.
// The launcher script itself still refuses a final symlink via
// safeInstalledFile, keeping the engine and the standalone CLI consistent.
bool safeInstalledInterpreter(const std::string &path) {
    struct stat st{};
    if (path.empty() || path[0]!='/' || stat(path.c_str(),&st)<0 || !S_ISREG(st.st_mode)) return false;
    if (st.st_uid!=0 && st.st_uid!=geteuid()) return false;
    if (st.st_mode & 0022) return false;
    return (st.st_mode & 0111) && access(path.c_str(),X_OK)==0;
}
bool ipcDiagnostic() {
    const char *value=std::getenv("ATOK_IPC_DIAG");
    return value && std::string_view(value)=="1";
}
// Keep the native GTK client's 1500 ms quiet interval for the first display
// only. Once a detail window is displayed, candidate changes refresh it without
// imposing an additional artificial delay.
// Accuracy 1 us keeps the deadline exact; the unit fixtures measure the same
// native cadence instead of a shorter test-only delay.
constexpr uint64_t kNativeSelectionDelayUsec=1500000;
// A skipped prediction lookup is re-evaluated only at idle drain boundaries,
// never by a self-perpetuating timer. The bound stops a permanently unusable
// snapshot from keeping the one-shot reservation alive forever.
constexpr uint32_t kPredictionDrainRetryLimit=16;
// Existing internal-link target: colon is reserved for the exact nonempty
// "分類:" namespace; slash and backslash remain forbidden.
// Span-link queries apply their stricter wire policy in spanLinkWordUnits.
bool navigationWordUnits(const std::string &word,uint32_t &units) {
    units=0;
    for(std::size_t i=0;i<word.size();) {
        const unsigned char c=static_cast<unsigned char>(word[i]);
        uint32_t cp=0; int n=0;
        if(c<0x80){cp=c;n=1;} else if(c>=0xc2&&c<=0xdf){cp=c&0x1f;n=2;}
        else if(c>=0xe0&&c<=0xef){cp=c&0x0f;n=3;} else if(c>=0xf0&&c<=0xf4){cp=c&0x07;n=4;}
        else return false;
        if(i+std::size_t(n)>word.size()) return false;
        for(int j=1;j<n;++j) {
            const unsigned char cc=static_cast<unsigned char>(word[i+std::size_t(j)]);
            if((cc&0xc0)!=0x80) return false;
            cp=(cp<<6)|(cc&0x3f);
        }
        i+=std::size_t(n);
        if(cp<0x20 || cp==0x7f || cp=='\\' ||
           (cp==':' && !(units==2 && word.compare(0,std::string("分類").size(),"分類")==0 &&
                         i<word.size())) || cp=='/') return false;
        units+=cp>=0x10000 ? 2u : 1u;
        if(units>256) return false;
    }
    return units>=1;
}
bool spanLinkWordUnits(const std::string &word,uint32_t &units) {
    if(!navigationWordUnits(word,units)) return false;
    for(unsigned char c:word)
        if(c=='*' || c=='?' || c=='"' || c=='<' || c=='>' || c=='|') return false;
    return true;
}
bool appendUtf16Text(Bytes &out,const std::string &utf8) {
    std::vector<uint16_t> codeUnits;
    for(std::size_t i=0;i<utf8.size();) {
        const unsigned char c=static_cast<unsigned char>(utf8[i]);
        uint32_t cp=0; int n=0;
        if(c<0x80){cp=c;n=1;} else if(c>=0xc2&&c<=0xdf){cp=c&0x1f;n=2;}
        else if(c>=0xe0&&c<=0xef){cp=c&0x0f;n=3;} else if(c>=0xf0&&c<=0xf4){cp=c&0x07;n=4;}
        else return false;
        if(i+std::size_t(n)>utf8.size()) return false;
        for(int j=1;j<n;++j) {
            const unsigned char cc=static_cast<unsigned char>(utf8[i+std::size_t(j)]);
            if((cc&0xc0)!=0x80) return false;
            cp=(cp<<6)|(cc&0x3f);
        }
        i+=std::size_t(n);
        if(cp==0) return false;
        if(cp<0x10000) codeUnits.push_back(static_cast<uint16_t>(cp));
        else {
            cp-=0x10000;
            codeUnits.push_back(static_cast<uint16_t>(0xd800+(cp>>10)));
            codeUnits.push_back(static_cast<uint16_t>(0xdc00+(cp&0x3ff)));
        }
        if(codeUnits.size()>32768) return false;
    }
    if(codeUnits.empty()) return false;
    put(out,uint32_t(codeUnits.size()));
    for(auto unit:codeUnits) { out.push_back(uint8_t(unit>>8)); out.push_back(uint8_t(unit)); }
    return true;
}
// Report the status already collected by waitpid/NativeWorker. The failure
// path observes it from a bounded event-loop timer, never by sleeping on the
// Fcitx/UI thread. The log contains no request payload, key output or text.
void logNativeWorkerExit(const char *context, pid_t pid, bool observed, int status) {
    if (!ipcDiagnostic()) return;
    const bool exited=observed && status>=0 && WIFEXITED(status);
    const bool signaled=observed && status>=0 && WIFSIGNALED(status);
    const int exitCode=exited ? WEXITSTATUS(status) : -1;
    const int signal=signaled ? WTERMSIG(status) : 0;
    std::fprintf(stderr,
        "ATOK_IPC_DIAG component=engine event=worker_exit context=%s observed=%d "
        "pid=%ld wait_status=%d exited=%d exit_code=%d signaled=%d signal=%d\n",
        context,observed ? 1 : 0,(long)pid,status,exited ? 1 : 0,exitCode,
        signaled ? 1 : 0,signal);
    std::fflush(stderr);
}
bool parseDetailSettingsReply(const Bytes &b,int &mode) {
    // Return false for every acquisition/shape/label failure. The getter
    // returns requested keys in its envelope; an absent stored value is an
    // empty label and uses the schema default "する".
    detail_internal::AuxReplyEnvelope envelope(b.data(),b.size(),4);
    uint32_t ni=0,ns=0;
    if (!envelope.header(ni,ns) || ni!=7 || ns!=5) return false;
    const uint32_t rows=2;
    uint32_t ints[7]{};
    for(uint32_t i=0;i<ni;++i) if (!envelope.integer(i,ints[i])) return false;
    if(ints[0]!=ni || ints[1]!=ns || ints[2]!=0x04300003 || ints[3]!=1 ||
       ints[4]!=1 || ints[5]!=0 || ints[6]!=rows) return false;
    std::u16string section;
    if(!envelope.nextText(section,32768) || section!=u"入力・変換") return false;
    bool displaySeen=false,delaySeen=false;
    std::u16string display,delay;
    for(uint32_t i=0;i<rows;++i) {
        std::u16string key,value;
        if(!envelope.nextText(key,32768) || !envelope.nextText(value,32768)) return false;
        if(key==u"同音語用例の表示") {
            if(displaySeen) return false;
            displaySeen=true; display=std::move(value);
        } else if(key==u"同音語用例の遅延表示") {
            if(delaySeen) return false;
            delaySeen=true; delay=std::move(value);
        } else return false;
    }
    if(!envelope.atEnd()) return false;
    auto enabled=[](const std::u16string &value,bool present,bool &result)->bool {
        if(!present || value.empty()) { result=true; return true; }
        if(value==u"する") { result=true; return true; }
        if(value==u"しない") { result=false; return true; }
        return false;
    };
    bool displayEnabled=false,delayEnabled=false;
    if(!enabled(display,displaySeen,displayEnabled) || !enabled(delay,delaySeen,delayEnabled)) return false;
    mode=!displayEnabled ? 0 : delayEnabled ? 2 : 1;
    return true;
}
}
const char *Engine::detailReasonName(DetailReason reason) {
    switch (reason) {
    case DetailReason::HelperStarted: return "helper_started";
    case DetailReason::HelperUnavailable: return "helper_unavailable";
    case DetailReason::FeatureOff: return "feature_off";
    case DetailReason::Insert: return "insert";
    case DetailReason::InsertCancelled: return "insert_cancelled";
    case DetailReason::SettingsChanged: return "settings_changed";
    case DetailReason::KeyPress: return "key_press";
    case DetailReason::Lookup: return "lookup";
    case DetailReason::SnapshotHidden: return "snapshot_hidden";
    case DetailReason::SnapshotUnfocused: return "snapshot_unfocused";
    case DetailReason::Commit: return "commit";
    case DetailReason::Reset: return "reset";
    case DetailReason::Deactivate: return "deactivate";
    case DetailReason::Destroy: return "destroy";
    case DetailReason::ContextChange: return "context_change";
    case DetailReason::WorkerFailure: return "worker_failure";
    case DetailReason::FetchInvalidated: return "fetch_invalidated";
    case DetailReason::QueryIssued: return "query_issued";
    case DetailReason::QueryQueueFailed: return "query_queue_failed";
    case DetailReason::ReplyReceived: return "reply_received";
    case DetailReason::Displayable: return "displayable";
    case DetailReason::KindEmpty: return "kind_empty";
    case DetailReason::HomonymSuppressed: return "homonym_suppressed";
    case DetailReason::InvalidOrdinal: return "invalid_ordinal";
    case DetailReason::SnapshotNotCurrent: return "snapshot_not_current";
    case DetailReason::NoReply: return "no_reply";
    case DetailReason::StaleTicket: return "stale_ticket";
    case DetailReason::StaleEpoch: return "stale_epoch";
    case DetailReason::DuplicateReply: return "duplicate_reply";
    case DetailReason::ReplySessionMismatch: return "reply_session_mismatch";
    case DetailReason::ReplySideEffect: return "reply_side_effect";
    case DetailReason::WorkerError: return "worker_error";
    case DetailReason::UnexpectedReply: return "unexpected_reply";
    case DetailReason::EnsureIssued: return "ensure_issued";
    case DetailReason::EnsureComplete: return "ensure_complete";
    case DetailReason::HiddenHeartbeat: return "hidden_heartbeat";
    case DetailReason::CacheReplyMalformed: return "cache_reply_malformed";
    }
    return "unknown";
}
Engine::Engine(fcitx::Instance *instance)
    : instance_(instance), client_(instance->eventLoop(),
        [this](const Request &q, const Reply &r) { reply(q, r); },
        [this](const std::string &reason) { failure(reason); }) {
    detailChildReaper_=std::make_unique<DetailChildReaper>(instance->eventLoop());
    const char *trace = std::getenv("ATOK_FCITX_TRACE_LIFECYCLE");
    // Detail diagnostics are the broader bundle: whenever they are enabled by
    // the explicit environment opt-in or by the compiled default-on bundle,
    // include the surrounding InputContext lifecycle metadata.  A normal build
    // keeps ATOK_FCITX_TRACE_LIFECYCLE=1 as an independent opt-in, and all
    // traces stay off unless one of these opt-ins is present.  No payload is
    // logged.
    const auto traces = diagnosticTraceFlags(std::getenv("ATOK_FCITX_TRACE_DETAIL"), trace);
    traceLifecycle_ = traces.lifecycle;
    traceDetail_ = traces.detail;
    client_.setOptionalFaultHandler([this](uint32_t type) {
        if (type==QueryExplain && explainQueryPending_) explainFault_=true;
        if (type==AuxGet && candidateKeys_.pending) candidateKeys_.error=true;
        if (type==QueryCurrentSpanCache && detailFetch_.currentSpanPending) {
            traceDetail("optional_fault",DetailReason::CacheReplyMalformed,-1,
                        detailFetch_.requestId,0,detailFetch_.ticket,detailFetch_.ticket);
            clearDetailFetch();
            detailDisplay_.preferredDictionary.clear();
        }
        if (type==QuerySpanLink && dictionarySearch_.pending &&
            dictionarySearch_.spanLink) {
            sendNavigationCancel();
            clearSpanLinkLedger();
            clearDictionarySearch();
        }
    });
    client_.setLocalDrainHook([this] {
        retryRecoveryModeReadback();
        retryDeferredReadbacks();
        drainDeferredKeysIfReady();
        retryPredictionLookup();
        tryResumePendingHandoff();
    });
    if (const char *helper=std::getenv("ATOK_FCITX_DETAIL_HELPER"); helper && *helper) {
        // This selects the executable only. The ATOK property readback below
        // remains authoritative and can disable the detail feature.
        detailEnvExplicit_=true;
        detailHelperPath_=helper;
    }
    const char *confirmInsert=std::getenv("ATOK_DETAIL_CONFIRM_INSERT");
    detailInsertEnabled_=!confirmInsert || std::string_view(confirmInsert)=="1";
    const char *confirmSpan=std::getenv("ATOK_DETAIL_CONFIRM_INSERT_SPAN");
    detailInsertSpanEnabled_=detailInsertEnabled_ &&
        (!confirmSpan || std::string_view(confirmSpan)=="1");
    detailSettings_.available=detailEnvExplicit_ || access(ATOK_DEFAULT_DETAIL_VIEWER,X_OK)==0;
        const char *modeSave=std::getenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
        const char *modeOnly=std::getenv("ATOK_PROPERTYAUX_SAVE_INPUT_METHOD_ONLY");
    propertyModeOptIn_=modeSave && std::string_view(modeSave)=="1";
    const char *nativeSaveEnv=std::getenv("ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE");
    propertyNativeSaveOptIn_=nativeSaveEnv && std::string_view(nativeSaveEnv)=="1";
    const char *dicutInitialEnv=std::getenv("ATOK_DICUT_ALLOW_INITIAL_VIEW");
    const bool dicutInitialOptIn=dicutInitialEnv && std::string_view(dicutInitialEnv)=="1";
    const char *isolatedPath=std::getenv("ATOK_AUX_SOCKET");
    if (isolatedPath && *isolatedPath) {
        if (!startAuxService(isolatedPath, propertyModeOptIn_, propertyNativeSaveOptIn_, dicutInitialOptIn, false))
            FCITX_WARN() << "ATOK AUX endpoint unavailable; input service remains active";
    }
    const char *dicutLauncher=std::getenv("ATOK_DICUT_LAUNCHER");
    const char *dicutSession=std::getenv("ATOK_DICUT_SESSION");
    const char *dicutPython=std::getenv("ATOK_DICUT_PYTHON");
    const char *display=std::getenv("DISPLAY");
    const char *xauthority=std::getenv("XAUTHORITY");
    const char *allow=std::getenv("ATOK_FCITX_ALLOW_ISOLATED");
    struct stat sessionStat{};
    const bool privateDicutSession=dicutSession && dicutSession[0]=='/' && stat(dicutSession,&sessionStat)==0 &&
        S_ISDIR(sessionStat.st_mode) && sessionStat.st_uid==getuid() && !(sessionStat.st_mode & 0077);
    if (allow && std::string_view(allow)=="1" && dicutInitialOptIn && auxService_ && dicutLauncher &&
        dicutSession && dicutPython && display && xauthority && dicutLauncher[0]=='/' && privateDicutSession &&
        dicutPython[0]=='/' && access(dicutLauncher,R_OK)==0 && access(dicutPython,X_OK)==0 && access(xauthority,R_OK)==0) {
        dicutLauncher_=dicutLauncher; dicutSession_=dicutSession; dicutPython_=dicutPython;
        dicutDisplay_=display; dicutXauthority_=xauthority;
        dicutAction_=std::make_unique<fcitx::SimpleAction>();
        dicutAction_->setShortText("ATOK辞書ユーティリティ");
        dicutAction_->setIcon("accessories-dictionary");
        dicutAction_->connect<fcitx::SimpleAction::Activated>([this](fcitx::InputContext *) { openDicUT(); });
        if (!dicutAction_->registerAction("atokx3-dicut",&instance_->userInterfaceManager())) dicutAction_.reset();
    }
    const char *launcher=std::getenv("ATOK_PROPERTYAUX_LAUNCHER");
    const char *session=std::getenv("ATOK_PROPERTYAUX_SESSION");
    const char *python=std::getenv("ATOK_PROPERTYAUX_PYTHON");
    struct stat propertySessionStat{};
    const bool privateSession=session && session[0]=='/' && stat(session,&propertySessionStat)==0 &&
        S_ISDIR(propertySessionStat.st_mode) && propertySessionStat.st_uid==getuid() && !(propertySessionStat.st_mode & 0077);
    if (allow && std::string_view(allow)=="1" && auxService_ && launcher && session &&
        python && display && xauthority && launcher[0]=='/' && privateSession && python[0]=='/' &&
        access(launcher,R_OK)==0 && access(python,X_OK)==0 && access(xauthority,R_OK)==0) {
        propertyAuxLauncher_=launcher; propertyAuxSession_=session; propertyAuxPython_=python;
        propertyAuxDisplay_=display; propertyAuxXauthority_=xauthority;
        propertyAuxAction_=std::make_unique<fcitx::SimpleAction>();
        const char *kanaSave=std::getenv("ATOK_PROPERTYAUX_ALLOW_KANA_SAVE");
        propertyAuxAction_->setShortText(propertyNativeSaveOptIn_ ? "ATOKプロパティ（純正保存・隔離試験）" : kanaSave && std::string_view(kanaSave)=="1" ?
            (modeOnly && std::string_view(modeOnly)=="1") ? "ATOKプロパティ（入力方法だけ保存・他は破棄）" : "ATOKプロパティ（入力方法の保存）" : "ATOKプロパティ（閲覧）");
        propertyAuxAction_->setIcon("preferences-system");
        propertyAuxAction_->connect<fcitx::SimpleAction::Activated>([this](fcitx::InputContext *) { openPropertyAux(); });
        if (!propertyAuxAction_->registerAction("atokx3-propertyaux",&instance_->userInterfaceManager())) propertyAuxAction_.reset();
    }
    // Installed settings mode: no fresh trial session required. It is granted
    // when native mode is requested (explicitly via ATOK_FCITX_ENABLE_NATIVE=1,
    // or automatically once a complete installed worker plus LE payload is
    // safely detected), no explicit isolated worker socket is in use, and the
    // installed launcher plus its interpreter are safely present. A launcher
    // alone, or an explicit native disable, must never grant the installed
    // endpoint or the GUI-local save role.
    const char *nativeEnv=std::getenv("ATOK_FCITX_ENABLE_NATIVE");
    // An explicit ATOK_FCITX_ENABLE_NATIVE always wins: "1" opts in and any other
    // value, including "0", opts out. When it is unset, a safely detected
    // installed payload enables installed mode so a normal installation needs no
    // desktop environment edit.
    nativeRequested_ = nativeEnv ? std::string_view(nativeEnv)=="1"
                                 : NativeWorker::installedAvailable();
    // An explicit isolated worker socket (ATOK_FCITX_SOCKET) takes priority over
    // installed mode even when ATOK_AUX_SOCKET is absent, so the existing
    // isolated input trial can never leak into the installed settings role.
    const char *workerSocket=std::getenv("ATOK_FCITX_SOCKET");
    const bool isolatedRequested = allow && std::string_view(allow)=="1" && workerSocket && *workerSocket;
    const char *guiEnv=std::getenv("ATOKX3_GUI_LAUNCHER");
    std::string guiLauncher=(guiEnv && *guiEnv) ? guiEnv : ATOK_DEFAULT_GUI_LAUNCHER;
    if (!isolatedRequested && !propertyAuxAction_ && nativeRequested_ &&
        safeInstalledFile(guiLauncher,false) && safeInstalledInterpreter(ATOK_DEFAULT_GUI_PYTHON)) {
        std::string socketPath, error;
        // The installed endpoint serves the genuine settings GUI and the
        // genuine dictionary utility. Enable the dictionary route explicitly so
        // a native dictionary session is authorized, but never from the fresh
        // DicUT opt-in environment.
        if (NativeWorker::installedGuiSocketPath(socketPath,error) &&
            startAuxService(socketPath,false,true,true,true)) {
            installedGui_=true;
            installedDicut_=true;
            guiLauncher_=guiLauncher;
            guiPython_=ATOK_DEFAULT_GUI_PYTHON;
            installedSocketPath_=socketPath;
            propertyAuxAction_=std::make_unique<fcitx::SimpleAction>();
            propertyAuxAction_->setShortText("ATOKプロパティ（設定）");
            propertyAuxAction_->setIcon("preferences-system");
            propertyAuxAction_->connect<fcitx::SimpleAction::Activated>([this](fcitx::InputContext *) { openPropertyAux(); });
            if (!propertyAuxAction_->registerAction("atokx3-propertyaux",&instance_->userInterfaceManager())) propertyAuxAction_.reset();
            dicutAction_=std::make_unique<fcitx::SimpleAction>();
            dicutAction_->setShortText("ATOK辞書ユーティリティ");
            dicutAction_->setIcon("accessories-dictionary");
            dicutAction_->connect<fcitx::SimpleAction::Activated>([this](fcitx::InputContext *) { openDicUT(); });
            if (!dicutAction_->registerAction("atokx3-dicut",&instance_->userInterfaceManager())) dicutAction_.reset();
            // The help page is the connector's own read-only entry into the
            // installed product doc/help tree.  The opener is a fixed staged
            // helper; a missing or unsafe helper leaves Help absent and emits
            // a fixed diagnostic (never the path or filesystem error).
            const std::string helpOpener=ATOK_DEFAULT_HELP_OPENER;
            if (safeInstalledFile(helpOpener,true)) {
                helpOpener_=helpOpener;
                helpAction_=std::make_unique<fcitx::SimpleAction>();
                helpAction_->setShortText("ATOKヘルプ");
                helpAction_->setIcon("help-browser");
                helpAction_->connect<fcitx::SimpleAction::Activated>([this](fcitx::InputContext *) { openHelp(); });
                if (!helpAction_->registerAction("atokx3-help",&instance_->userInterfaceManager())) {
                    helpAction_.reset();
                    FCITX_WARN() << "ATOK Help menu unavailable: action registration failed";
                }
            } else {
                FCITX_WARN() << "ATOK Help menu unavailable: configured opener is missing or unsafe";
            }
            FCITX_INFO() << "ATOK installed settings GUI endpoint ready: " << socketPath;
        } else if (!error.empty()) {
            FCITX_WARN() << "ATOK installed settings GUI unavailable: " << error;
        }
    }
    reloadConfig();
    FCITX_INFO() << "ATOK isolated prototype uses inline client preedit";
    destroyWatcher_=instance_->watchEvent(fcitx::EventType::InputContextDestroyed,
        fcitx::EventWatcherPhase::PreInputMethod, [this](fcitx::Event &event) {
            destroyContext(static_cast<fcitx::InputContextEvent &>(event).inputContext());
        });
    cursorWatcher_=instance_->watchEvent(fcitx::EventType::InputContextCursorRectChanged,
        fcitx::EventWatcherPhase::Default, [this](fcitx::Event &event) {
            auto *ic=static_cast<fcitx::InputContextEvent &>(event).inputContext();
            if (detailDisplay_.displayed && ic==context_.get()) traceCursor("cursor_changed",ic);
        });
    focusInWatcher_=instance_->watchEvent(fcitx::EventType::InputContextFocusIn,
        fcitx::EventWatcherPhase::PreInputMethod, [this](fcitx::Event &event) {
            if (static_cast<fcitx::InputContextEvent &>(event).inputContext()==context_.get()) {
                if (++focusGeneration_==0) ++focusGeneration_;
            }
        });
    focusOutWatcher_=instance_->watchEvent(fcitx::EventType::InputContextFocusOut,
        fcitx::EventWatcherPhase::PreInputMethod, [this](fcitx::Event &event) {
            if (static_cast<fcitx::InputContextEvent &>(event).inputContext()==context_.get()) {
                if (++focusGeneration_==0) ++focusGeneration_;
                nativeForwardedCodes_.clear();
                conversionPressActions_.clear();
            }
        });
    conversionTriggerWatcher_=instance_->watchEvent(fcitx::EventType::InputContextKeyEvent,
        fcitx::EventWatcherPhase::PreInputMethod, [this](fcitx::Event &event) {
            if (replayingConversionTrigger_) return;
            auto &key=static_cast<fcitx::KeyEvent &>(event);
            auto sym=key.rawKey().sym();
            auto *ic=key.inputContext();
            if (!ic || ic!=context_.get() || !ic->hasFocus()) return;
            // Modifier prefixes must never enter the queued frontend replay
            // path (which uses forwardKey and would auto-pair the press).
            // keyEvent() below also leaves them unaccepted for the native
            // frontend's faithful physical modifier path.
            if (nativeWayland(ic) && nativeModifierKey(sym)) return;
            const bool conversion=sym==FcitxKey_Henkan || sym==FcitxKey_Muhenkan;
            if (conversion && active_ && !failed_) {
                if (workerStarting_) {
                    if (startupKeys_.size()>=256) return;
                    startupKeys_.push_back({key.rawKey(),key.isRelease(),key.time(),epoch_,true,false,focusGeneration_});
                    ++conversionBarrierPending_;
                    key.filterAndAccept();
                    return;
                }
                if (!session_) return;
                // Route every active conversion key through the serialized
                // decision point. In particular, the default policy must beat
                // Fcitx global shortcuts, while the other policies replay
                // through Fcitx only after earlier KEYs settle.
                routeConversionTrigger(key);
                return;
            }
            if (!conversionBarrierPending_) return;
            if (workerStarting_) {
                if (startupKeys_.size()>=256) return;
                startupKeys_.push_back({key.rawKey(),key.isRelease(),key.time(),epoch_,false,true,focusGeneration_});
                ++conversionBarrierPending_;
                key.filterAndAccept();
                return;
            }
            routeQueuedFrontendKey(key);
        });
    heartbeat_=instance_->eventLoop().addTimeEvent(CLOCK_MONOTONIC, fcitx::now(CLOCK_MONOTONIC)+2000000, 0,
        [this](fcitx::EventSourceTime *timer, uint64_t) {
            if (created_ && session_ && client_.alive() && !client_.busy())
                client_.enqueue({State, session_, {}, epoch_});
            timer->setNextInterval(2000000); timer->setOneShot(); return true;
        });
#ifdef ATOK_DETAIL_KWIN_PLACEMENT
    waylandDetailAnchor_=std::make_unique<WaylandDetailAnchor>(instance_, [this]() {
        return detailAnchorRequest();
    }, traceDetail_);
#endif
}
Engine::ReadbackEnqueue Engine::queueModeReadback(bool recovery) {
    Request query{AuxGet,session_,modeQueryPayload(),epoch_};
    query.inputModeQuery=true;
    const bool queued=recovery
        ? client_.enqueueAheadRecovery(std::move(query))
        : client_.enqueueReadback(std::move(query),false);
    if (!queued) {
        modeQueryPending_=false;
        if (!client_.alive()) return ReadbackEnqueue::Failed;
        if (!recovery && !client_.hasQueueCapacity()) {
            // The ordinary queue is saturated and the readback reservation is
            // already spent. Keep the intent and resume at the next idle drain
            // boundary instead of aborting the live input session.
            modeQueryDeferred_=true;
            modeQueryEpoch_=0;
            return ReadbackEnqueue::Deferred;
        }
        return ReadbackEnqueue::Failed;
    }
    modeQueryPending_=true;
    modeQueryEpoch_=epoch_;
    modeReplySeen_=false;
    queriedMode_=-1;
    modeQueryDeferred_=false;
    return ReadbackEnqueue::Queued;
}
Engine::ReadbackEnqueue Engine::queueCharacterTypeReadback(bool recovery) {
    Request query{AuxGet,session_,characterTypeQueryPayload(),epoch_};
    query.characterTypeQuery=true;
    const bool queued=recovery
        ? client_.enqueueAheadRecovery(std::move(query))
        : client_.enqueueReadback(std::move(query),true);
    if (!queued) {
        characterTypeQueryPending_=false;
        if (!client_.alive()) return ReadbackEnqueue::Failed;
        if (!recovery && !client_.hasQueueCapacity()) {
            characterTypeQueryDeferred_=true;
            characterTypeQueryEpoch_=0;
            return ReadbackEnqueue::Deferred;
        }
        return ReadbackEnqueue::Failed;
    }
    characterTypeQueryPending_=true;
    characterTypeQueryEpoch_=epoch_;
    characterTypeReplySeen_=false;
    characterTypeReplyBytes_.clear();
    characterTypeQueryDeferred_=false;
    return ReadbackEnqueue::Queued;
}
bool Engine::retryDeferredReadbacks() {
    if (!modeQueryDeferred_ && !characterTypeQueryDeferred_) return false;
    if (!client_.alive() || !active_ || resetChecking_ || !created_ || !session_ ||
        !context_.get() || !context_.get()->hasFocus() ||
        (auxService_ && auxService_->savePending())) return false;
    bool queued=false;
    if (modeQueryDeferred_) {
        if (!modeReadbackEnabled() || modeKnown_ || modeQueryPending_) {
            modeQueryDeferred_=false;
        } else {
            const bool recovery=recoveryModeReadbackPending_;
            const auto result=queueModeReadback(recovery);
            if (result==ReadbackEnqueue::Queued) {
                queued=true;
                if (recovery) {
                    recoveryModeReadbackPending_=false;
                    recoveryCharacterReadbackPending_=true;
                }
                // The mode reply will issue the following character readback.
                characterTypeQueryDeferred_=false;
            } else if (result==ReadbackEnqueue::Failed && !client_.alive()) {
                modeQueryDeferred_=false;
            }
        }
    }
    if (characterTypeQueryDeferred_) {
        if (!modeReadbackEnabled() || characterTypeKnown_ || characterTypeFailed_) {
            characterTypeQueryDeferred_=false;
        } else if (modeQueryPending_) {
            // The in-flight mode reply owns the next character readback.
            characterTypeQueryDeferred_=false;
        } else if (!modeKnown_) {
            // Stay deferred until a mode readback exists.
        } else {
            const bool recovery=recoveryCharacterReadbackPending_;
            const auto result=queueCharacterTypeReadback(recovery);
            if (result==ReadbackEnqueue::Queued) {
                queued=true;
                if (recovery) recoveryCharacterReadbackPending_=false;
            } else if (result==ReadbackEnqueue::Failed && !client_.alive()) {
                characterTypeQueryDeferred_=false;
            }
        }
    }
    return queued;
}
void Engine::retryRecoveryModeReadback() {
    if (modeQueryPending_ || characterTypeQueryPending_) {
        recoveryModeReadbackPending_=false;
        return;
    }
    if (modeQueryDeferred_ || characterTypeQueryDeferred_) return;
    if (!recoveryModeReadbackPending_ || !modeReadbackEnabled() || !active_ ||
        resetChecking_ || !created_ || !client_.alive() ||
        (auxService_ && auxService_->savePending())) return;
    auto *ic=context_.get();
    if (!ic || !ic->hasFocus()) return;
    if (queueModeReadback(true)==ReadbackEnqueue::Queued) {
        recoveryModeReadbackPending_=false;
        recoveryCharacterReadbackPending_=true;
    }
}
void Engine::rebaseQueuedKeysAfterRecovery() {
    const bool effectiveKana=kanaMode_ && !alphabetCharacterType_;
    client_.rewriteQueuedRecoveryKeys(session_,[this,effectiveKana](Request &request,
                                                                    std::function<void()> &local) {
        // Never reinterpret input captured under another focus/activation.
        // The local callback retires its ledger entry and forwards only when
        // its original context is still the active, focused context.
        if (request.epoch!=epoch_ ||
            request.recoveryModeFocusGeneration!=focusGeneration_) {
            local=std::move(request.recoveryModeFallback);
            return;
        }
        const auto &raw=request.recoveryModeRawKey;
        fcitx::Key key(static_cast<fcitx::KeySym>(raw[0]),fcitx::KeyStates(raw[1]),raw[2]);
        auto mapped=effectiveKana
            ? (kanaLayout_ && kanaLayout_->available() && key.code()
                ? kanaLayout_->map(key) : std::nullopt)
            : mapKey(key);
        // Match ordinary submitKey(): if the new kana map cannot express this
        // queued key, preserve its FIFO slot and forward its original raw key
        // to the originating, still-focused frontend context.
        if(!mapped) {
            local=std::move(request.recoveryModeFallback);
            return;
        }
        request.payload=integers({(*mapped)[0],(*mapped)[1],(*mapped)[2]});
        auto pending=std::find_if(keys_.begin(),keys_.end(),[&](const PendingKey &item) {
            return item.recoveryKeyId==request.recoveryModeKeyId;
        });
        if(pending!=keys_.end()) pending->wire=*mapped;
    });
    recoveryKeyRebasePending_=false;
}
void Engine::routeConversionTrigger(fcitx::KeyEvent &event,bool barrierReserved,
                                   uint64_t capturedFocusGeneration) {
    auto *ic=event.inputContext();
    if (!ic || !active_ || !session_ || ic!=context_.get() || !ic->hasFocus() || failed_)
        return;
    const auto triggerSym=static_cast<uint32_t>(event.rawKey().sym());
    if (event.isRelease()) {
        auto held=conversionPressActions_.find(triggerSym);
        if (held!=conversionPressActions_.end() && held->second==ConversionKeyAction::Consume) {
            conversionPressActions_.erase(held);
            event.filterAndAccept();
            return;
        }
    }
    if (!barrierReserved &&
        (!client_.hasQueueCapacity() || modeQueryDeferred_ || characterTypeQueryDeferred_) &&
        !resetChecking_ && !drainingDeferredKeys_) {
        if (!deferForQueuePressure({event.rawKey(),event.isRelease(),event.time(),epoch_,
                                    true,false,capturedFocusGeneration ? capturedFocusGeneration : focusGeneration_})) {
            if (!event.isRelease())
                conversionPressActions_[triggerSym]=ConversionKeyAction::Consume;
            event.filterAndAccept();
            return;
        }
        ++conversionBarrierPending_;
        event.filterAndAccept();
        return;
    }
    if (!barrierReserved &&
        (resetChecking_ || drainingDeferredKeys_ || !deferredKeys_.empty())) {
        if (queuePressureDeferred_ && !resetChecking_) {
            if (!deferForQueuePressure({event.rawKey(),event.isRelease(),event.time(),epoch_,
                                        true,false,capturedFocusGeneration ? capturedFocusGeneration : focusGeneration_})) {
                if (!event.isRelease())
                    conversionPressActions_[triggerSym]=ConversionKeyAction::Consume;
                event.filterAndAccept();
                return;
            }
            ++conversionBarrierPending_;
            event.filterAndAccept();
            return;
        }
        if (deferredKeys_.size()>=256) {
            event.filterAndAccept();
            return;
        }
        deferredKeys_.push_back({event.rawKey(),event.isRelease(),event.time(),epoch_,
                                 true,false,capturedFocusGeneration ? capturedFocusGeneration : focusGeneration_});
        ++conversionBarrierPending_;
        event.filterAndAccept();
        return;
    }
    // Put both halves at their original place in the serialized client queue.
    // The decision is deliberately made only when preceding KEY/mode work has
    // completed, so an Enter that cleared composition wins over this trigger.
    const auto raw=event.rawKey();
    const auto time=event.time();
    const bool release=event.isRelease();
    const auto ref=context_;
    const auto sid=session_;
    const auto epoch=epoch_;
    const auto focusGeneration=capturedFocusGeneration ? capturedFocusGeneration : focusGeneration_;
    if (!barrierReserved) ++conversionBarrierPending_;
    const auto token=release ? uint64_t{0} : nextPendingKeyToken_++;
    if (token) keys_.push_back({raw,time,{},false,token});
    auto erasePlaceholder=[this,token] {
        if (!token) return;
        auto it=std::find_if(keys_.begin(),keys_.end(),[token](const PendingKey &key) {
            return key.token==token;
        });
        if (it!=keys_.end()) keys_.erase(it);
    };
    auto decision=[this,ref,sid,epoch,focusGeneration,raw,time,release,token,erasePlaceholder]() -> std::optional<Request> {
        struct BarrierRelease {
            size_t &pending;
            explicit BarrierRelease(size_t &value) : pending(value) {}
            ~BarrierRelease() { if (pending) --pending; }
        } barrier(conversionBarrierPending_);
        auto *target=ref.get();
        const auto sym=static_cast<uint32_t>(raw.sym());
        const auto policyForKey=sym==FcitxKey_Henkan
            ? config_.henkanKeyPolicy.value()
            : config_.muhenkanKeyPolicy.value();
        auto held=conversionPressActions_.find(sym);
        ConversionKeyAction action=held!=conversionPressActions_.end()
            ? held->second
            : conversionKeyAction(policyForKey,compositionActive_);
        if (release) {
            if (held!=conversionPressActions_.end()) conversionPressActions_.erase(held);
            if (!target || target!=context_.get() || sid!=session_ ||
                focusGeneration!=focusGeneration_ || !target->hasFocus()) {
                erasePlaceholder();
                return std::nullopt;
            }
            if (action==ConversionKeyAction::Consume) {
                erasePlaceholder();
                return std::nullopt;
            }
            if (action==ConversionKeyAction::Fcitx) {
                struct ReplayGuard {
                    bool &flag, &globalOnly;
                    uint64_t &token;
                    std::optional<Request> &request;
                    ReplayGuard(bool &f,bool &g,uint64_t &t,std::optional<Request> &r)
                        : flag(f),globalOnly(g),token(t),request(r) {
                        flag=true; globalOnly=true; token=0; request.reset();
                    }
                    ~ReplayGuard() { flag=false; globalOnly=false; }
                } guard(replayingConversionTrigger_,replayingConversionGlobalOnly_,conversionReplayToken_,conversionReplayRequest_);
                fcitx::KeyEvent replay(target,raw,true,time);
                if (!target->keyEvent(replay)) forwardRawKey(target,raw,true,time);
                erasePlaceholder();
                return std::nullopt;
            }
            // The release belongs to the original focused context even if the
            // preceding trigger changed composition state.
            if (target && target==context_.get() && sid==session_ &&
                focusGeneration==focusGeneration_ && target->hasFocus())
                forwardRawKey(target,raw,true,time);
            return std::nullopt;
        }
        if (!target || target!=context_.get() || sid!=session_ || epoch!=epoch_ ||
            focusGeneration!=focusGeneration_ || !active_ ||
            !created_ || !target->hasFocus() || failed_ || resetChecking_) {
            erasePlaceholder();
            return std::nullopt;
        }
        auto placeholder=std::find_if(keys_.begin(),keys_.end(),[token](const PendingKey &key) {
            return token && key.token==token;
        });
        const bool repeat=raw.states().test(fcitx::KeyState::Repeat);
        action=(repeat && held!=conversionPressActions_.end())
            ? held->second
            : conversionKeyAction(policyForKey,compositionActive_);
        conversionPressActions_[sym]=action;
        if (action==ConversionKeyAction::Consume) {
            erasePlaceholder();
            return std::nullopt;
        }
        if (action==ConversionKeyAction::Atok || action==ConversionKeyAction::AlwaysAtokFallback) {
            auto mapped=mapKey(raw);
            if (!mapped) {
                if (placeholder!=keys_.end()) keys_.erase(placeholder);
                return std::nullopt;
            }
            ++candidateGeneration_;
            if (placeholder!=keys_.end()) {
                placeholder->wire=*mapped;
                placeholder->token=0;
            } else keys_.push_back({raw,time,*mapped,false});
            return Request{Key,session_,integers({(*mapped)[0],(*mapped)[1],(*mapped)[2]}),epoch};
        }
        // Replay through Fcitx's normal pipeline so current global assignments
        // remain authoritative. If none handles the key, deliver it to the app,
        // never back to ATOK.
        struct ReplayGuard {
            bool &flag;
            bool &globalOnly;
            uint64_t &token;
            std::optional<Request> &request;
            ReplayGuard(bool &f,bool &g,uint64_t &t,std::optional<Request> &r)
                : flag(f),globalOnly(g),token(t),request(r) {
                flag=true; globalOnly=true; token=0; request.reset();
            }
            ~ReplayGuard() { flag=false; globalOnly=false; token=0; }
        } guard(replayingConversionTrigger_,replayingConversionGlobalOnly_,conversionReplayToken_,conversionReplayRequest_);
        fcitx::KeyEvent replay(target,raw,release,time);
        const bool accepted=target->keyEvent(replay);
        if (!accepted) {
            erasePlaceholder();
            forwardRawKey(target,raw,false,time);
        } else erasePlaceholder();
        return std::nullopt;
    };
    if (!client_.enqueueDecision(std::move(decision))) {
        if (token) {
            auto placeholder=std::find_if(keys_.begin(),keys_.end(),[token](const PendingKey &key) {
                return key.token==token;
            });
            if (placeholder!=keys_.end()) keys_.erase(placeholder);
            conversionPressActions_[static_cast<uint32_t>(raw.sym())]=ConversionKeyAction::Consume;
        }
        if (conversionBarrierPending_) --conversionBarrierPending_;
        // Do not let a queue failure silently fall through to a different
        // destination (ATOK or a Fcitx global binding).
        event.filterAndAccept();
        return;
    }
    event.filterAndAccept();
}
void Engine::routeQueuedFrontendKey(fcitx::KeyEvent &event,bool barrierReserved,
                                   uint64_t capturedFocusGeneration) {
    auto *ic=event.inputContext();
    if (!ic || ic!=context_.get() || !ic->hasFocus()) return;
    if (!barrierReserved &&
        (!client_.hasQueueCapacity() || modeQueryDeferred_ || characterTypeQueryDeferred_) &&
        !resetChecking_ && !drainingDeferredKeys_) {
        if (!deferForQueuePressure({event.rawKey(),event.isRelease(),event.time(),epoch_,
                                    false,true,capturedFocusGeneration ? capturedFocusGeneration : focusGeneration_}))
        {
            event.filterAndAccept();
            return;
        }
        ++conversionBarrierPending_;
        event.filterAndAccept();
        return;
    }
    if (!barrierReserved &&
        (resetChecking_ || drainingDeferredKeys_ || !deferredKeys_.empty())) {
        if (queuePressureDeferred_ && !resetChecking_) {
            DeferredKey deferred{event.rawKey(),event.isRelease(),event.time(),epoch_,
                                 false,true,capturedFocusGeneration ? capturedFocusGeneration : focusGeneration_};
            if (!deferForQueuePressure(std::move(deferred))) {
                event.filterAndAccept();
                return;
            }
            ++conversionBarrierPending_;
            event.filterAndAccept();
            return;
        }
        if (deferredKeys_.size()>=256) {
            event.filterAndAccept();
            return;
        }
        deferredKeys_.push_back({event.rawKey(),event.isRelease(),event.time(),epoch_,
                                 false,true,capturedFocusGeneration ? capturedFocusGeneration : focusGeneration_});
        ++conversionBarrierPending_;
        event.filterAndAccept();
        return;
    }
    if (!barrierReserved) ++conversionBarrierPending_;
    const auto ref=context_;
    const auto raw=event.rawKey();
    const bool release=event.isRelease();
    const int time=event.time();
    const auto sid=session_;
    const auto epoch=epoch_;
    const auto focusGeneration=capturedFocusGeneration ? capturedFocusGeneration : focusGeneration_;
    auto decision=[this,ref,raw,release,time,sid,epoch,focusGeneration]() -> std::optional<Request> {
        struct BarrierRelease {
            size_t &pending;
            explicit BarrierRelease(size_t &value) : pending(value) {}
            ~BarrierRelease() { if (pending) --pending; }
        } barrier(conversionBarrierPending_);
        auto *target=ref.get();
        if (!target || target!=context_.get() || sid!=session_ ||
            focusGeneration!=focusGeneration_ || !target->hasFocus()) return std::nullopt;
        const bool sameEpoch=epoch==epoch_;
        const bool orderedGlobalOff=!active_ && conversionOffFromEpoch_==epoch &&
            conversionOffToEpoch_==epoch_ && conversionOffSession_==sid &&
            conversionOffFocusGeneration_==focusGeneration;
        if (!sameEpoch && !orderedGlobalOff) return std::nullopt;
        struct ReplayGuard {
            bool &flag;
            uint64_t &token;
            std::optional<Request> &request;
            ReplayGuard(bool &f,uint64_t &t,std::optional<Request> &r)
                : flag(f),token(t),request(r) { flag=true; token=0; request.reset(); }
            ~ReplayGuard() { flag=false; token=0; }
        } guard(replayingConversionTrigger_,conversionReplayToken_,conversionReplayRequest_);
        fcitx::KeyEvent replay(target,raw,release,time);
        struct FrontendReplayMarker {
            fcitx::InputContext *&context;
            fcitx::InputContext *oldContext;
            fcitx::Key &raw;
            fcitx::Key oldRaw;
            bool &release;
            bool oldRelease;
            int &time;
            int oldTime;
            uint64_t &epoch;
            uint64_t oldEpoch;
            uint64_t &focusGeneration;
            uint64_t oldFocusGeneration;
            FrontendReplayMarker(fcitx::InputContext *&contextValue,fcitx::Key &rawValue,
                                 bool &releaseValue,int &timeValue,uint64_t &epochValue,
                                 uint64_t &focusGenerationValue,fcitx::InputContext *ic,
                                 const fcitx::Key &key,bool isRelease,int keyTime,
                                 uint64_t keyEpoch,uint64_t keyFocusGeneration)
                : context(contextValue),oldContext(contextValue),raw(rawValue),oldRaw(rawValue),
                  release(releaseValue),oldRelease(releaseValue),time(timeValue),oldTime(timeValue),
                  epoch(epochValue),oldEpoch(epochValue),focusGeneration(focusGenerationValue),
                  oldFocusGeneration(focusGenerationValue) {
                context=ic; raw=key; release=isRelease; time=keyTime;
                epoch=keyEpoch; focusGeneration=keyFocusGeneration;
            }
            ~FrontendReplayMarker() {
                context=oldContext; raw=oldRaw; release=oldRelease; time=oldTime;
                epoch=oldEpoch; focusGeneration=oldFocusGeneration;
            }
        } replayMarker(frontendReplayContext_,frontendReplayRaw_,frontendReplayRelease_,
                       frontendReplayTime_,frontendReplayEpoch_,frontendReplayFocusGeneration_,
                       target,raw,release,time,epoch,focusGeneration);
        const bool accepted=target->keyEvent(replay);
        if (!accepted) forwardRawKey(target,raw,release,time);
        return std::nullopt;
    };
    if (!client_.enqueueDecision(std::move(decision))) {
        if (conversionBarrierPending_) --conversionBarrierPending_;
        return;
    }
    event.filterAndAccept();
}
bool Engine::dispatchDeferredKey(const DeferredKey &key) {
    auto *ic=context_.get();
    if (!ic || key.epoch!=epoch_ || !active_ || !ic->hasFocus()) {
        if ((key.conversionTrigger || key.frontendReplay) && conversionBarrierPending_)
            --conversionBarrierPending_;
        return true;
    }
    if (key.conversionTrigger) {
        fcitx::KeyEvent trigger(ic,key.raw,key.release,key.time);
        routeConversionTrigger(trigger,true,key.focusGeneration);
    } else if (key.frontendReplay) {
        fcitx::KeyEvent replay(ic,key.raw,key.release,key.time);
        routeQueuedFrontendKey(replay,true,key.focusGeneration);
    } else return submitKey(key);
    return true;
}
bool Engine::startAuxService(const std::string &path, bool allowKanaSave, bool allowNativeSave,
                             bool allowDicut, bool installed) {
    auto service=std::make_unique<AuxService>(instance_->eventLoop(),
        [this](Request q) { return client_.enqueue(std::move(q)); },
        [this]() -> std::optional<AuxService::Binding> {
            if (failed_ || !active_ || !created_ || !session_ || !context_.get()) return std::nullopt;
            return AuxService::Binding{session_,epoch_};
        },
        [this]() -> uint32_t {
            if (!nextSession_) return 0;
            return nextSession_++;
        },
        [this](uint64_t tag) { return client_.cancelQueuedAux(tag); }, allowKanaSave,
        [this](bool ok) { handlePropertySaveCompletion(ok); },
        allowNativeSave, allowDicut, installed);
    if (!service->start(path)) return false;
    auxService_=std::move(service);
    auxServicePath_=path;
    auxServiceKanaSave_=allowKanaSave;
    auxServiceNativeSave_=allowNativeSave;
    auxServiceDicut_=allowDicut;
    auxServiceInstalled_=installed;
    return true;
}
void Engine::handlePropertySaveCompletion(bool ok) {
    traceSettings("save_callback", ok ? "ok" : "save_failed", 0);
    if (!ok) { client_.abort("PropertyAux save/finish failed; input mode is unknown"); return; }
    // The previous presentation and all of its scheduled/queued reads
    // belong to the pre-save settings. The settings refresh below
    // closes them before its probe/GetProperty transactions can run.
    modeKnown_=false; modeReplySeen_=false; queriedMode_=-1;
    characterTypeKnown_=false; characterTypeQueryPending_=false; characterTypeQueryEpoch_=0; characterTypeFailed_=false;
    modeQueryDeferred_=false; characterTypeQueryDeferred_=false;
    if (active_ && !resetChecking_ && !modeQueryPending_) {
        const auto result=queueModeReadback(false);
        if (result==ReadbackEnqueue::Failed)
            client_.abort("could not queue post-save input mode readback");
    }
    clearPrediction(); refreshDetailSettings(); refreshCandidateKeyPolicy();
    tryResumePendingHandoff();
}
void Engine::restartAuxAfterRecovery() {
    if (!auxServiceNeedsRestart_ || auxServicePath_.empty()) return;
    auxService_.reset();
    if (!startAuxService(auxServicePath_,auxServiceKanaSave_,auxServiceNativeSave_,
                         auxServiceDicut_,auxServiceInstalled_)) {
        // Keep the pending flag: a later activation or successful CREATE is a
        // safe opportunity to retry, without weakening endpoint ownership checks.
        FCITX_WARN() << "ATOK AUX endpoint could not be restarted after worker recovery";
        return;
    }
    auxServiceNeedsRestart_=false;
}
void Engine::openPropertyAux() {
    if (!propertyAuxAction_ || failed_ || !created_ || !session_ || !client_.alive() ||
        client_.busy() || resetChecking_ || compositionActive_) {
        if (client_.busy()) traceSettings("gui_blocked", "input_busy", 0);
        else if (failed_) traceSettings("gui_blocked", "worker_failed", 0);
        else if (resetChecking_) traceSettings("gui_blocked", "reset_pending", 0);
        else if (compositionActive_) traceSettings("gui_blocked", "composition_active", 0);
        else if (!created_ || !session_) traceSettings("gui_blocked", "not_ready", 0);
        else if (!client_.alive()) traceSettings("gui_blocked", "unavailable", 0);
        else if (!propertyAuxAction_) traceSettings("gui_blocked", "unavailable", 0);
        else traceSettings("gui_blocked", "unavailable", 0);
        FCITX_WARN() << "ATOK PropertyAux requires initialized idle input session";
        return;
    }
    traceSettings("gui_open", "ok", 0);
    if (installedGui_) {
        // The installed launcher owns its own private runtime, home and
        // endpoint validation; no fresh trial session argument is passed.
        fcitx::startProcess({guiPython_,guiLauncher_,"--socket",installedSocketPath_,
                             "--owner-pid",std::to_string(getpid())});
        return;
    }
    fcitx::startProcess({propertyAuxPython_,propertyAuxLauncher_,propertyAuxSession_,propertyAuxDisplay_,propertyAuxXauthority_,
                         "--from-menu","--owner-pid",std::to_string(getpid())});
}
void Engine::openDicUT() {
    if (!dicutAction_ || failed_ || !created_ || !session_ || !client_.alive() ||
        client_.busy() || resetChecking_ || compositionActive_) {
        FCITX_WARN() << "ATOK DicUT requires initialized idle input session";
        return;
    }
    if (installedGui_) {
        // The installed standalone launcher owns its private runtime, home and
        // endpoint validation. Select the dictionary tool explicitly; the
        // launcher never inherits the settings save capability for it.
        fcitx::startProcess({guiPython_,guiLauncher_,"--tool","dicut","--socket",installedSocketPath_,
                             "--owner-pid",std::to_string(getpid())});
        return;
    }
    fcitx::startProcess({dicutPython_,dicutLauncher_,dicutSession_,dicutDisplay_,dicutXauthority_,
                         "--from-menu","--owner-pid",std::to_string(getpid())});
}
void Engine::openHelp() {
    // Help is independent of the input session and the product GUI lock: it
    // only opens a fixed, already installed HTML page.  The helper performs the
    // path/URL validation and starts xdg-open in the Fcitx user session.
    if (!helpAction_ || helpOpener_.empty()) return;
    if (!safeInstalledFile(helpOpener_,true)) {
        FCITX_WARN() << "ATOK help opener is unavailable";
        return;
    }
    fcitx::startProcess({helpOpener_});
}
Engine::~Engine() {
#ifdef ATOK_DETAIL_KWIN_PLACEMENT
    waylandDetailAnchor_.reset();
#endif
    clearDetailFetch();
    // Mark the event-loop owner terminal before releasing the bridge. Any
    // remaining pidfd is then killed directly, without registering a timer
    // against an event loop that may already be shutting down.
    if (detailChildReaper_) detailChildReaper_->shutdown();
    detailBridge_.reset();
    detailChildReaper_.reset();
    workerExitTimer_.reset(); workerReadyTimer_.reset(); if (auxService_) auxService_->close(); candidateLifetime_.reset(); client_.close(); if (nativeWorker_) nativeWorker_->stop();
}
void Engine::setConfig(const fcitx::RawConfig &raw) {
    if (client_.busy() || resetChecking_ || compositionActive_) {
        FCITX_WARN() << "ATOK connector layout change rejected: finish input and wait until idle"; return;
    }
    ConnectorConfig next=config_; next.load(raw);
    auto layout=std::make_unique<KanaLayout>(); std::string error;
    bool loaded=layout->loadFile(*next.kanaKeymap,error);
    if (!loaded) FCITX_WARN() << "ATOK custom kana keymap unavailable; using standard layout: " << error;
    if (!fcitx::safeSaveAsIni(next,"conf/atokx3.conf")) {
        FCITX_ERROR() << "ATOK connector configuration could not be saved"; return;
    }
    config_=next; kanaLayout_=std::move(layout);
    syncDetailFeature();
    FCITX_INFO() << "ATOK connector kana keymap updated; ATOK input mode unchanged";
}
void Engine::reloadConfig() {
    if (client_.busy() || resetChecking_ || compositionActive_) {
        FCITX_WARN() << "ATOK connector reload rejected: input must be idle"; return;
    }
    ConnectorConfig next; fcitx::readAsIni(next,"conf/atokx3.conf");
    auto layout=std::make_unique<KanaLayout>(); std::string error;
    config_=next;
    bool loaded=layout->loadFile(*next.kanaKeymap,error);
    kanaLayout_=std::move(layout);
    if (!loaded) FCITX_WARN() << "ATOK custom kana keymap unavailable; using standard layout: " << error;
    syncDetailFeature();
}
void Engine::traceLifecycle(const char *name, fcitx::InputContext *ic, fcitx::EventType type) {
    if (!traceLifecycle_ || !ic) return;
    // Same grep-able prefix as the detail lifetime trace.  Every field is
    // metadata: no preedit/commit body, key value, window title, path or user
    // setting is included.
    const auto frontendName=ic->frontendName();
    const char *frontend="other";
    if(frontendName=="wayland") frontend="wayland";
    else if(frontendName=="wayland_v2") frontend="wayland_v2";
    else if(frontendName=="dbus") frontend="dbus";
    else if(frontendName=="xim") frontend="xim";
    else if(frontendName=="ibus") frontend="ibus";
    FCITX_INFO() << "ATOK detail component=lifecycle name=" << name
                 << " event=" << static_cast<uint32_t>(type)
                 << " session=" << session_ << " tracked=" << (context_.get()==ic)
                 << " focus=" << ic->hasFocus() << " active=" << active_
                 << " busy=" << client_.busy() << " frontend=" << frontend
                 << " epoch=" << epoch_ << " resetPending=" << resetChecking_
                 << " deferredKeys=" << deferredKeys_.size()
                 << " clientUnfocusCommit=" << ic->capabilityFlags().test(fcitx::CapabilityFlag::ClientUnfocusCommit)
                 << " preeditBytes=" << ic->inputPanel().clientPreedit().toString().size();
}
void Engine::clearPanel() {
    ++candidateGeneration_; candidatesVisible_=false;
    if (auto *ic=context_.get()) {
        ic->inputPanel().reset(); ic->updatePreedit();
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
    }
}
void Engine::clearDetailSelection() {
    detailSelection_.pending=false;
    detailSelection_.family=0;
    detailSelection_.dictionaryId.clear();
    detailSelection_.snapshot=SnapshotData{};
    detailSelection_.snapshotValid=false;
}
void Engine::requestDetailSelection(uint32_t family,const std::string &targetDictionaryId,
                                    const SnapshotData &expectedSnapshot) {
    detailSelection_.pending=true;
    detailSelection_.family=(family==1 || family==2) ? family : 0;
    detailSelection_.dictionaryId=targetDictionaryId;
    detailSelection_.snapshot=expectedSnapshot;
    detailSelection_.snapshotValid=true;
}
void Engine::applyDetailSelection() {
    if(!detailSelection_.pending) return;
    if(!detailDisplay_.displayed || !detailBridge_ || !detailBridge_->enabled()) return;
    if(!detailSelection_.snapshotValid || !detailDisplay_.snapshotValid ||
       !sameSnapshotIdentity(detailDisplay_.snapshot,detailSelection_.snapshot)) {
        // A display for another candidate/snapshot is not the one the user
        // asked to select; never apply a stale notification later.
        clearDetailSelection();
        return;
    }
    const auto selected=std::find(detailDisplay_.dictionaryIds.begin(),detailDisplay_.dictionaryIds.end(),
                                  detailSelection_.dictionaryId);
    const auto targetDictionaryId=selected!=detailDisplay_.dictionaryIds.end()
        ? detailSelection_.dictionaryId : std::string{};
    detailBridge_->selectDetail(session_,detailDisplay_.contextGeneration,detailDisplay_.generation,
        detailDisplay_.ordinal,detailDisplay_.dictionary,detailDisplay_.currentSpan,
        detailSelection_.family,targetDictionaryId);
    clearDetailSelection();
}
void Engine::clearDetailFetch() {
    clearDetailSelection();
    detailFetch_.ticket=0; detailFetch_.expectedOrdinal=0; detailFetch_.replySeen=false; detailFetch_.detail=DetailData{};
    detailFetch_.expectedPageKey.clear(); detailFetch_.expectedPreedit.clear();
    detailFetch_.dictionaries=DictionariesData{}; detailFetch_.dictionaryReplySeen=false; detailFetch_.dictionaryQueryActive=false;
    detailFetch_.dictionaryRequestId=0;
    detailFetch_.audio.clear(); detailFetch_.audioFailed=false; detailFetch_.audioRequestId=0;
    detailFetch_.currentSpanPending=false; detailFetch_.spanSnapshotSeen=false; detailFetch_.spanReplySeen=false; detailFetch_.spanExpectedPreedit.clear();
    // Any accepted input/lookup/hide/focus boundary abandons an in-flight
    // traversal too. Its late reply must never resurrect or replace content.
    if(dictionarySearch_.pending) sendNavigationCancel();
    clearDictionarySearch();
    detailFetch_.ensuring=false; detailFetch_.ensureSnapshotSeen=false;
    latestSnapshotValid_=false;
    detailFetch_.queryPending=false; detailFetch_.immediateRequested=false; detailFetch_.queryRetries=0;
    if (detailFetch_.queryTimer) detailFetch_.queryTimer->setEnabled(false);
}
void Engine::stopDetailAudio() {
    if (detailBridge_ && detailBridge_->enabled() && detailDisplay_.displayed)
        detailBridge_->stopAudio(session_,detailDisplay_.contextGeneration,detailDisplay_.generation,
                                 detailDisplay_.ordinal,detailDisplay_.dictionary,detailDisplay_.currentSpan);
}
void Engine::hideDetail(DetailReason reason) {
    // A real close boundary advances the helper generation even when nothing
    // was displayed, so a late display from the previous lifetime can never
    // resurrect the window.  No frame is sent unless a body is visible.
    const bool sent=detailDisplay_.displayed && detailBridge_ && detailBridge_->enabled();
    detailDisplay_.preferredDictionary.clear();
    stopDetailAudio();
    ++compositionGeneration_;
    if (sent) detailBridge_->hide(session_,detailDisplay_.contextGeneration,compositionGeneration_,detailDisplay_.currentSpan);
    traceDetail("hide",reason,-1,0,detailDisplay_.ordinal,compositionGeneration_,0);
    clearDetailFetch();
    ++dictionaryAvailability_.serial; if (!dictionaryAvailability_.serial) ++dictionaryAvailability_.serial;
    dictionaryAvailability_.pending=false;
    dictionaryAvailability_.pendingPage.clear();
    dictionaryAvailability_.pendingInputGeneration=0;
    dictionaryAvailability_.pendingEpoch=0;
    dictionaryAvailability_.pendingSession=0;
    dictionaryAvailability_.pendingOrdinal=0;
    dictionaryAvailability_.lastPage.clear();
    detailFetch_.ensureSent=false;
    detailDisplay_.displayed=false; detailDisplay_.snapshot=SnapshotData{}; detailDisplay_.snapshotValid=false;
    detailDisplay_.generation=0; detailDisplay_.ordinal=0; detailDisplay_.dictionary="homonym"; detailDisplay_.currentSpan=false;
    detailDisplay_.dictionaryIds.clear();
    clearSpanLinkLedger();
#ifdef ATOK_DETAIL_KWIN_PLACEMENT
    if (waylandDetailAnchor_) waylandDetailAnchor_->clear();
#endif
}
void Engine::syncDetailAnchor() {
#ifdef ATOK_DETAIL_KWIN_PLACEMENT
    if (waylandDetailAnchor_) waylandDetailAnchor_->sync();
#endif
}
#ifdef ATOK_DETAIL_KWIN_PLACEMENT
DetailAnchorRequest Engine::detailAnchorRequest() {
    DetailAnchorRequest request;
    auto *ic = context_.get();
    request.context = ic;
    if (!ic) return request;
    request.focusGroup = ic->focusGroup();
    auto &state = request.state;
    state.placementEnabled = true;
    state.detailDisplayed = detailDisplay_.displayed && detailBridge_ && detailBridge_->enabled();
    state.explainDisplayed = explainDisplayed_ && detailBridge_ && detailBridge_->enabled();
    state.active = active_ && !failed_ && !resetChecking_;
    state.focused = ic->hasFocus();
    state.snapshotValid = latestSnapshotValid_;
    state.snapshotFocused = latestSnapshot_.focused;
    state.snapshotVisible = latestSnapshot_.visible;
    state.frontend = std::string(ic->frontendName());
    state.ui = instance_->userInterfaceManager().currentUI();

    const auto &panel = ic->inputPanel();
    const auto candidates = panel.candidateList();
    const bool hasCandidates = candidates && !candidates->empty();
    state.panelEmpty = panel.preedit().empty() && panel.auxUp().empty() &&
        panel.auxDown().empty() && !hasCandidates;
    state.clientSidePanel = ic->capabilityFlags().test(fcitx::CapabilityFlag::ClientSideInputPanel);
    state.customPanel = static_cast<bool>(panel.customInputPanelCallback()) ||
        static_cast<bool>(panel.customVirtualKeyboardCallback());
    return request;
}
#endif
void Engine::failDetailClosed(DetailReason reason) {
    traceDetail("fail_closed",reason);
    if (detailBridge_) {
        stopDetailAudio();
        if (detailDisplay_.displayed && detailBridge_->enabled()) {
            ++compositionGeneration_;
            detailBridge_->hide(session_,detailDisplay_.contextGeneration,compositionGeneration_,detailDisplay_.currentSpan);
        }
        // Protocol/side-effect faults keep the existing fail-closed policy:
        // stop the optional helper and continue normal input without detail.
        detailBridge_->disable();
    }
    clearDetailFetch();
    detailFetch_.ensureSent=false;
    detailDisplay_.displayed=false; detailDisplay_.snapshot=SnapshotData{}; detailDisplay_.snapshotValid=false;
    detailDisplay_.generation=0; detailDisplay_.ordinal=0; detailDisplay_.dictionary="homonym"; detailDisplay_.currentSpan=false;
    detailDisplay_.dictionaryIds.clear();
    clearSpanLinkLedger();
#ifdef ATOK_DETAIL_KWIN_PLACEMENT
    if (waylandDetailAnchor_) waylandDetailAnchor_->clear();
#endif
}
void Engine::traceDetail(const char *event, DetailReason reason, int kind, uint32_t request,
                         uint32_t ordinal, uint64_t generation, uint64_t ticket) {
    if (!traceDetail_) return;
    // Fixed metadata only: no body, heading, keys, paths or user data.
    std::fprintf(stderr,
        "ATOK detail component=engine event=%s reason=%s kind=%d request=%u session=%u "
        "generation=%llu ordinal=%u ticket=%llu snapshot_valid=%d snapshot_visible=%d "
        "snapshot_focused=%d context_generation=%llu displayed=%d time_us=%llu\n",
        event,detailReasonName(reason),kind,request,session_,(unsigned long long)generation,
        ordinal,(unsigned long long)ticket,latestSnapshotValid_ ? 1 : 0,
        latestSnapshotValid_ && latestSnapshot_.visible ? 1 : 0,
        latestSnapshotValid_ && latestSnapshot_.focused ? 1 : 0,
        (unsigned long long)detailDisplay_.contextGeneration,detailDisplay_.displayed ? 1 : 0,
        (unsigned long long)std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count());
    std::fflush(stderr);
}
void Engine::traceCursor(const char *reason, fcitx::InputContext *ic) {
    if (!traceDetail_ || !ic || context_.get()!=ic || !active_) return;
    const auto rect=ic->cursorRect();
    const bool relative=ic->capabilityFlags().test(fcitx::CapabilityFlag::RelativeRect);
    const auto frontend=ic->frontendName();
    const char *classified="other";
    if(frontend=="wayland") classified="wayland";
    else if(frontend=="wayland_v2") classified="wayland_v2";
    else if(frontend=="dbus") classified="dbus";
    else if(frontend=="xim") classified="xim";
    else if(frontend=="ibus") classified="ibus";
    const auto bounded=[](int value){return value>=-10000000 && value<=10000000;};
    // fcitx::Rect stores edges; report the origin and derived dimensions.
    const int64_t x=rect.left(),y=rect.top();
    const int64_t w=static_cast<int64_t>(rect.right())-rect.left();
    const int64_t h=static_cast<int64_t>(rect.bottom())-rect.top();
    const double scale=ic->scaleFactor();
    const bool scaleValid=std::isfinite(scale)&&scale>0.0&&scale<=16.0;
    const bool valid=scaleValid&&bounded(x)&&bounded(y)&&w>=0&&h>0&&w<=10000000&&h<=10000000;
    if(cursorSamples_>=512) return;
    if(std::strcmp(reason,"cursor_changed")==0) {
        char signature[128];
        std::snprintf(signature,sizeof signature,
            "%s:%d:%.9g:%d:%d:%d:%lld:%lld:%lld:%lld:%d:%d:%d:%d:%d",
            classified,relative?1:0,scale,ic->hasFocus()?1:0,detailDisplay_.displayed?1:0,
            latestSnapshotValid_?1:0,(long long)(valid?x:0),(long long)(valid?y:0),
            (long long)(valid?w:0),(long long)(valid?h:0),
            latestSnapshotValid_&&latestSnapshot_.visible?1:0,
            latestSnapshotValid_&&latestSnapshot_.focused?1:0,session_,active_?1:0,valid?1:0);
        if(lastCursorSample_==signature || cursorSamples_>=128) return;
        lastCursorSample_=signature; ++cursorSamples_;
    }
    const auto now=std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now().time_since_epoch()).count();
    ++cursorSamples_;
    std::fprintf(stderr,"ATOK detail component=cursor event=sample reason=%s frontend=%s coordinate_space=%s relative_rect=%d scale=%.6g rect_valid=%d rect_x=%d rect_y=%d rect_width=%d rect_height=%d session=%u focus=%d displayed=%d snapshot_valid=%d snapshot_visible=%d time_us=%llu\n",
        reason,classified,relative?"relative":"unspecified",relative?1:0,scaleValid?scale:1.0,valid?1:0,
        valid?static_cast<int>(x):0,valid?static_cast<int>(y):0,valid?static_cast<int>(w):0,valid?static_cast<int>(h):0,
        session_,ic->hasFocus()?1:0,detailDisplay_.displayed?1:0,latestSnapshotValid_?1:0,
        latestSnapshotValid_&&latestSnapshot_.visible?1:0,(unsigned long long)now);
    std::fflush(stderr);
}
void Engine::traceSettings(const char *event, const char *reason, uint32_t request) {
    if (!traceDetail_) return;
    const bool detailReady = detailSettings_.mode==DetailMode::Manual || detailSettings_.mode==DetailMode::Automatic ||
        detailSettings_.mode==DetailMode::Disabled;
    const bool focus = context_.get() && context_.get()->hasFocus();
    std::fprintf(stderr,
        "ATOK detail component=settings event=%s reason=%s session=%u request=%u "
        "generation=%llu epoch=%llu active=%d focus=%d busy=%d created=%d failed=%d "
        "reset_pending=%d composition_active=%d mode_pending=%d settings_pending=%d "
        "settings_attempted=%d detail_ready=%d helper_available=%d deferred_keys=%zu\n",
        event ? event : "unknown", reason ? reason : "unknown", session_, request,
        (unsigned long long)detailSettings_.generation, (unsigned long long)epoch_,
        active_ ? 1 : 0, focus ? 1 : 0, client_.busy() ? 1 : 0, created_ ? 1 : 0,
        failed_ ? 1 : 0, resetChecking_ ? 1 : 0, compositionActive_ ? 1 : 0,
        modeQueryPending_ ? 1 : 0, detailSettings_.pending ? 1 : 0,
        detailSettings_.attempted ? 1 : 0, detailReady ? 1 : 0,
        detailSettings_.available ? 1 : 0, deferredKeys_.size());
    std::fflush(stderr);
}
void Engine::traceDictionary(const char *state, uint32_t request, uint32_t ordinal,
                             size_t entries, int replySeen, uint32_t code, uint64_t ticket) {
    if (!traceDetail_) return;
    // Fixed metadata only: no dictionary name, id, title or body text. The
    // caller passes the ticket so a post-display trace keeps the transaction
    // identity after the pending fields have been reset.
    const bool currentValid=latestSnapshotValid_ && latestSnapshot_.visible &&
        latestSnapshot_.focused && latestSnapshot_.ordinal==ordinal;
    std::fprintf(stderr,
        "ATOK detail component=engine event=dictionary_query state=%s request=%u "
        "session=%u ordinal=%u entries=%zu reply=%d code=%u ticket=%llu current_valid=%d\n",
        state,request,session_,ordinal,entries,replySeen,code,
        (unsigned long long)ticket,currentValid ? 1 : 0);
    std::fflush(stderr);
}
void Engine::syncDetailFeature() {
    if (detailSettings_.mode!=DetailMode::Automatic && detailSettings_.mode!=DetailMode::Manual) {
        clearDetailInsert();
        if (detailBridge_) {
            // Send the last hide before closing stdin. The Engine-owned
            // reaper keeps the child identity alive across this bridge reset.
            hideDetail(DetailReason::FeatureOff);
            if (!explainDisplayed_ && !explainQueryPending_) detailBridge_.reset();
        }
        return;
    }
    ensureDetailBridge();
}
bool Engine::ensureDetailBridge() {
    if (detailBridge_ && detailBridge_->enabled()) return true;
    detailBridge_.reset();
    auto bridge=std::make_unique<DetailBridge>(instance_->eventLoop(),detailChildReaper_.get());
    const auto &path=detailEnvExplicit_ ? detailHelperPath_ : std::string(ATOK_DEFAULT_DETAIL_VIEWER);
    bridge->setInsertCapability(detailInsertEnabled_,detailInsertSpanEnabled_);
    if (!bridge->start(path)) {
        // A missing, unsafe or otherwise unstartable helper disables only the
        // optional detail window; normal input remains untouched.
        traceDetail("helper",DetailReason::HelperUnavailable);
        FCITX_WARN() << "ATOK installed detail viewer unavailable or unsafe; detail view disabled";
        return false;
    }
    detailBridge_=std::move(bridge);
    detailBridge_->setNavigationHandler([this](const DetailNavigationAction &action){ navigationAction(action); });
    detailBridge_->setNavigationAppliedHandler([this](const DetailNavigationApplied &applied){ navigationApplied(applied); });
    detailBridge_->setInsertHandler([this](const DetailInsertAction &action){ detailInsertAction(action); });
    traceDetail("helper",DetailReason::HelperStarted);
    return true;
}
void Engine::refreshDetailSettings() {
    traceSettings("refresh", "none", 0);
    hideDetail(DetailReason::SettingsChanged);
    ++detailSettings_.generation;
    if (!detailSettings_.generation) ++detailSettings_.generation;
    detailSettings_.mode=DetailMode::Unknown;
    detailSettings_.pending=false; detailSettings_.attempted=false;
    detailSettings_.probeSeen=false; detailSettings_.probeIdle=false;
    detailSettings_.probeError=false; detailSettings_.queryError=false;
    detailSettings_.replySeen=false; detailSettings_.replyBytes.clear();
    detailSettings_.querySnapshotSeen=false; detailSettings_.querySnapshotIdle=false;
    if (!detailSettings_.available) {
        // A build without the optional viewer has no detail feature to gate;
        // avoid delaying ordinary input for settings that cannot be used.
        detailSettings_.attempted=true;
        detailSettings_.mode=DetailMode::Failed;
        syncDetailFeature();
        return;
    }
    syncDetailFeature();
    queueDetailSettingsProbe();
}
void Engine::queueDetailSettingsProbe() {
    if (detailSettings_.attempted || detailSettings_.pending ||
        detailSettings_.mode==DetailMode::Automatic || detailSettings_.mode==DetailMode::Manual ||
        detailSettings_.mode==DetailMode::Disabled || detailSettings_.mode==DetailMode::Failed ||
        !active_ || resetChecking_ || !session_ || !client_.alive() ||
        !context_.get() || !context_.get()->hasFocus()) return;
    detailSettings_.pending=true;
    detailSettings_.probeSeen=false; detailSettings_.probeIdle=false; detailSettings_.probeError=false;
    Request probe{State,session_,{},epoch_};
    probe.detailSettingsProbe=true;
    probe.detailSettingsGeneration=detailSettings_.generation;
    const bool probeQueued=client_.enqueue(std::move(probe));
    if (probeQueued) {
        traceSettings("probe_queued", "ok", 0);
    } else {
        completeDetailReadback(false);
        traceSettings("probe_queued", "enqueue_failed", 0);
    }
}
void Engine::completeDetailReadback(bool valid, const char *queryDoneReason, uint32_t request) {
    detailSettings_.pending=false;
    detailSettings_.attempted=true;
    const DetailMode previousMode=detailSettings_.mode;
    if (valid) {
        int mode=-1;
        if (!parseDetailSettingsReply(detailSettings_.replyBytes,mode)) {
            valid=false;
            if (queryDoneReason && std::string_view(queryDoneReason)=="ok")
                queryDoneReason="invalid_reply";
        } else {
            detailSettings_.mode=mode==0 ? DetailMode::Disabled : mode==1 ? DetailMode::Manual : DetailMode::Automatic;
        }
    }
    if (!valid) detailSettings_.mode=DetailMode::Failed;
    detailSettings_.replySeen=false; detailSettings_.replyBytes.clear();
    detailSettings_.probeSeen=false; detailSettings_.probeIdle=false; detailSettings_.probeError=false;
    detailSettings_.queryError=false; detailSettings_.querySnapshotSeen=false; detailSettings_.querySnapshotIdle=false;
    syncDetailFeature();
    // A confirmed mode change can alter candidate annotations. Refresh the
    // already visible candidate list without waiting for another snapshot,
    // but only under the same focus/state guards as ordinary snapshot handling.
    if (previousMode!=detailSettings_.mode && latestSnapshotValid_ && latestSnapshot_.visible &&
        !latestSnapshot_.candidates.empty() && latestSnapshot_.focused && active_ &&
        !resetChecking_ && !failed_ && created_ && session_ && client_.alive() &&
        context_.get() && context_.get()->hasFocus()) {
        showCandidates(latestSnapshot_);
        if (auto *ic=context_.get()) ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
    }
    if (queryDoneReason) traceSettings("query_done", queryDoneReason, request);
    drainDeferredKeysIfReady();
}
void Engine::drainDeferredKeysIfReady() {
    if (modeQueryPending_ || characterTypeQueryPending_ || modeQueryDeferred_ ||
        characterTypeQueryDeferred_ || characterTypeFailed_ || detailSettings_.pending ||
        resetChecking_ || (auxService_ && auxService_->savePending()) ||
        drainingDeferredKeys_) return;
    drainingDeferredKeys_=true;
    while (!resetChecking_ && !modeQueryPending_ && !characterTypeQueryPending_ &&
           !modeQueryDeferred_ && !characterTypeQueryDeferred_ &&
           !characterTypeFailed_ && !detailSettings_.pending &&
           !(modeReadbackEnabled() && !modeKnown_) &&
           !(auxService_ && auxService_->savePending()) &&
           !deferredKeys_.empty() && client_.alive() && client_.hasQueueCapacity()) {
        const auto epoch=epoch_;
        auto key=std::move(deferredKeys_.front());
        deferredKeys_.pop_front();
        if (key.epoch!=epoch) {
            if ((key.conversionTrigger || key.frontendReplay) && conversionBarrierPending_)
                --conversionBarrierPending_;
            continue;
        }
        if (!dispatchDeferredKey(key)) {
            if (client_.alive() && epoch_==epoch && key.epoch==epoch_)
                deferredKeys_.push_front(std::move(key));
            break;
        }
        if (!client_.alive() || epoch_!=epoch) break;
    }
    drainingDeferredKeys_=false;
    if (deferredKeys_.empty()) queuePressureDeferred_=false;
}
void Engine::scheduleDetailRetry() {
    if (detailFetch_.queryPending) return;
    if (detailSettings_.mode==DetailMode::Manual && !detailDisplay_.displayed && !detailFetch_.immediateRequested) return;
    detailFetch_.queryPending=true;
    detailFetch_.pendingEpoch=epoch_;
    detailFetch_.pendingSession=session_;
    detailFetch_.pendingOrdinal=latestSnapshot_.ordinal;
    detailFetch_.pendingGeneration=compositionGeneration_;
    detailFetch_.queryRetries=0;
    // Recreate a completed one-shot source instead of relying on re-enabling
    // it while it is being removed from the event loop.
    detailFetch_.queryTimer.reset();
    const auto delay=(detailDisplay_.displayed || detailFetch_.immediateRequested) ? 0 : kNativeSelectionDelayUsec;
    detailFetch_.queryTimer=instance_->eventLoop().addTimeEvent(CLOCK_MONOTONIC,
        fcitx::now(CLOCK_MONOTONIC)+delay,1,[this](fcitx::EventSourceTime *event,uint64_t) {
            if (!detailFetch_.queryPending) return false;
            if (epoch_!=detailFetch_.pendingEpoch || session_!=detailFetch_.pendingSession ||
                !detailBridge_ || !detailBridge_->enabled() || !active_ || resetChecking_ || !created_ ||
                !latestSnapshotValid_ || !coherentDetailCandidate(latestSnapshot_,detailFetch_.immediateRequested) ||
                latestSnapshot_.ordinal!=detailFetch_.pendingOrdinal ||
                compositionGeneration_!=detailFetch_.pendingGeneration ||
                !context_.get() || !context_.get()->hasFocus()) {
                detailFetch_.queryPending=false; detailFetch_.immediateRequested=false; detailFetch_.queryRetries=0; return false;
            }
            if (client_.busy()) {
                // Local pass-through work may remain queued behind the press,
                // or a still in-flight ensure waits for the worker.  Retry
                // without restarting the quiet interval; any newly accepted
                // key/lookup cancels this reservation.
                if (++detailFetch_.queryRetries>512) {
                    detailFetch_.queryPending=false; detailFetch_.immediateRequested=false; detailFetch_.queryRetries=0; return false;
                }
                event->setTime(fcitx::now(CLOCK_MONOTONIC)+1000); event->setOneShot(); return true;
            }
            // The LE-side ensure waits for the quiet reservation and must be
            // armed before the read-only query is issued.
            if (!detailFetch_.ensureSent) issueDetailEnsure();
            if (!detailFetch_.ensureSent) {
                if (++detailFetch_.queryRetries>512) {
                    detailFetch_.queryPending=false; detailFetch_.immediateRequested=false; detailFetch_.queryRetries=0; return false;
                }
                event->setTime(fcitx::now(CLOCK_MONOTONIC)+1000); event->setOneShot(); return true;
            }
            detailFetch_.queryPending=false; detailFetch_.queryRetries=0;
            issueDetailQuery();
            return false;
        });
}
void Engine::issueDetailRequest() {
    // First automatic display in a composition (or after a real close/session
    // boundary) needs the LE-side ensure.  Later candidate changes within the
    // same composition read the read-only cache directly.
    if (!detailFetch_.ensureSent) {
        if (!detailFetch_.ensuring) issueDetailEnsure(); // May wait for a drained passthrough.
        return;
    }
    issueDetailQuery();
}
void Engine::issueDetailEnsure() {
    if (!detailBridge_ || !detailBridge_->enabled() || !client_.alive() || client_.busy() ||
        !active_ || resetChecking_ || !created_ || !session_ || !latestSnapshotValid_ ||
        !coherentDetailCandidate(latestSnapshot_,detailFetch_.immediateRequested) ||
        !context_.get() || !context_.get()->hasFocus()) return;
    const auto ticket=++compositionGeneration_;
    detailFetch_.ticket=ticket; detailFetch_.expectedOrdinal=latestSnapshot_.ordinal; detailDisplay_.contextGeneration=epoch_;
    detailFetch_.expectedPageKey=snapshotPageKey(latestSnapshot_);
    detailFetch_.expectedPreedit=latestSnapshot_.preedit.utf8;
    // Keep an already armed quiet reservation aligned with the ensure ticket.
    detailFetch_.pendingGeneration=compositionGeneration_;
    detailFetch_.ensuring=true; detailFetch_.ensureSnapshotSeen=false; detailFetch_.replySeen=false; detailFetch_.detail=DetailData{};
    Request ensure{EnsureDetail,session_,integers({1,detailFetch_.expectedOrdinal}),epoch_}; ensure.auxTag=ticket;
    if (!client_.enqueue(std::move(ensure))) {
        detailFetch_.ticket=0; detailFetch_.ensuring=false;
        traceDetail("ensure",DetailReason::QueryQueueFailed,-1,0,detailFetch_.expectedOrdinal,ticket,0);
        return;
    }
    traceDetail("ensure",DetailReason::EnsureIssued,-1,0,detailFetch_.expectedOrdinal,ticket,ticket);
}
void Engine::issueDetailQuery() {
    if (!detailBridge_ || !detailBridge_->enabled() || !client_.alive() || client_.busy() ||
        !active_ || resetChecking_ || !created_ || !session_ || !latestSnapshotValid_ ||
        !coherentDetailCandidate(latestSnapshot_,detailFetch_.immediateRequested) ||
        !context_.get() || !context_.get()->hasFocus()) return;
    const auto ticket=++compositionGeneration_;
    detailFetch_.ticket=ticket; detailFetch_.expectedOrdinal=latestSnapshot_.ordinal; detailDisplay_.contextGeneration=epoch_;
    detailFetch_.expectedPageKey=snapshotPageKey(latestSnapshot_);
    detailFetch_.expectedPreedit=latestSnapshot_.preedit.utf8;
    detailFetch_.ensuring=false; detailFetch_.replySeen=false; detailFetch_.detail=DetailData{};
    Request detail{GetDetail,session_,integers({2}),epoch_}; detail.auxTag=ticket;
    if (!client_.enqueue(std::move(detail))) {
        detailFetch_.ticket=0;
        traceDetail("query",DetailReason::QueryQueueFailed,-1,0,detailFetch_.expectedOrdinal,ticket,0);
        return;
    }
    traceDetail("query",DetailReason::QueryIssued,-1,0,detailFetch_.expectedOrdinal,ticket,ticket);
}
void Engine::requestDictionaryAvailability() {
    // Metadata refresh is part of the optional detail feature. Keep the normal
    // query available whenever the viewer bridge is usable, and also allow the
    // confirmed-disabled case to refresh stale worker availability without
    // reviving the window. Unknown/Failed/unavailable configurations do not
    // gain an extra query path.
    const bool viewerAvailable = detailBridge_ && detailBridge_->enabled();
    const bool disabledMetadataRefresh = detailSettings_.mode==DetailMode::Disabled && detailSettings_.available;
    if(!(viewerAvailable || disabledMetadataRefresh) || !client_.alive() ||
       !latestSnapshotValid_ || !latestSnapshot_.visible || !latestSnapshot_.focused ||
       latestSnapshot_.candidates.empty() || !latestSnapshot_.ordinal || latestSnapshot_.ordinal>65535 ||
       !active_ || resetChecking_ || !created_ || !context_.get() || !context_.get()->hasFocus()) {
        if(!latestSnapshotValid_ || !latestSnapshot_.visible || latestSnapshot_.candidates.empty())
            dictionaryAvailability_.lastPage.clear();
        return;
    }
    const auto page=snapshotPageKey(latestSnapshot_);
    if(dictionaryAvailability_.pending || page==dictionaryAvailability_.lastPage) return;
    const auto ticket=++dictionaryAvailability_.serial;
    Request request{QueryDictionaryAvailability,session_,integers({1,latestSnapshot_.ordinal}),epoch_};
    request.auxTag=ticket;
    dictionaryAvailability_.pending=true;
    dictionaryAvailability_.pendingPage=page;
    dictionaryAvailability_.pendingInputGeneration=dictionaryAvailability_.inputGeneration;
    dictionaryAvailability_.pendingEpoch=epoch_;
    dictionaryAvailability_.pendingSession=session_;
    dictionaryAvailability_.pendingOrdinal=latestSnapshot_.ordinal;
    dictionaryAvailability_.lastPage=page;
    traceDetail("dictionary_availability",DetailReason::QueryIssued,-1,0,
                latestSnapshot_.ordinal,ticket,ticket);
    if(!client_.enqueue(std::move(request))) {
        dictionaryAvailability_.pending=false;
        dictionaryAvailability_.pendingPage.clear();
        dictionaryAvailability_.lastPage.clear();
    }
}
void Engine::clearDictionarySearch() {
    dictionarySearch_.pending=false;
    dictionarySearch_.spanLink=false;
    dictionarySearch_.ticket=0;
    dictionarySearch_.epoch=0;
    dictionarySearch_.contextGeneration=0;
    dictionarySearch_.generation=0;
    dictionarySearch_.session=0;
    dictionarySearch_.ordinal=0;
    dictionarySearch_.requestId=0;
    dictionarySearch_.spanOriginRequest=0;
    dictionarySearch_.spanRootSourceIndex=0;
    dictionarySearch_.spanLinkInputGeneration=0;
    dictionarySearch_.sourcePageToken.clear();
    dictionarySearch_.sourcePageRevision=0;
    dictionarySearch_.chainWords.clear();
    dictionarySearch_.replyOrdinal=0;
    dictionarySearch_.replySeen=false;
    dictionarySearch_.miss=false;
    dictionarySearch_.word.clear();
    dictionarySearch_.sourceId.clear();
    dictionarySearch_.token.clear();
    dictionarySearch_.requestToken.clear();
    dictionarySearch_.entry=DictionaryEntry{};
    dictionarySearch_.headword=Text{};
    detailFetch_.audio.clear(); detailFetch_.audioFailed=false; detailFetch_.audioRequestId=0;
}
void Engine::clearSpanLinkLedger() {
    detailDisplay_.spanLinkOriginRequest=0;
    detailDisplay_.spanLinkRootSourceIndex=0;
    detailDisplay_.spanLinkInputGeneration=0;
    detailDisplay_.spanLinkEpoch=0;
    detailDisplay_.spanLinkCorrection=false;
    detailDisplay_.spanRootValid=false;
    detailDisplay_.spanLinkNavigated=false;
    detailDisplay_.spanRootTitle.clear();
    detailDisplay_.spanRootDictionary.clear();
    detailDisplay_.spanRootEntries.clear();
    detailDisplay_.appliedPages.clear();
}
void Engine::navigationApplied(const DetailNavigationApplied &applied) {
    if(!detailDisplay_.displayed || !detailDisplay_.currentSpan || !detailDisplay_.snapshotValid ||
       applied.session!=session_ || applied.contextGeneration!=detailDisplay_.contextGeneration ||
       applied.compositionGeneration!=detailDisplay_.generation || applied.ordinal!=0 ||
        applied.pageToken.empty() || !applied.revision ||
        applied.dictionaryId.empty() ||
       !detailDisplay_.spanLinkOriginRequest ||
       detailDisplay_.spanLinkInputGeneration!=dictionaryAvailability_.inputGeneration ||
       detailDisplay_.spanLinkEpoch!=epoch_ ||
       !context_.get() || !context_.get()->hasFocus()) return;
    if(!latestSnapshotValid_ || !latestSnapshot_.focused ||
        !(detailDisplay_.spanLinkCorrection ? coherentCorrectionSpan(latestSnapshot_)
                                             : coherentCurrentSpan(latestSnapshot_)) ||
        latestSnapshot_.preedit.utf8!=detailDisplay_.snapshot.preedit.utf8 ||
        latestSnapshot_.cursor!=detailDisplay_.snapshot.cursor ||
        latestSnapshot_.feedback!=detailDisplay_.snapshot.feedback) return;
    auto &pages=detailDisplay_.appliedPages;
    if(applied.requestToken=="root" && applied.word.empty()) {
        const std::string expected="span-page-"+std::to_string(session_)+"-"+
            std::to_string(detailDisplay_.contextGeneration)+"-"+
            std::to_string(detailDisplay_.generation)+":"+applied.dictionaryId;
        if(applied.token!=std::to_string(detailDisplay_.generation) ||
           applied.pageToken!=expected || applied.revision!=detailDisplay_.generation ||
            (detailDisplay_.spanLinkCorrection
                ? (applied.dictionaryId.size()!=11 ||
                   applied.dictionaryId.compare(0,10,"span-only:")!=0 ||
                   applied.dictionaryId.back()<'0' || applied.dictionaryId.back()>'9')
                : !canonicalElectronicDictionaryId(applied.dictionaryId))) return;
        if(std::any_of(pages.begin(),pages.end(),[&](const auto &p) {
            return p.pageToken==applied.pageToken && p.revision==applied.revision &&
                   p.dictionaryId==applied.dictionaryId && p.applied;
        })) return;
        pages.erase(std::remove_if(pages.begin(),pages.end(),[&](const auto &p) {
            return p.pageToken==applied.pageToken && p.dictionaryId==applied.dictionaryId;
        }),pages.end());
        DetailDisplayState::AppliedPage root;
        root.pageToken=applied.pageToken; root.displayToken=applied.token;
        root.requestToken="root";
        root.dictionaryId=applied.dictionaryId;
        root.expectedDictionaryId=applied.dictionaryId;
        root.revision=applied.revision; root.originRequest=detailDisplay_.spanLinkOriginRequest;
        root.epoch=detailDisplay_.spanLinkEpoch;
        // Root receipts are indexed by the immutable entry list captured at
        // first display. dictionaryIds is the mutable per-slot identity and a
        // sibling traversal may already have rewritten it, so it can neither
        // locate nor authenticate the first visit of an untouched root tab.
        if(detailDisplay_.spanRootEntries.empty()) return;
        const auto rootEntry=std::find_if(detailDisplay_.spanRootEntries.begin(),
            detailDisplay_.spanRootEntries.end(),[&](const DictionaryEntry &entry) {
                return entry.id.utf8==applied.dictionaryId;
            });
        if(rootEntry==detailDisplay_.spanRootEntries.end()) return;
        root.sourceIndex=static_cast<uint32_t>(
            rootEntry-detailDisplay_.spanRootEntries.begin());
        if(root.sourceIndex>9 ||
           root.sourceIndex>=detailDisplay_.dictionaryIds.size() ||
           detailDisplay_.dictionaryIds[root.sourceIndex]!=applied.dictionaryId) return;
        if(detailDisplay_.spanLinkCorrection) {
            // span-only ids encode the immutable root slot; keep the receipt
            // pinned to the same position in the original entry list.
            if(root.sourceIndex!=static_cast<std::uint32_t>(applied.dictionaryId.back()-'0')) return;
        } else {
            // The root list stays canonical and contiguous at first display
            // even after another slot has traversed to a different dictionary.
            for(std::uint32_t i=0;i<detailDisplay_.spanRootEntries.size();++i)
                if(detailDisplay_.spanRootEntries[i].id.utf8!="electronic:"+std::to_string(i)) return;
        }
        root.applied=true;
        if(pages.size()>=16) { clearSpanLinkLedger(); return; }
        pages.push_back(std::move(root));
        return;
    }
    if(applied.word.empty()) return;
    if(applied.requestToken.empty()) return;
    auto page=std::find_if(pages.begin(),pages.end(),[&](const auto &p) {
        return p.pageToken==applied.pageToken && p.revision==applied.revision &&
               p.requestToken==applied.requestToken &&
               p.acknowledgedWord==applied.word &&
               p.expectedDictionaryId==applied.dictionaryId && !p.applied;
    });
    if(page==pages.end() || applied.token!=page->displayToken) return;
    if(page->epoch!=epoch_) return;
    const auto sourceIndex=page->sourceIndex;
    if(sourceIndex>=detailDisplay_.dictionaryIds.size()) return;
    // Replacing the same viewer tab retires its prior page token. A stale
    // token can no longer authorize a click against newly rendered content.
    const auto targetId=applied.dictionaryId;
    for(auto it=pages.begin();it!=pages.end();) {
        if((it->pageToken!=applied.pageToken || it->revision!=applied.revision) &&
           it->sourceIndex==sourceIndex) it=pages.erase(it);
        else ++it;
    }
    page=std::find_if(pages.begin(),pages.end(),[&](const auto &p) {
        return p.pageToken==applied.pageToken && p.revision==applied.revision;
    });
    if(page==pages.end()) return;
    page->dictionaryId=targetId;
    page->applied=true;
    detailDisplay_.dictionaryIds[sourceIndex]=targetId;
    detailDisplay_.spanLinkNavigated=true;
}
void Engine::retainDisplayedDictionaries(const std::vector<DictionaryEntry> &entries,bool includeHomonym) {
    detailDisplay_.dictionaryIds.clear();
    if(includeHomonym) detailDisplay_.dictionaryIds.push_back("homonym");
    for(const auto &entry:entries) detailDisplay_.dictionaryIds.push_back(entry.id.utf8);
}
void Engine::sendNavigationCancel() {
    // An engine-side rejection is not a miss: tell the waiting viewer to clear
    // its pending action without substituting or re-showing old content.
    if(!dictionarySearch_.pending || !detailBridge_ || !detailBridge_->enabled()) return;
    DetailNavigationResult result;
    result.token=dictionarySearch_.token;
    result.requestToken=dictionarySearch_.requestToken;
    result.session=dictionarySearch_.session;
    result.contextGeneration=dictionarySearch_.contextGeneration;
    result.compositionGeneration=dictionarySearch_.generation;
    result.ordinal=dictionarySearch_.ordinal;
    result.dictionaryId=dictionarySearch_.sourceId;
    result.word=dictionarySearch_.word;
    result.miss=false;
    result.cancel=true;
    if(!detailBridge_->navigationResult(result))
        traceDictionary("nav_cancel_write_failed",0,dictionarySearch_.ordinal,0,0,0,dictionarySearch_.ticket);
}
void Engine::sendNavigationCancel(const DetailNavigationAction &action) {
    if(!detailBridge_ || !detailBridge_->enabled()) return;
    DetailNavigationResult result;
    result.token=action.token;
    result.requestToken=action.requestToken;
    result.session=action.session;
    result.contextGeneration=action.contextGeneration;
    result.compositionGeneration=action.compositionGeneration;
    result.ordinal=action.ordinal;
    result.dictionaryId=action.dictionaryId;
    result.word=action.word;
    result.cancel=true;
    if(!detailBridge_->navigationResult(result))
        traceDictionary("nav_cancel_write_failed",0,action.ordinal,0,0,0,0);
}
void Engine::navigationAction(const DetailNavigationAction &action) {
    // The optional detail feature may already be gone; a late click is ignored.
    if(!detailBridge_ || !detailBridge_->enabled()) return;
    // A new viewer requestToken supersedes the old one even if its source
    // identity no longer matches the Engine's last accepted display. Cancel the
    // new token and drop the old request before its eventual reply can mutate
    // the display or provenance.
    if(dictionarySearch_.pending) {
        sendNavigationCancel(action);
        if(dictionarySearch_.spanLink || detailDisplay_.currentSpan)
            clearSpanLinkLedger();
        clearDictionarySearch();
        return;
    }
    if(!detailDisplay_.displayed || !active_ || resetChecking_ || !created_ || !session_ ||
       !context_.get() || !context_.get()->hasFocus()) {
        sendNavigationCancel(action);
        return;
    }
    if(!latestSnapshotValid_ || !latestSnapshot_.focused) {
        sendNavigationCancel(action);
        return;
    }
    // Complete identity: the source tab must belong to the display that is
    // still shown, and the ordinal must still be the focused candidate. An
    // obsolete ordinal or unrelated generation is ignored without disabling
    // the helper.
    if(action.session!=session_ || action.contextGeneration!=detailDisplay_.contextGeneration ||
       action.compositionGeneration!=detailDisplay_.generation ||
       action.token!=std::to_string(detailDisplay_.generation) ||
       action.ordinal!=detailDisplay_.ordinal) {
        sendNavigationCancel(action);
        return;
    }
    if(detailDisplay_.currentSpan) {
        auto cancelSpanLink=[&] { sendNavigationCancel(action); };
        // q26 link traversal is limited to sources in the displayed span.
        // span-only ids are display positions, not dictionary identity.
        if(!detailDisplay_.spanLinkOriginRequest ||
           detailDisplay_.spanLinkInputGeneration!=dictionaryAvailability_.inputGeneration ||
           detailDisplay_.spanLinkEpoch!=epoch_ ||
           action.ordinal ||
            !(detailDisplay_.spanLinkCorrection ? coherentCorrectionSpan(latestSnapshot_)
                                                 : coherentCurrentSpan(latestSnapshot_)) ||
           !detailDisplay_.snapshotValid ||
           latestSnapshot_.preedit.utf8!=detailDisplay_.snapshot.preedit.utf8 ||
           latestSnapshot_.cursor!=detailDisplay_.snapshot.cursor ||
           latestSnapshot_.feedback!=detailDisplay_.snapshot.feedback)
             { cancelSpanLink(); return; }
        auto sourcePage=std::find_if(detailDisplay_.appliedPages.begin(),detailDisplay_.appliedPages.end(),
            [&](const auto &page) {
                return page.applied && page.pageToken==action.pageToken &&
                       page.revision==action.revision &&
                       page.displayToken==action.token &&
                       page.dictionaryId==action.dictionaryId &&
                       page.originRequest==detailDisplay_.spanLinkOriginRequest;
            });
        std::uint32_t source=0;
        std::vector<std::string> priorWords;
        if(sourcePage==detailDisplay_.appliedPages.end()) {
            // Legacy viewers have no receipt protocol. Permit only a direct
            // click on an unchanged q26 root tab; never infer an applied
            // linked page from the successful transport write.
            if(!action.pageToken.empty() || action.revision ||
               action.dictionaryId.size()!=11 ||
               action.dictionaryId.compare(0,10,"span-only:")!=0 ||
               action.dictionaryId.back()<'0' || action.dictionaryId.back()>'9') {
                cancelSpanLink(); return;
            }
            source=static_cast<std::uint32_t>(action.dictionaryId.back()-'0');
            if(source>=detailDisplay_.dictionaryIds.size() ||
               detailDisplay_.dictionaryIds[source]!=action.dictionaryId) {
                cancelSpanLink(); return;
            }
        } else {
            if(sourcePage->words.size()>=4) { cancelSpanLink(); return; }
            source=sourcePage->sourceIndex;
            priorWords=sourcePage->words;
        }
         if(source>9) { cancelSpanLink(); return; }
        uint32_t units=0;
        if(!spanLinkWordUnits(action.word,units)) { cancelSpanLink(); return; }
        auto chain=std::move(priorWords);
        chain.push_back(action.word);
        Bytes payload=chain.size()==1
            ? integers({1,detailDisplay_.spanLinkOriginRequest,source})
            : integers({2,detailDisplay_.spanLinkOriginRequest,source,
                        static_cast<uint32_t>(chain.size())});
        for(const auto &word:chain)
            if(!appendUtf16Text(payload,word) || payload.size()>MaxFrame-16) {
                cancelSpanLink(); return;
            }
        stopDetailAudio();
        if(navigationSerial_>=9007199254740991ULL) {
            cancelSpanLink(); clearSpanLinkLedger(); return;
        }
        const auto ticket=++navigationSerial_;
        dictionarySearch_=DictionarySearchState{};
        dictionarySearch_.pending=true;
        dictionarySearch_.spanLink=true;
        dictionarySearch_.requiresApplyAck=!action.pageToken.empty();
        dictionarySearch_.ticket=ticket;
        dictionarySearch_.epoch=epoch_;
        dictionarySearch_.contextGeneration=action.contextGeneration;
        dictionarySearch_.generation=action.compositionGeneration;
        dictionarySearch_.session=action.session;
        dictionarySearch_.ordinal=0;
        dictionarySearch_.spanOriginRequest=detailDisplay_.spanLinkOriginRequest;
        dictionarySearch_.spanRootSourceIndex=source;
        dictionarySearch_.spanLinkInputGeneration=detailDisplay_.spanLinkInputGeneration;
        if(sourcePage!=detailDisplay_.appliedPages.end()) {
            dictionarySearch_.sourcePageToken=sourcePage->pageToken;
            dictionarySearch_.sourcePageRevision=sourcePage->revision;
        }
        dictionarySearch_.chainWords=std::move(chain);
        dictionarySearch_.word=action.word;
        dictionarySearch_.sourceId=action.dictionaryId;
        dictionarySearch_.token=action.token;
        dictionarySearch_.requestToken=action.requestToken;
        Request link{QuerySpanLink,session_,std::move(payload),epoch_};
        link.internal=true;
        link.auxTag=ticket;
        if(!client_.enqueue(std::move(link))) clearDictionarySearch();
        return;
    }
    // Preserve the established type-21 behavior; only the span-link query may
    // queue behind an in-flight readonly transaction.
    if(client_.busy()) return;
    if(!latestSnapshot_.visible || !latestSnapshot_.ordinal ||
       action.ordinal!=latestSnapshot_.ordinal || action.ordinal>65535) return;
    // Only canonical exported electronic ids are searchable sources.
    if(!canonicalElectronicDictionaryId(action.dictionaryId)) return;
    const bool known=std::find(detailDisplay_.dictionaryIds.begin(),detailDisplay_.dictionaryIds.end(),
                               action.dictionaryId)!=detailDisplay_.dictionaryIds.end();
    if(!known) return;
    uint32_t units=0;
    if(!navigationWordUnits(action.word,units)) return;
    Bytes payload=integers({2,action.ordinal});
    if(!appendUtf16Text(payload,action.dictionaryId) || !appendUtf16Text(payload,action.word)) return;
    if(payload.size()>MaxFrame-16) return;
    // A deliberate dictionary traversal replaces the currently selected tab;
    // stop its audio before waiting for the resolved entry or a miss.
    stopDetailAudio();
    if(navigationSerial_>=9007199254740991ULL) { sendNavigationCancel(action); return; }
    const auto ticket=++navigationSerial_;
    dictionarySearch_.pending=true;
    dictionarySearch_.spanLink=false;
    dictionarySearch_.ticket=ticket;
    dictionarySearch_.epoch=epoch_;
    dictionarySearch_.contextGeneration=action.contextGeneration;
    dictionarySearch_.generation=action.compositionGeneration;
    dictionarySearch_.session=action.session;
    dictionarySearch_.ordinal=action.ordinal;
    dictionarySearch_.requestId=0;
    dictionarySearch_.replyOrdinal=0;
    dictionarySearch_.replySeen=false;
    dictionarySearch_.miss=false;
    dictionarySearch_.word=action.word;
    dictionarySearch_.sourceId=action.dictionaryId;
    dictionarySearch_.token=action.token;
    dictionarySearch_.requestToken=action.requestToken;
    dictionarySearch_.entry=DictionaryEntry{};
    dictionarySearch_.headword=Text{};
    Request search{SearchDictionary,session_,std::move(payload),epoch_};
    search.internal=true;
    search.auxTag=ticket;
    traceDictionary("nav_issued",0,action.ordinal,0,0,0,ticket);
    if(!client_.enqueue(std::move(search))) {
        traceDictionary("nav_queue_failed",0,action.ordinal,0,0,0,ticket);
        clearDictionarySearch();
    }
}
void Engine::detailInsertAction(const DetailInsertAction &action) {
    const auto noncePrefix=action.token+"-insert-";
    const bool nonceForDisplay=action.requestToken.rfind(noncePrefix,0)==0 &&
        action.requestToken.size()>noncePrefix.size() &&
        std::all_of(action.requestToken.begin()+static_cast<std::ptrdiff_t>(noncePrefix.size()),
                    action.requestToken.end(),[](unsigned char c){return c>='0'&&c<='9';});
    if (!detailBridge_ || !detailBridge_->enabled() || !detailInsertEnabled_ ||
        detailInsert_.pending || !detailDisplay_.displayed ||
        detailDisplay_.generation==insertBlockedDisplay_ ||
        !active_ || failed_ || resetChecking_ || !created_ || !session_ ||
        !client_.alive() || client_.busy() || drainingDeferredKeys_ ||
        !keys_.empty() || !deferredKeys_.empty() ||
        !context_.get() || !context_.get()->hasFocus() ||
        (inputQuarantined_ && inputQuarantineSession_==session_) ||
        detailSettings_.pending || modeQueryPending_ || characterTypeQueryPending_ ||
        modeQueryDeferred_ || characterTypeQueryDeferred_ ||
        characterTypeFailed_ || (auxService_ && auxService_->savePending()) ||
        dictionarySearch_.pending || detailFetch_.currentSpanPending ||
        detailFetch_.ensuring || detailFetch_.queryPending) return;
    if (!nonceForDisplay) return;
    if (detailDisplay_.currentSpan && !detailInsertSpanEnabled_) return;
    if (!latestSnapshotValid_ || !latestSnapshot_.focused || !detailDisplay_.snapshotValid ||
        action.session!=session_ ||
        action.contextGeneration!=detailDisplay_.contextGeneration ||
        action.compositionGeneration!=detailDisplay_.generation ||
        action.token!=std::to_string(detailDisplay_.generation) ||
        action.ordinal!=detailDisplay_.ordinal) return;
    if (detailDisplay_.currentSpan) {
        if (action.ordinal!=0 || action.targetKind!="span" ||
            !(detailDisplay_.spanLinkCorrection ? coherentCorrectionSpan(latestSnapshot_)
                                                : coherentCurrentSpan(latestSnapshot_)) ||
            latestSnapshot_.preedit.utf8!=detailDisplay_.snapshot.preedit.utf8 ||
            latestSnapshot_.cursor!=detailDisplay_.snapshot.cursor ||
            latestSnapshot_.feedback!=detailDisplay_.snapshot.feedback) return;
    } else {
        if (action.ordinal==0 ||
            (!action.targetKind.empty() && action.targetKind!="candidate") ||
            !coherentDetailCandidate(latestSnapshot_,true) ||
            latestSnapshot_.ordinal!=action.ordinal ||
            snapshotPageKey(latestSnapshot_)!=snapshotPageKey(detailDisplay_.snapshot) ||
            !sameSnapshotIdentity(detailDisplay_.snapshot,latestSnapshot_)) return;
    }
    if (action.activeTab>=detailDisplay_.dictionaryIds.size() ||
        detailDisplay_.dictionaryIds[action.activeTab]!=action.dictionaryId ||
        !validInsertText(action.text)) return;

    if (!insertNonceTracker_.consume(action.token, action.requestToken)) return;
    detailInsert_=DetailInsertState{};
    detailInsert_.pending=true;
    detailInsert_.text=action.text;
    detailInsert_.requestToken=action.requestToken;
    detailInsert_.sourceState=detailDisplay_.snapshot;
    detailInsert_.session=session_;
    detailInsert_.epoch=epoch_;
    detailInsert_.focusGeneration=focusGeneration_;
    detailInsert_.contextGeneration=detailDisplay_.contextGeneration;
    detailInsert_.compositionGeneration=detailDisplay_.generation;
    detailInsert_.ordinal=action.ordinal;
    detailInsert_.dictionaryId=action.dictionaryId;
    detailInsert_.currentSpan=detailDisplay_.currentSpan;
    resetEscapeAttempts_=0;
    resetChecking_=true; resetEmpty_=false; resetCancel_=false; resetSawState_=false;
    if (!client_.enqueueLifecycleBatch({{Focus,session_,integers({1}),0,true},
                                       {State,session_,{},0,true}})) {
        cancelDetailInsert("queue_failed");
        return;
    }
    traceDetail("insert_start",DetailReason::Insert,0,0,action.ordinal,
                detailDisplay_.generation,0);
}

void Engine::clearDetailInsert() {
    detailInsert_=DetailInsertState{};
}

void Engine::cancelDetailInsert(const char *why,uint32_t request) {
    if (!detailInsert_.pending) return;
    const auto blocked=detailInsert_.compositionGeneration;
    traceDetail("insert_cancelled",DetailReason::InsertCancelled,0,0,
                detailInsert_.ordinal,blocked,0);
    (void)why;
    if(request) cancelledInsertRequest_=request;
    clearDetailInsert();
    insertBlockedDisplay_=blocked;
    resetChecking_=false; resetEmpty_=false; resetCancel_=false; resetSawState_=false;
    resetEscapeAttempts_=0;
    if (client_.alive() && session_ && active_ && context_.get() && context_.get()->hasFocus())
        client_.enqueueLifecycleBatch({{Focus,session_,integers({1}),epoch_}});
    drainDeferredKeysIfReady();
}

void Engine::commitDetailInsert() {
    auto *ic=context_.get();
    const bool valid=detailInsert_.pending && client_.alive() && active_ && created_ &&
        !failed_ && !handoffCancel_ && detailInsert_.session==session_ &&
        detailInsert_.epoch==epoch_ && detailInsert_.focusGeneration==focusGeneration_ &&
        detailDisplay_.displayed && detailDisplay_.snapshotValid &&
        detailDisplay_.generation==detailInsert_.compositionGeneration &&
        detailDisplay_.contextGeneration==detailInsert_.contextGeneration &&
        detailDisplay_.ordinal==detailInsert_.ordinal &&
        detailDisplay_.currentSpan==detailInsert_.currentSpan &&
        !(inputQuarantined_ && inputQuarantineSession_==session_) &&
        ic && ic->hasFocus() && detailInsert_.verifiedValid &&
        detailInsert_.verifiedState.preedit.utf8.empty() &&
        !detailInsert_.verifiedState.visible &&
        detailInsert_.verifiedState.focused &&
        validInsertText(detailInsert_.text);
    if (!valid) {
        traceDetail("insert_dropped",DetailReason::InsertCancelled,0,0,
                    detailInsert_.ordinal,detailInsert_.compositionGeneration,0);
        clearDetailInsert();
        return;
    }
    auto text=std::move(detailInsert_.text);
    const auto ordinal=detailInsert_.ordinal;
    const auto generation=detailInsert_.compositionGeneration;
    hideDetail(DetailReason::Insert);
    ic->commitString(text);
    traceDetail("insert_committed",DetailReason::Insert,0,0,ordinal,generation,0);
    clearDetailInsert();
}

void Engine::maybeQueryDetail(const Request &q) {
    if (!detailBridge_ || !detailBridge_->enabled() || (q.type!=Key && q.type!=Lookup) ||
        q.epoch!=epoch_ || !active_ || resetChecking_ || !created_ || session_!=q.session ||
        !client_.alive() || !latestSnapshotValid_ || !latestSnapshot_.focused ||
        !latestSnapshot_.visible || !latestSnapshot_.ordinal || latestSnapshot_.ordinal>latestSnapshot_.total ||
        latestSnapshot_.ordinal>65535 || latestSnapshot_.ordinal>latestSnapshot_.pageStart+latestSnapshot_.candidates.size() ||
        !context_.get() || !context_.get()->hasFocus()) return;
    // Manual mode does not even arm the automatic first-display path. Once a
    // detail window has been explicitly opened, candidate updates remain live.
    if (detailSettings_.mode==DetailMode::Manual && !detailDisplay_.displayed) return;
    // A KEY can carry a window action (show/page/hide) and leave the selected
    // candidate unchanged. That action updates the already displayed window;
    // it must not trigger a second detail read from the same KEY transaction.
    if (detailDisplay_.displayed && q.type==Key && std::any_of(latestSnapshot_.windowActions.begin(),
        latestSnapshot_.windowActions.end(),[](const auto &action){return action.origin==1;})) return;
    // The fixed BasicAux ensure must reach the LE before the read-only cache
    // read, so CAtokSessionMng stores the homonym status for the whole
    // conversion.  It is issued at the same moment the quiet reservation is
    // armed; even when the client is still draining a passthrough release the
    // armed hook retries it without extending the reservation.
    if (!detailFetch_.ensureSent && !detailFetch_.ensuring) issueDetailEnsure();
    // The first display uses the native 1.5-second reservation. Later updates
    // are immediate; the timer callback still waits for local release work to
    // drain without losing the latest selected candidate.
    scheduleDetailRetry();
}
void Engine::showCandidates(const SnapshotData &state) {
    ++candidateGeneration_;
    candidatesVisible_=state.visible && !state.candidates.empty();
    auto *ic=context_.get();
    if (!ic) return;
    if (!candidatesVisible_) {
        ic->inputPanel().setCandidateList(nullptr);
        syncDetailAnchor();
        return;
    }
    auto generation=candidateGeneration_;
    std::weak_ptr<int> lifetime=candidateLifetime_;
    ic->inputPanel().setCandidateList(std::make_unique<LookupList>(state,
        [this, lifetime, generation](uint32_t action, uint32_t ordinal) {
            if (lifetime.lock()) lookup(generation, action, ordinal);
        }, context_, detailSettings_.mode!=DetailMode::Disabled, false,
        candidateKeys_.alphabet ? detail_internal::CandidateKeyPolicy::Alphabet :
                                  detail_internal::CandidateKeyPolicy::Numeric));
    syncDetailAnchor();
}
void Engine::clearPrediction(bool updateUI) {
    ++prediction_.generation; if (!prediction_.generation) ++prediction_.generation;
    prediction_.visible=false; prediction_.replySeen=prediction_.snapshotSeen=false;
    prediction_.requestId=prediction_.revisionHi=prediction_.revisionLo=0;
    prediction_.snapshot=SnapshotData{};
    prediction_.expectedSnapshot=SnapshotData{}; prediction_.candidates.clear(); prediction_.cursor=prediction_.kind=0; prediction_.poisoned=false;
    prediction_.lookupPending=false; // Any pending one-shot belonged to this state.
    prediction_.lookupRetries=0;
    if (updateUI) if (auto *ic=context_.get(); ic && !candidatesVisible_) {
        ic->inputPanel().setCandidateList(nullptr);
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
    }
}
bool Engine::maybeQueryPrediction(const Request &q) {
    // A boundary that invalidates the press itself consumes the one-shot
    // reservation. These are not conditions the idle drain can repair.
    if (q.type!=Key || q.epoch!=epoch_ || q.session!=session_ || !active_ || failed_ || resetChecking_ ||
        prediction_.disabled || candidatesVisible_ || prediction_.visible) {
        prediction_.lookupPending=false; prediction_.lookupRetries=0;
        return false;
    }
    auto *ic=context_.get();
    if (!ic || !ic->hasFocus()) {
        prediction_.lookupPending=false; prediction_.lookupRetries=0;
        return false;
    }
    // A queued release/passthrough (or a still-running transaction) is a
    // temporary condition: leave the reservation armed for the drain hook
    // instead of losing the tooltip until the next physical key. An invalid
    // snapshot is also kept for the same reason; the drain hook bounds the
    // number of idle boundaries it may span.
    if (client_.busy() || !latestSnapshotValid_) return false;
    const auto &s=latestSnapshot_;
    if (!s.focused || s.visible || s.candidates.size() || s.preedit.utf8.empty() || s.feedback.empty()) {
        prediction_.lookupPending=false; prediction_.lookupRetries=0;
        return false;
    }
    const bool ordinaryPrediction=std::all_of(s.feedback.begin(),s.feedback.end(),[](uint32_t f){ return f==2; });
    const bool correction=measuredCorrectionFeedback(s.feedback);
    if (!ordinaryPrediction && !correction) {
        prediction_.lookupPending=false; prediction_.lookupRetries=0;
        return false;
    }
    prediction_.inputGeneration=dictionaryAvailability_.inputGeneration;
    prediction_.snapshot=SnapshotData{}; prediction_.expectedSnapshot=s; prediction_.replySeen=prediction_.snapshotSeen=false;
    prediction_.poisoned=false; prediction_.candidates.clear(); prediction_.cursor=prediction_.kind=0;
    prediction_.lookupPending=false; prediction_.lookupRetries=0;
    Request query{QueryPrediction,session_,integers({2}),epoch_};
    if (!client_.enqueue(std::move(query))) { clearPrediction(); return false; }
    return true;
}
bool Engine::deferForQueuePressure(DeferredKey key,bool front) {
    if (deferredKeys_.size()>=256) return false;
    if (front) deferredKeys_.push_front(std::move(key));
    else deferredKeys_.push_back(std::move(key));
    queuePressureDeferred_=true;
    return true;
}
void Engine::retryPredictionLookup() {
    if (!prediction_.lookupPending) return;
    // Runs only on the idle drain boundary (the caller guarantees no current
    // request). A Key still in flight owns the first evaluation at its own
    // Done, and an already displayed prediction is not re-queried (this is a
    // retry of the skipped lookup, never a visible-0 retry of the old state).
    if (client_.currentRequestType()==Key) return;
    if (prediction_.visible) { prediction_.lookupPending=false; prediction_.lookupRetries=0; return; }
    if (!client_.alive() || prediction_.disabled || candidatesVisible_ ||
        !context_.get() || !context_.get()->hasFocus()) {
        prediction_.lookupPending=false; prediction_.lookupRetries=0;
        return;
    }
    // A still-busy client or a snapshot that is momentarily invalid is retried
    // at the next drain boundary, not on a timer and not indefinitely. Each
    // boundary is one opportunity; a genuine state change (press/reset/focus)
    // re-arms a fresh reservation.
    if (client_.busy() || !latestSnapshotValid_) {
        if (++prediction_.lookupRetries>=kPredictionDrainRetryLimit) {
            prediction_.lookupPending=false; prediction_.lookupRetries=0;
        }
        return;
    }
    maybeQueryPrediction(Request{Key,session_,{},epoch_});
    if (prediction_.lookupPending && ++prediction_.lookupRetries>=kPredictionDrainRetryLimit) {
        prediction_.lookupPending=false; prediction_.lookupRetries=0;
    }
}
void Engine::traceExplain(const char *event,const char *reason,uint64_t revision,
                          size_t lines,int visible) {
    if (!traceDetail_) return;
    std::fprintf(stderr,"ATOK detail component=explain event=%s reason=%s revision=%llu lines=%zu visible=%d\n",
        event,reason,(unsigned long long)revision,lines,visible);
    std::fflush(stderr);
}
void Engine::closeExplainPane(const char *reason) {
    if (detailBridge_ && detailBridge_->enabled())
        detailBridge_->explainHide(session_,detailDisplay_.contextGeneration,++explainDisplaySerial_);
    explainDisplayed_=false;
    syncDetailAnchor();
    traceExplain("hide",reason,0,0,0);
}
void Engine::failExplainClosed(const char *reason) {
    explainDisabled_=true;
    explainQueryPending_=false;
    explainReplySeen_=explainSnapshotSeen_=false;
    explainFault_=false;
    explainTransientFailureCode_=0;
    pendingExplain_=ExplainData{};
    // Malformed optional data or an old worker must not tear down the existing
    // dictionary viewer or affect the input connection.
    closeExplainPane(reason);
    explainAppliedRevision_=0;
}
void Engine::maybeQueryExplain(const Request &q) {
    if (q.type!=Key || q.epoch!=epoch_ || q.session!=session_ || !active_ || failed_ ||
        resetChecking_ || explainDisabled_ || explainQueryPending_ || !detailSettings_.available || !created_ ||
        !client_.alive() || !context_.get() || !context_.get()->hasFocus() ||
        !latestSnapshotValid_ || !latestSnapshot_.focused || !client_.hasQueueCapacity()) return;
    explainExpectedSnapshot_=latestSnapshot_;
    explainExpectedPreedit_=latestSnapshot_.preedit.utf8;
    explainExpectedEpoch_=epoch_;
    explainInputGeneration_=dictionaryAvailability_.inputGeneration;
    explainReplySeen_=explainSnapshotSeen_=explainFault_=false;
    explainTransientFailureCode_=0;
    explainRequestId_=0;
    pendingExplain_=ExplainData{};
    explainQueryPending_=true;
    if (!client_.enqueue({QueryExplain,session_,integers({1}),epoch_}))
        failExplainClosed("query_enqueue");
}
void Engine::explainReply(const Request &q,const Reply &r) {
    if (!explainQueryPending_ || q.type!=QueryExplain) return;
    if (q.epoch!=explainExpectedEpoch_ || q.epoch!=epoch_ || q.session!=session_ ||
        !active_ || failed_ || resetChecking_ || explainInputGeneration_!=dictionaryAvailability_.inputGeneration ||
        !context_.get() || !context_.get()->hasFocus()) {
        // Stale work is silently ignored; importantly it cannot close or
        // replace a currently displayed newer explanation.
        explainQueryPending_=false;
        return;
    }
    if (explainFault_) {
        if (r.type==Done) failExplainClosed("malformed_reply");
        return;
    }
    if (r.type==Snapshot && r.session!=q.session) return;
    if (r.session!=q.session) { failExplainClosed("session"); return; }
    if (explainTransientFailureCode_ && r.type!=Done && r.type!=Snapshot) {
        failExplainClosed("unexpected_transient_error_followup");
        return;
    }
    if (r.type==Done && explainTransientFailureCode_) {
        if (r.code!=explainTransientFailureCode_) {
            failExplainClosed("transient_error_mismatch");
            return;
        }
        explainQueryPending_=false;
        explainTransientFailureCode_=0;
        explainReplySeen_=explainSnapshotSeen_=false;
        pendingExplain_=ExplainData{};
        return;
    }
    if (r.type==Error && (r.code==3 || r.code==5)) {
        // A worker-local state/engine failure is temporary for this
        // read-only cache query. Close only this pane; a later KEY may make
        // one fresh attempt. Do not retry from this reply or its DONE.
        explainTransientFailureCode_=r.code;
        explainReplySeen_=explainSnapshotSeen_=false;
        pendingExplain_=ExplainData{};
        closeExplainPane("temporary_query_error");
        explainAppliedRevision_=0;
        return;
    }
    if (r.type==Error || (r.type==Done && r.code) || r.type==Commit || r.type==Forward) {
        if (r.type==Done || r.type==Error) failExplainClosed("worker_error");
        else failExplainClosed("side_effect");
        return;
    }
    if (r.type==ExplainReply) {
        if (explainReplySeen_ || !r.request) { failExplainClosed("duplicate"); return; }
        explainReplySeen_=true;
        explainRequestId_=r.request;
        pendingExplain_=r.explain;
        return;
    }
    if (r.type==Snapshot) {
        if (r.session!=q.session) return; // QUERY snapshots are broadcast to every surviving session.
        if (explainSnapshotSeen_) { failExplainClosed("duplicate_snapshot"); return; }
        if (!sameSnapshotIdentity(explainExpectedSnapshot_,r.state)) {
            // State changed while the read-only query was in flight. This is a
            // stale ticket, not malformed optional data; retain the prior pane.
            explainQueryPending_=false;
            explainReplySeen_=explainSnapshotSeen_=false;
            pendingExplain_=ExplainData{};
            return;
        }
        explainSnapshotSeen_=true;
        latestSnapshot_=r.state;
        latestSnapshotValid_=true;
        return;
    }
    if (r.type==Done) {
        explainQueryPending_=false;
        if (!explainReplySeen_ || !explainSnapshotSeen_ || !r.request || r.request!=explainRequestId_) {
            failExplainClosed("missing_reply_or_snapshot");
            return;
        }
        if (pendingExplain_.preedit!=explainExpectedPreedit_ || !latestSnapshotValid_ ||
            !sameSnapshotIdentity(explainExpectedSnapshot_,latestSnapshot_) || !context_.get() ||
            !context_.get()->hasFocus() || explainInputGeneration_!=dictionaryAvailability_.inputGeneration) {
            // A stale completion is not authoritative. Keep the previous pane.
            explainReplySeen_=explainSnapshotSeen_=false;
            pendingExplain_=ExplainData{};
            return;
        }
        explainReplySeen_=explainSnapshotSeen_=false;
        if (!pendingExplain_.visible) {
            if (detailBridge_ && detailBridge_->enabled())
                detailBridge_->explainHide(session_,detailDisplay_.contextGeneration,++explainDisplaySerial_);
            explainDisplayed_=false; explainAppliedRevision_=0; explainAppliedSession_=session_;
            syncDetailAnchor();
            traceExplain("apply","hidden",0,0,0);
            pendingExplain_=ExplainData{};
            return;
        }
        if (explainAppliedSession_==session_ && explainAppliedRevision_==pendingExplain_.revision) {
            pendingExplain_=ExplainData{};
            return;
        }
        if (!ensureDetailBridge()) { traceExplain("helper","unavailable",0,0,0); failExplainClosed("helper"); return; }
        const auto generation=++explainDisplaySerial_;
        std::string heading="校正解説";
        for(const auto &line:pendingExplain_.lines)
            if(line.type==2) { heading=line.text.utf8; break; }
        detailBridge_->explainDisplay(session_,detailDisplay_.contextGeneration,generation,heading,pendingExplain_.lines);
        explainDisplayed_=true;
        // The 0x87 notification selects the explanation tab; this does not
        // replace or advance any detail snapshot.
        detailBridge_->selectExplain(session_,detailDisplay_.contextGeneration,generation);
        syncDetailAnchor();
        explainAppliedRevision_=pendingExplain_.revision;
        explainAppliedSession_=session_;
        traceExplain("apply","visible",pendingExplain_.revision,pendingExplain_.lines.size(),1);
        pendingExplain_=ExplainData{};
        return;
    }
    // An unrecognized optional response closes only the explanation feature.
    failExplainClosed("unexpected_reply");
}
void Engine::lookup(uint64_t generation, uint32_t action, uint32_t ordinal) {
    auto *ic=context_.get();
    if (prediction_.visible && action==8) {
        if (generation!=candidateGeneration_ || !ic || !ic->hasFocus() || !active_ || resetChecking_ ||
            failed_ || !created_ || !session_ || !client_.alive() || client_.busy() ||
            prediction_.inputGeneration!=dictionaryAvailability_.inputGeneration || !latestSnapshotValid_ ||
            !sameSnapshotIdentity(prediction_.snapshot,latestSnapshot_)) return;
        if (ordinal==0 || ordinal>prediction_.candidates.size()) return;
        explainQueryPending_=false;
        if(explainDisplayed_) closeExplainPane("candidate_changed");
        const auto hi=prediction_.revisionHi, lo=prediction_.revisionLo;
        clearPrediction(); ++candidateGeneration_;
        client_.enqueue({SelectPrediction,session_,integers({2,hi,lo,ordinal-1}),epoch_});
        return;
    }
    if (generation!=candidateGeneration_ || !candidatesVisible_ || !ic || !ic->hasFocus() ||
        !active_ || resetChecking_ || failed_ || !created_ || !session_ || !client_.alive() || client_.busy()) return;
    // Invalidate this page immediately: duplicate clicks must not queue commits.
    ++candidateGeneration_;
    ++dictionaryAvailability_.inputGeneration;
    clearSpanLinkLedger();
    explainQueryPending_=false;
    if(explainDisplayed_) closeExplainPane("candidate_changed");
    // Candidate movement abandons only the pending fetch.  The already shown
    // body stays until a newer valid reply or a real close boundary.
    traceDetail("fetch_invalidated",DetailReason::Lookup,-1,0,detailFetch_.expectedOrdinal,
                detailFetch_.ticket,detailFetch_.ticket);
    stopDetailAudio();
    clearDetailFetch();
    client_.enqueue({Lookup, session_, integers({action, ordinal}), epoch_});
}
void Engine::observeNativeWorkerExit(const char *context) {
    if (!nativeWorker_ || workerExitTimer_) return;
    workerExitContext_=context;
    workerExitPid_=nativeWorker_->pid();
    workerExitAttempts_=0;
    if (nativeWorker_->exited()) {
        logNativeWorkerExit(context,workerExitPid_,true,nativeWorker_->exitStatus());
        return;
    }
    // Socket EOF can precede process exit.  Give the child the same grace the
    // synchronous stop gave it, but observe only through short event-loop
    // polls: the Fcitx event thread never waits, and a child that exits on its
    // own is reaped with its real status before any signal could change it.
    workerExitTimer_=instance_->eventLoop().addTimeEvent(CLOCK_MONOTONIC,
        fcitx::now(CLOCK_MONOTONIC)+10000,0,[this](fcitx::EventSourceTime *timer,uint64_t) {
            ++workerExitAttempts_;
            const bool observed=nativeWorker_ && nativeWorker_->exited();
            if (observed) {
                const int status=nativeWorker_ ? nativeWorker_->exitStatus() : -1;
                logNativeWorkerExit(workerExitContext_.c_str(),workerExitPid_,true,status);
                return false; // Leave the source allocated until the next start/destruction.
            }
            // 500ms: ask the child to stop.  750ms: force it.  Both only send a
            // signal; the reap still happens on a later poll.
            if (workerExitAttempts_==50 && nativeWorker_) nativeWorker_->terminate();
            if (workerExitAttempts_==75 && nativeWorker_) nativeWorker_->escalate();
            if (workerExitAttempts_>=3000) {
                logNativeWorkerExit(workerExitContext_.c_str(),workerExitPid_,false,
                                    nativeWorker_ ? nativeWorker_->exitStatus() : -1);
                return false;
            }
            timer->setNextInterval(10000); timer->setOneShot(); return true;
        });
}
void Engine::failure(const std::string &reason) {
    // Recovery is asynchronous: never block the Fcitx event thread on waitpid.
    traceSettings("client_failure", "worker_failed", 0);
    clearInputQuarantineStatus();
    clearDetailInsert();
    observeNativeWorkerExit("failure");
    if (auxService_) { auxService_->close(); auxServiceNeedsRestart_=true; }
    clearPrediction(); prediction_.disabled=false; explainQueryPending_=false; if(explainDisplayed_) closeExplainPane("worker_failure"); hideDetail(DetailReason::WorkerFailure);
    resetChecking_=false; resetEmpty_=false; handoffCancel_=false;
    pendingHandoffTarget_.unwatch();
    resetCancel_=false; resetSawState_=false; resetEscapeAttempts_=0;
    deferredKeys_.clear(); conversionBarrierPending_=0;
    queuePressureDeferred_=false;
    ++epoch_;
    spanHomeRelease_.reset();
    workerRetryEligible_=active_ && context_.get() && context_.get()->hasFocus();
    if (!workerRetryEligible_ && context_.get()) context_.unwatch();
    failed_=true; active_=false; created_=false; keys_.clear(); nativeForwardedCodes_.clear(); clearPanel();
    workerStarting_=false; workerReadyTimer_.reset(); startupKeys_.clear();
    modeQueryPending_=false; modeKnown_=false; modeReplySeen_=false;
    modeQueryDeferred_=false; characterTypeQueryDeferred_=false;
    modeQueryEpoch_=0; queriedMode_=-1; modeReplyBytes_.clear();
    recoveryModeReadbackPending_=false; recoveryCharacterReadbackPending_=false;
    recoveryKeyRebasePending_=false;
    kanaMode_=false;
    characterTypeKnown_=false; characterTypeQueryPending_=false; characterTypeQueryEpoch_=0;
    characterTypeFailed_=false; characterTypeReplySeen_=false; characterTypeReplyBytes_.clear();
    alphabetCharacterType_=false;
    ++detailSettings_.generation; if (!detailSettings_.generation) ++detailSettings_.generation;
    detailSettings_.mode=DetailMode::Unknown; detailSettings_.pending=false;
    detailSettings_.attempted=false; detailSettings_.probeSeen=false;
    detailSettings_.probeIdle=false; detailSettings_.probeError=false;
    detailSettings_.replySeen=false; detailSettings_.queryError=false;
    detailSettings_.querySnapshotSeen=false; detailSettings_.querySnapshotIdle=false;
    detailSettings_.replyBytes.clear();
    candidateKeys_.pending=false; candidateKeys_.replySeen=false; candidateKeys_.error=false;
    candidateKeys_.snapshotSeen=false; candidateKeys_.replyBytes.clear();
    candidateKeys_.alphabet=false;
    ++candidateKeys_.generation; if (!candidateKeys_.generation) ++candidateKeys_.generation;
    latestSnapshot_=SnapshotData{}; latestSnapshotValid_=false;
    dictionaryAvailability_.pending=false;
    FCITX_ERROR() << "ATOK isolated prototype disabled: " << reason;
    armWorkerRetry();
}
void Engine::discardDeferredKeys() {
    size_t reservations=0;
    for (const auto &key : deferredKeys_)
        if (key.conversionTrigger || key.frontendReplay) ++reservations;
    deferredKeys_.clear();
    queuePressureDeferred_=false;
    conversionBarrierPending_ = reservations > conversionBarrierPending_
        ? 0 : conversionBarrierPending_ - reservations;
}
void Engine::tryResumePendingHandoff() {
    auto *target=pendingHandoffTarget_.get();
    if (!target) return;
    if (!target->hasFocus()) { pendingHandoffTarget_.unwatch(); return; }
    if (active_ || !handoffReady_ || !created_ || !client_.alive() || client_.busy() ||
        resetChecking_ || compositionActive_ || drainingDeferredKeys_ ||
        !deferredKeys_.empty() || modeQueryPending_ || modeQueryDeferred_ ||
        characterTypeQueryDeferred_ ||
        detailSettings_.pending || (auxService_ && auxService_->savePending())) return;
    if (explainDisplayed_) closeExplainPane("context_change");
    clearDetailInsert();
    explainQueryPending_=false; explainAppliedRevision_=0; explainAppliedSession_=0;
    hideDetail(DetailReason::ContextChange);
    ++epoch_; ++candidateGeneration_; candidatesVisible_=false;
    detachInputQuarantineStatus();
    context_.unwatch(); context_=target->watch(); pendingHandoffTarget_.unwatch();
    if (++focusGeneration_==0) ++focusGeneration_;
    keys_.clear(); nativeForwardedCodes_.clear(); compositionActive_=false;
    finishActivate(target,true);
}
void Engine::armWorkerRetry() {
    // A stopped fcitx5 time source cannot be re-armed. Replace the old source
    // only outside its callback; the guard also handles reentrant failures.
    if (workerRetryInCallback_) return;
    workerRetryTimer_.reset();
    workerRetryTimer_=instance_->eventLoop().addTimeEvent(CLOCK_MONOTONIC,
        fcitx::now(CLOCK_MONOTONIC)+workerRetryDelay_,0,
        [this](fcitx::EventSourceTime *timer,uint64_t) {
            workerRetryInCallback_=true;
            bool retry=false;
            if (!failed_ || !workerRetryEligible_) workerRetryDelay_=1000000;
            else {
                auto *ic=context_.get();
                const bool restarted=ic && ic->hasFocus() && restartWorker(ic) && !failed_;
                if (!restarted) retry=true;
            }
            workerRetryInCallback_=false;
            if (retry) {
                timer->setNextInterval(workerRetryDelay_); timer->setOneShot();
                workerRetryDelay_=std::min(workerRetryDelay_*2,uint64_t(30000000));
                return true;
            }
            return false;
        });
    workerRetryDelay_=std::min(workerRetryDelay_*2,uint64_t(30000000));
}
bool Engine::restartWorker(fcitx::InputContext *ic) {
    if (!failed_) return true;
    workerRetryEligible_=ic && ic->hasFocus();
    if (!workerRetryEligible_) return false;
    // Reap the old worker through the nonblocking poll only; never wait on it.
    if (nativeWorker_ && !nativeWorker_->exited()) return false;
    client_.close();
    nativeWorker_.reset();
    session_=0;
    failed_=false;
    if (!startSession(ic)) {
        if (workerStarting_) return true; // native startup continues asynchronously
        failed_=true; active_=false; created_=false; session_=0;
        armWorkerRetry();
        return false;
    }
    finishActivate(ic);
    return true;
}
bool Engine::startSession(fcitx::InputContext *ic) {

        clearDetailInsert();
        clearInputQuarantineStatus();
        const char *allow=std::getenv("ATOK_FCITX_ALLOW_ISOLATED");
        const char *path=std::getenv("ATOK_FCITX_SOCKET");
        const bool useNative=(!allow || std::string_view(allow)!="1" || !path) && nativeRequested_;
        if ((!allow || std::string_view(allow)!="1" || !path) && !useNative) {
            FCITX_WARN() << "ATOK requires an explicit isolated socket or native-worker opt-in"; return false;
        }
        if (!nextSession_) { client_.abort("session IDs exhausted"); return false; }
        context_=ic->watch(); session_=nextSession_++; lastWindowActionSequence_=0;
        keyActionSnapshotPending_=false; keyActionSnapshot_.windowActions.clear(); created_=false;
        explainDisabled_=explainQueryPending_=explainDisplayed_=false;
        explainAppliedRevision_=explainAppliedSession_=0; explainFault_=false;
        pendingExplain_=ExplainData{};
        if (!client_.alive()) {
            if (useNative) {
                if (!nativeWorker_) nativeWorker_=std::make_unique<NativeWorker>();
                nativeWorker_->setInstalledGui(installedGui_);
                nativeWorker_->setInstalledDicut(installedDicut_);
                std::string error;
                if (!nativeWorker_->start(error)) { FCITX_ERROR() << "ATOK native worker: " << error; session_=0; return false; }
                // A previous worker's observation timer belongs to that pid.
                workerExitTimer_.reset();
                workerExitContext_.clear(); workerExitPid_=-1; workerExitAttempts_=0;
                workerStarting_=true; active_=true;
                const uint32_t startupSession=session_;
                const uint64_t startupEpoch=epoch_;
                workerReadyDeadline_=fcitx::now(CLOCK_MONOTONIC)+4000000;
                workerReadyTimer_=instance_->eventLoop().addTimeEvent(CLOCK_MONOTONIC,
                    fcitx::now(CLOCK_MONOTONIC)+20000,0,[this,startupSession,startupEpoch](fcitx::EventSourceTime *timer,uint64_t) {
                        if (!workerStarting_ || session_!=startupSession || epoch_!=startupEpoch) return false;
                        if (nativeWorker_ && nativeWorker_->ready()) {
                            workerStarting_=false;
                            workerRetryDelay_=1000000;
                            if (!client_.connect(nativeWorker_->socketPath()) || !client_.enqueue({Create,session_,{}}))
                                client_.abort("native worker connection failed");
                            else {
                                const bool focused=active_;
                                client_.enqueueLifecycleBatch({{Focus,session_,integers({focused ? 1u : 0u}),epoch_}});
                                if (focused && modeReadbackEnabled() && !modeKnown_) {
                                    const auto result=queueModeReadback(false);
                                    if (result==ReadbackEnqueue::Failed) {
                                        client_.abort("could not queue native input mode query");
                                        return false;
                                    }
                                }
                                auto queued=std::move(startupKeys_); startupKeys_.clear();
                                for (auto &key:queued) {
                                    if (key.epoch!=epoch_ || !focused) continue;
                                    deferredKeys_.push_back(std::move(key));
                                }
                                drainDeferredKeysIfReady();
                                if (focused && queued.empty()) refreshDetailSettings();
                                if (focused) refreshCandidateKeyPolicy();
                                if (auto *ic=context_.get()) {
                                    if (propertyAuxAction_) { ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,propertyAuxAction_.get()); ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea); }
                                    if (dicutAction_) { ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,dicutAction_.get()); ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea); }
                                    if (helpAction_) { ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,helpAction_.get()); ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea); }
                                    syncInputQuarantineStatus();
                                }
                            }
                            return false;
                        }
                        if (!nativeWorker_ || nativeWorker_->exited() || fcitx::now(CLOCK_MONOTONIC)>=workerReadyDeadline_) {
                            workerStarting_=false; startupKeys_.clear(); conversionBarrierPending_=0;
                            spanHomeRelease_.reset();
                            active_=false; created_=false; failed_=true;
                            session_=0; context_.unwatch(); keys_.clear(); nativeForwardedCodes_.clear();
                            if (nativeWorker_) {
                                const pid_t timedOutPid=nativeWorker_->pid();
                                // Startup timeout is the sole synchronous failure
                                // path: its exit status is logged immediately.
                                nativeWorker_->stop();
                                const int status=nativeWorker_->exitStatus();
                                logNativeWorkerExit("startup_timeout",timedOutPid,status>=0,status);
                            }
                            FCITX_ERROR()<<"ATOK native worker failed to become ready before the startup deadline";
                            return false;
                        }
                        timer->setNextInterval(20000); timer->setOneShot(); return true;
                    });
                return false;
            }
            if (!client_.connect(path)) return false;
        }
        if (!client_.enqueue({Create, session_, {}})) return false;
        return true;
}
void Engine::finishActivate(fcitx::InputContext *ic, bool handoff) {
    active_=true;
    restartAuxAfterRecovery();
    lastCursorSample_.clear(); cursorSamples_=0;
    traceCursor("activate",ic);
    handoffReady_=false;
    if (!resetChecking_) {
        client_.enqueueLifecycleBatch({{Focus, session_, integers({1}), epoch_}});
        if (modeReadbackEnabled() && !modeKnown_ && !modeQueryPending_ && !modeQueryDeferred_) {
            const bool recoveryReadback=recoveryModeReadbackPending_;
            const auto result=queueModeReadback(recoveryReadback);
            if (result==ReadbackEnqueue::Queued && recoveryReadback) {
                recoveryModeReadbackPending_=false;
                recoveryCharacterReadbackPending_=true;
            }
            if (handoff && result==ReadbackEnqueue::Failed) {
                client_.abort("could not queue handoff input mode query"); return;
            }
        } else if (modeReadbackEnabled() && modeKnown_ && !characterTypeKnown_ &&
                   !characterTypeQueryPending_ && !characterTypeQueryDeferred_ &&
                   !characterTypeFailed_) {
            const auto result=queueCharacterTypeReadback(false);
            if (handoff && result==ReadbackEnqueue::Failed) {
                client_.abort("could not queue handoff character type query"); return;
            }
        }
        refreshDetailSettings();
        refreshCandidateKeyPolicy();
    }
    if (workerStarting_) return;
    if (propertyAuxAction_) { ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,propertyAuxAction_.get()); ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea); }
    if (dicutAction_) { ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,dicutAction_.get()); ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea); }
    if (helpAction_) { ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,helpAction_.get()); ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea); }
    syncInputQuarantineStatus();
}
void Engine::activate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &event) {
    traceLifecycle("activate",event.inputContext(),event.type());
    auto *ic=event.inputContext();
    if (failed_) { restartWorker(ic); return; }
    if (pendingHandoffTarget_.get() && pendingHandoffTarget_.get()!=ic)
        pendingHandoffTarget_.unwatch();
    if (context_.get()==ic && handoffCancel_) handoffCancel_=false;
    if (session_ && context_.get()!=ic) {
        if (active_) {
            if (ic->hasFocus()) {
                if (!pendingHandoffTarget_.get()) pendingHandoffTarget_=ic->watch();
                else if (pendingHandoffTarget_.get()!=ic) pendingHandoffTarget_.unwatch();
            }
            return;
        }
        // A focus-in may follow the old context's focus-out while its
        // cancellation/FOCUS=0 barrier is still queued. Retain only the
        // currently-focused candidate; the barrier still owns the handoff.
        if (resetChecking_ || handoffCancel_) {
            if (ic->hasFocus()) pendingHandoffTarget_=ic->watch();
            return;
        }
        // Rebind the single LE context only after the old frontend has gone
        // idle and its FOCUS=0 barrier has completed. Never multiplex sessions.
        if (active_ || !handoffReady_ || !created_ || client_.busy() || resetChecking_ ||
            compositionActive_ || drainingDeferredKeys_ || !deferredKeys_.empty() ||
            modeQueryPending_ || modeQueryDeferred_ || characterTypeQueryDeferred_ ||
            detailSettings_.pending ||
            (auxService_ && auxService_->savePending())) {
            if (ic->hasFocus()) pendingHandoffTarget_=ic->watch();
            // Snapshot every gate before any cancellation is queued, so the
            // refusal names the state that actually blocked the handoff rather
            // than the post-transition value. Only booleans and a pending-key
            // count are emitted: no payload, preedit or committed text.
            const int gateHandoffReady=handoffReady_ ? 1 : 0;
            const int gateCreated=created_ ? 1 : 0;
            const int gateBusy=client_.busy() ? 1 : 0;
            const int gateResetChecking=resetChecking_ ? 1 : 0;
            const int gateCompositionActive=compositionActive_ ? 1 : 0;
            const int gateDrainingDeferred=drainingDeferredKeys_ ? 1 : 0;
            const std::size_t gateDeferredKeys=deferredKeys_.size();
            const int gateModeQueryPending=modeQueryPending_ ? 1 : 0;
            const int gateDetailSettingsPending=detailSettings_.pending ? 1 : 0;
            const int gateAuxSavePending=(auxService_ && auxService_->savePending()) ? 1 : 0;
            if (compositionActive_ && !resetChecking_ && client_.alive()) {
                handoffCancel_=true; resetChecking_=true; resetEmpty_=false;
                resetCancel_=false; resetSawState_=false;
                resetEscapeAttempts_=0;
                client_.enqueueLifecycleBatch({{Focus,session_,integers({1}),0,true},
                                                {State,session_,{},0,true}});
            }
            FCITX_INFO() << "ATOK context handoff deferred until previous frontend is safely idle"
                         << " handoffReady=" << gateHandoffReady
                         << " created=" << gateCreated
                         << " busy=" << gateBusy
                         << " resetChecking=" << gateResetChecking
                         << " compositionActive=" << gateCompositionActive
                         << " drainingDeferredKeys=" << gateDrainingDeferred
                         << " deferredKeys=" << gateDeferredKeys
                         << " modeQueryPending=" << gateModeQueryPending
                         << " detailSettingsPending=" << gateDetailSettingsPending
                         << " auxSavePending=" << gateAuxSavePending;
            return;
        }
        if(explainDisplayed_) closeExplainPane("context_change");
        clearDetailInsert();
        explainQueryPending_=false; explainAppliedRevision_=0; explainAppliedSession_=0;
        hideDetail(DetailReason::ContextChange);
        ++epoch_; ++candidateGeneration_; candidatesVisible_=false;
        detachInputQuarantineStatus();
        context_.unwatch(); context_=ic->watch(); handoffReady_=false;
        if (++focusGeneration_==0) ++focusGeneration_;
        keys_.clear(); nativeForwardedCodes_.clear();
    }
    if (!session_ && !startSession(ic)) return;
    finishActivate(ic);
}
void Engine::deactivate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &event) {
    traceLifecycle("deactivate",event.inputContext(),event.type());
    if (context_.get()!=event.inputContext()) return;
    workerRetryEligible_=false;
    resetEscapeAttempts_=0;
    if (!session_) return;
    spanHomeRelease_.reset();
    clearDetailInsert();
    if (workerStarting_) {
        clearInputQuarantineStatus();
        workerStarting_=false; active_=false; startupKeys_.clear(); conversionPressActions_.clear(); conversionBarrierPending_=0;
        ++epoch_; session_=0; created_=false;
        context_.unwatch(); if (nativeWorker_) nativeWorker_->stop(); return;
    }
    const bool needsCancel=compositionActive_ &&
        !event.inputContext()->capabilityFlags().test(fcitx::CapabilityFlag::Preedit);
    const auto deactivatedFromEpoch=epoch_;
    keyActionSnapshotPending_=false; keyActionSnapshot_.windowActions.clear(); keyActionHideQuerySnapshotValid_=false; detailDisplay_.preferredDictionary.clear(); explainKeyClosePending_=false;
    clearPrediction(); explainQueryPending_=false; if(explainDisplayed_) closeExplainPane("deactivate"); hideDetail(DetailReason::Deactivate); active_=false; ++epoch_; discardDeferredKeys(); startupKeys_.clear(); conversionPressActions_.clear(); nativeForwardedCodes_.clear(); clearPanel();
    detachInputQuarantineStatus();
    conversionOffFromEpoch_=replayingConversionTrigger_ ? deactivatedFromEpoch : 0;
    conversionOffToEpoch_=replayingConversionTrigger_ ? epoch_ : 0;
    conversionOffSession_=replayingConversionTrigger_ ? session_ : 0;
    conversionOffFocusGeneration_=replayingConversionTrigger_ ? focusGeneration_ : 0;
    ++detailSettings_.generation; if (!detailSettings_.generation) ++detailSettings_.generation;
    detailSettings_.mode=DetailMode::Unknown; detailSettings_.pending=false; detailSettings_.attempted=false;
    detailSettings_.probeSeen=false; detailSettings_.replySeen=false; detailSettings_.replyBytes.clear();
    syncDetailFeature();
    handoffReady_=false;
    if (modeQueryPending_ || characterTypeQueryPending_) { modeQueryPending_=false; modeKnown_=false; } modeQueryEpoch_=0;
    modeQueryDeferred_=false; characterTypeQueryDeferred_=false;
    characterTypeKnown_=false; characterTypeQueryPending_=false; characterTypeQueryEpoch_=0; characterTypeFailed_=false; characterTypeReplySeen_=false; characterTypeReplyBytes_.clear();
    if (auxService_) auxService_->invalidateBinding();
    // Keep LE focused until the internal cancellation transaction completes.
    if (client_.alive() && !resetChecking_) {
        if (needsCancel) {
            handoffCancel_=true; resetChecking_=true; resetEmpty_=false;
            resetCancel_=false; resetSawState_=false;
            resetEscapeAttempts_=0;
            client_.enqueueLifecycleBatch({{Focus,session_,integers({1}),0,true},
                                           {State,session_,{},0,true}});
        } else client_.enqueueLifecycleBatch({{Focus, session_, integers({0}), epoch_}});
    }
}
void Engine::reset(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &event) {
    traceLifecycle("reset",event.inputContext(),event.type());
    if (context_.get()!=event.inputContext() || !session_ || !client_.alive()) return;
    spanHomeRelease_.reset();
    clearDetailInsert();
    nativeForwardedCodes_.clear();
    keyActionSnapshotPending_=false; keyActionSnapshot_.windowActions.clear(); keyActionHideQuerySnapshotValid_=false; detailDisplay_.preferredDictionary.clear(); explainKeyClosePending_=false;
    clearPrediction(); explainQueryPending_=false; if(explainDisplayed_) closeExplainPane("reset"); hideDetail(DetailReason::Reset); ++epoch_; discardDeferredKeys(); clearPanel();
    ++detailSettings_.generation; if (!detailSettings_.generation) ++detailSettings_.generation;
    detailSettings_.mode=DetailMode::Unknown; detailSettings_.pending=false; detailSettings_.attempted=false;
    detailSettings_.probeSeen=false; detailSettings_.replySeen=false; detailSettings_.replyBytes.clear();
    syncDetailFeature();
    if (modeQueryPending_ || characterTypeQueryPending_) { modeQueryPending_=false; modeKnown_=false; } modeQueryEpoch_=0;
    modeQueryDeferred_=false; characterTypeQueryDeferred_=false;
    characterTypeKnown_=false; characterTypeQueryPending_=false; characterTypeQueryEpoch_=0; characterTypeFailed_=false; characterTypeReplySeen_=false; characterTypeReplyBytes_.clear();
    if (auxService_) auxService_->invalidateBinding();
    if (resetChecking_) return; // Duplicate reset also discards input preceding this reset.
    resetChecking_=true; resetEmpty_=false;
    resetCancel_=false; resetSawState_=false;
    resetEscapeAttempts_=0;
    // Drain all accepted work first. Restore LE focus if a prior FOCUS=0 was queued.
    // Internal tags distinguish this barrier from an already pending heartbeat STATE.
    client_.enqueueLifecycleBatch({{Focus,session_,integers({1}),0,true},
                                   {State,session_,{},0,true}});
}
void Engine::destroyContext(fcitx::InputContext *ic) {
    traceLifecycle("destroy",ic,fcitx::EventType::InputContextDestroyed);
    if (context_.get()==ic) spanHomeRelease_.reset();
    if (pendingHandoffTarget_.get()==ic) pendingHandoffTarget_.unwatch();
    if (context_.get()!=ic || !session_) return;
    clearDetailInsert();
    // This observer runs before the InputContext's UI teardown. Do not remove
    // actions or request a status-area refresh through the dying context.
    inputQuarantined_=false;
    inputQuarantineSession_=0;
    keyActionSnapshotPending_=false; keyActionSnapshot_.windowActions.clear(); keyActionHideQuerySnapshotValid_=false; detailDisplay_.preferredDictionary.clear(); explainKeyClosePending_=false;
    clearPrediction(false); explainQueryPending_=false; if(explainDisplayed_) closeExplainPane("destroy"); hideDetail(DetailReason::Destroy); ++detailDisplay_.contextGeneration;
    ++detailSettings_.generation; if (!detailSettings_.generation) ++detailSettings_.generation;
    detailSettings_.mode=DetailMode::Unknown; detailSettings_.pending=false; detailSettings_.attempted=false;
    detailSettings_.probeSeen=false; detailSettings_.replySeen=false; detailSettings_.replyBytes.clear();
    // The label readback belongs to the dying session: retire it here so a late
    // reply can never be attributed to the context that replaces this one.
    // Mark the engine inactive before refreshing: refreshCandidateKeyPolicy()
    // also issues a readback when the current session is eligible.
    active_=false;
    candidateKeys_.alphabet=false;
    refreshCandidateKeyPolicy();
    syncDetailFeature();
    // The LE session ends with this context, and so does every value it
    // verified.  A later context receives a new session and must read
    // 漢字入力モード back before any key; otherwise the FE would keep the
    // config default while the LE kept its own stored mode.  A pending query
    // belongs to the destroyed session and its late replies are dropped by the
    // epoch/session checks, so it must not gate the new context forever.
    modeKnown_=false; modeQueryPending_=false; modeQueryEpoch_=0; modeReplySeen_=false; queriedMode_=-1;
    modeQueryDeferred_=false; characterTypeQueryDeferred_=false;
    modeReplyBytes_.clear();
    recoveryModeReadbackPending_=false; recoveryCharacterReadbackPending_=false;
    recoveryKeyRebasePending_=false;
    characterTypeKnown_=false; characterTypeQueryPending_=false; characterTypeQueryEpoch_=0; characterTypeFailed_=false; characterTypeReplySeen_=false; characterTypeReplyBytes_.clear(); alphabetCharacterType_=false;
    kanaMode_=false;
    if (workerStarting_) {
        workerStarting_=false; startupKeys_.clear(); conversionBarrierPending_=0;
        session_=0; active_=false; created_=false;
        context_.unwatch(); if (nativeWorker_) nativeWorker_->stop(); ++epoch_; return;
    }
    pendingHandoffTarget_.unwatch(); handoffCancel_=false;
    active_=false; created_=false;
    compositionActive_=false;
    // The pre-input-method destroy watcher runs while the frontend is tearing
    // down its UI. Invalidate callbacks/state, but never schedule UI work on it.
    ++candidateGeneration_; candidatesVisible_=false;
    if (auxService_) auxService_->invalidateBinding();
    resetChecking_=false; resetCancel_=false; resetEscapeAttempts_=0;
    discardDeferredKeys(); conversionPressActions_.clear(); ++epoch_;
    auto old=session_; session_=0; context_.unwatch(); keys_.clear(); nativeForwardedCodes_.clear();
    if (client_.alive()) client_.enqueueLifecycleBatch({{Destroy, old, {}}});
}
void Engine::keyEvent(const fcitx::InputMethodEntry &, fcitx::KeyEvent &event) {
    const auto incoming=event.rawKey();
    if (nativeWayland(event.inputContext()) && nativeModifierKey(incoming.sym())) return;
    if (context_.get()==event.inputContext()) {
        const bool isRepeat=incoming.states().test(fcitx::KeyState::Repeat);
        if (incoming.sym()==FcitxKey_Home &&
            spanHomeRelease_.consume(static_cast<uint32_t>(incoming.code()),
                                     event.isRelease(),isRepeat)) {
            event.filterAndAccept();
            return;
        }
        if (!event.isRelease() && !isRepeat && incoming.sym()!=FcitxKey_Home) {
            spanHomeRelease_.reset();
        }
    }
    if (replayingConversionGlobalOnly_) return;
    if (workerStarting_ && context_.get()==event.inputContext()) {
        if (startupKeys_.size()>=256) return;
        startupKeys_.push_back({event.rawKey(),event.isRelease(),event.time(),epoch_,
                                false,false,focusGeneration_});
        event.filterAndAccept(); return;
    }
    if (!active_ || failed_ || context_.get()!=event.inputContext() || !client_.alive()) return;
    if (replayingConversionTrigger_ && conversionReplayToken_ && !event.isRelease()) {
        auto mapped=mapKey(event.rawKey());
        if (!mapped) return;
        auto placeholder=std::find_if(keys_.begin(),keys_.end(),[this](const PendingKey &key) {
            return key.token==conversionReplayToken_;
        });
        if (placeholder==keys_.end()) return;
        ++candidateGeneration_;
        placeholder->wire=*mapped;
        placeholder->token=0;
        conversionReplayRequest_=Request{Key,session_,integers({(*mapped)[0],(*mapped)[1],(*mapped)[2]}),epoch_};
        event.filterAndAccept();
        return;
    }
    // A queued frontend replay has already reached the head of the deferred
    // FIFO. It must continue through normal Engine handling, but must not be
    // treated as fresh input by any barrier below. Conversion-key replays are
    // either global-only (handled above) or carry their ATOK placeholder token.
    const auto replayRaw=event.rawKey();
    const bool frontendReplay=replayingConversionTrigger_ &&
        !replayingConversionGlobalOnly_ && !conversionReplayToken_ &&
        event.inputContext()==frontendReplayContext_ &&
        replayRaw.code()==frontendReplayRaw_.code() &&
        replayRaw.sym()==frontendReplayRaw_.sym() &&
        replayRaw.states()==frontendReplayRaw_.states() &&
        event.isRelease()==frontendReplayRelease_ && event.time()==frontendReplayTime_;
    if (frontendReplay &&
        (frontendReplayEpoch_!=epoch_ || frontendReplayFocusGeneration_!=focusGeneration_ ||
         !event.inputContext()->hasFocus())) {
        event.filterAndAccept();
        return;
    }
    if (resetChecking_ ||
        (!frontendReplay && (drainingDeferredKeys_ || !deferredKeys_.empty()))) {
        if (queuePressureDeferred_ && !resetChecking_) {
            DeferredKey deferred{replayRaw,event.isRelease(),event.time(),
                                 frontendReplay ? frontendReplayEpoch_ : epoch_,
                                 false,frontendReplay,
                                 frontendReplay ? frontendReplayFocusGeneration_ : focusGeneration_};
            if (!deferForQueuePressure(std::move(deferred),frontendReplay)) {
                if (frontendReplay) event.filterAndAccept();
                return;
            }
            if (frontendReplay) ++conversionBarrierPending_;
            event.filterAndAccept(); return;
        }
        if (deferredKeys_.size()>=256) {
            if (frontendReplay) event.filterAndAccept();
            return;
        }
        DeferredKey deferred{replayRaw,event.isRelease(),event.time(),
                             frontendReplay ? frontendReplayEpoch_ : epoch_,
                             false,frontendReplay,
                             frontendReplay ? frontendReplayFocusGeneration_ : focusGeneration_};
        if (frontendReplay) {
            deferredKeys_.push_front(std::move(deferred));
            ++conversionBarrierPending_;
        } else {
            deferredKeys_.push_back(std::move(deferred));
        }
        event.filterAndAccept(); return;
    }
    if (modeQueryPending_ || characterTypeQueryPending_ || modeQueryDeferred_ ||
        characterTypeQueryDeferred_ || characterTypeFailed_ ||
        detailSettings_.pending || (modeReadbackEnabled() && !modeKnown_) ||
        (auxService_ && auxService_->savePending())) {
        if (queuePressureDeferred_ && !resetChecking_) {
            DeferredKey deferred{replayRaw,event.isRelease(),event.time(),
                                 frontendReplay ? frontendReplayEpoch_ : epoch_,
                                 false,frontendReplay,
                                 frontendReplay ? frontendReplayFocusGeneration_ : focusGeneration_};
            if (!deferForQueuePressure(std::move(deferred),frontendReplay)) {
                if (frontendReplay) event.filterAndAccept();
                return;
            }
            if (frontendReplay) ++conversionBarrierPending_;
            event.filterAndAccept(); return;
        }
        if (deferredKeys_.size()>=256) {
            if (frontendReplay) event.filterAndAccept();
            return;
        }
        DeferredKey deferred{replayRaw,event.isRelease(),event.time(),
                             frontendReplay ? frontendReplayEpoch_ : epoch_,
                             false,frontendReplay,
                             frontendReplay ? frontendReplayFocusGeneration_ : focusGeneration_};
        if (frontendReplay) {
            deferredKeys_.push_front(std::move(deferred));
            ++conversionBarrierPending_;
        } else {
            deferredKeys_.push_back(std::move(deferred));
        }
        event.filterAndAccept(); return;
    }
    auto raw=event.rawKey();
    // Home normally belongs to the LE. Once a verified type-22/type-26 root
    // has successfully navigated to another page, however, the viewer can
    // restore the exact original immutable display without perturbing the LE
    // (or releasing its root lease). Do this before the generic press path
    // retires the input-generation-bound span ledger.
    const bool plainHome=raw.sym()==FcitxKey_Home &&
        !(raw.states() & ~fcitx::KeyStates(fcitx::KeyState::Repeat));
    const bool homeCapture=plainHome && !event.isRelease() &&
        raw.states()==fcitx::KeyStates() &&
        detailDisplay_.displayed && detailDisplay_.currentSpan &&
        detailDisplay_.snapshotValid && detailDisplay_.spanRootValid &&
        !detailDisplay_.spanRootTitle.empty() && !detailDisplay_.spanRootDictionary.empty() &&
        !detailDisplay_.spanRootEntries.empty() &&
        std::any_of(detailDisplay_.spanRootEntries.begin(),detailDisplay_.spanRootEntries.end(),
            [this](const DictionaryEntry &entry) {
                return entry.id.utf8==detailDisplay_.spanRootDictionary;
            }) &&
        detailDisplay_.spanLinkNavigated && detailDisplay_.spanLinkOriginRequest &&
        detailDisplay_.spanLinkInputGeneration==dictionaryAvailability_.inputGeneration &&
        detailDisplay_.spanLinkEpoch==epoch_ && detailBridge_ && detailBridge_->enabled() &&
        detailDisplay_.contextGeneration==epoch_ && detailDisplay_.ordinal==0 &&
        !explainQueryPending_ &&
        !detailFetch_.currentSpanPending && !detailFetch_.queryPending &&
        !dictionarySearch_.pending && !client_.busy() && keys_.empty() &&
        deferredKeys_.empty() && latestSnapshotValid_ && latestSnapshot_.focused &&
        context_.get() && context_.get()->hasFocus() && !resetChecking_ &&
        detailDisplay_.snapshot.focused &&
        detailDisplay_.snapshot.preedit.utf8==latestSnapshot_.preedit.utf8 &&
        detailDisplay_.snapshot.cursor==latestSnapshot_.cursor &&
        detailDisplay_.snapshot.feedback==latestSnapshot_.feedback &&
        (detailDisplay_.spanLinkCorrection ? coherentCorrectionSpan(latestSnapshot_)
                                            : coherentCurrentSpan(latestSnapshot_));
    if (homeCapture) {
        if (compositionGeneration_!=std::numeric_limits<uint64_t>::max()) {
            const auto generation=++compositionGeneration_;
            detailBridge_->display(session_,detailDisplay_.contextGeneration,generation,0,
                detailDisplay_.spanRootTitle,{},detailDisplay_.spanRootEntries,false,{},true,
                detailDisplay_.spanRootDictionary,true);
            detailDisplay_.generation=generation;
            detailDisplay_.ordinal=0;
            detailDisplay_.dictionary=detailDisplay_.spanRootDictionary;
            retainDisplayedDictionaries(detailDisplay_.spanRootEntries,false);
            detailDisplay_.spanLinkNavigated=false;
            detailDisplay_.appliedPages.clear();
            detailDisplay_.snapshot=latestSnapshot_;
            detailDisplay_.snapshotValid=true;
            spanHomeRelease_.capture(raw.code());
            event.filterAndAccept();
            return;
        }
    }
    // ATOK owns key meaning. Window actions arrive in the completed KEY snapshot;
    // never infer display/cycling from a fixed Fcitx key such as End.
    // End is forwarded unchanged, but its frontend cursor metadata is still
    // sampled for the existing read-only placement diagnostics.
    const bool plainEnd=raw.sym()==FcitxKey_End &&
        !(raw.states() & ~fcitx::KeyStates(fcitx::KeyState::Repeat));
    if(plainEnd && !event.isRelease()) traceCursor("end",event.inputContext());
    // A real key release is pass-through only.  It must not discard a
    // description that is already being fetched for the press's snapshot;
    // presses, lookups, focus loss and resets still invalidate normally.
    if (!event.isRelease()) {
        // Explanation content belongs to the exact KEY-produced snapshot.
        // A later input change invalidates it; an earlier asynchronous reply
        // cannot resurrect the pane.
        explainQueryPending_=false;
        if (explainDisplayed_) explainKeyClosePending_=true;
        keyActionHideQuerySnapshotValid_=false;
        detailDisplay_.preferredDictionary.clear();
        clearPrediction();
        stopDetailAudio();
        ++dictionaryAvailability_.inputGeneration;
        clearSpanLinkLedger();
        if (detailFetch_.ticket || detailFetch_.queryPending)
            traceDetail("fetch_invalidated",DetailReason::KeyPress,-1,0,detailFetch_.expectedOrdinal,
                        detailFetch_.ticket,detailFetch_.ticket);
        clearDetailFetch();
        // Arm the one-shot drain retry once per press.  The generation bump
        // above makes this condition unconditionally true (the recorded
        // prediction generation always lags here), so this is a per-press
        // reservation of a single re-evaluation of the latest valid snapshot
        // for the drain hook: this press's initial lookup at its own KEY Done
        // may be skipped by the busy guard and the hook is its only re-serve
        // point.  The flag is single-shot: it is consumed by a
        // clearPrediction (this press, reset/deactivate/destroy/worker
        // failure/prediction handling), by a dispatched query, or by the
        // retry itself.  A focus loss that does not run through one of those
        // paths keeps it, but the retry's hasFocus gate withholds dispatch.
        if (prediction_.inputGeneration!=dictionaryAvailability_.inputGeneration)
            prediction_.lookupPending=true;
    }
    if (submitKey({event.rawKey(),event.isRelease(),event.time(),epoch_,
                   false,false,focusGeneration_})) event.filterAndAccept();
}
bool Engine::submitKey(const DeferredKey &event) {
    if (!client_.hasQueueCapacity() || modeQueryDeferred_ || characterTypeQueryDeferred_) {
        return deferForQueuePressure({event.raw,event.release,event.time,event.epoch,
                                      false,false,event.focusGeneration},drainingDeferredKeys_);
    }
    const bool effectiveKana=kanaMode_ && !alphabetCharacterType_;
    const bool canMapKana=effectiveKana && kanaLayout_ &&
        kanaLayout_->available() && event.raw.code();
    auto mapped=event.release ? std::nullopt :
        (effectiveKana ? (canMapKana ? kanaLayout_->map(event.raw) : std::nullopt)
                       : mapKey(event.raw));
    if (mapped) {
        ++candidateGeneration_;
        uint64_t recoveryKeyId=nextRecoveryModeKeyId_++;
        if(!recoveryKeyId) recoveryKeyId=nextRecoveryModeKeyId_++;
        keys_.push_back({event.raw,event.time,*mapped,false,0,recoveryKeyId});
        Request request{Key,session_,integers({(*mapped)[0],(*mapped)[1],(*mapped)[2]}),event.epoch};
        request.recoveryModeKey=true;
        request.recoveryModeKeyId=recoveryKeyId;
        request.recoveryModeRawKey={static_cast<uint32_t>(event.raw.sym()),
                                    static_cast<uint32_t>(event.raw.states()),
                                    static_cast<uint32_t>(event.raw.code())};
        request.recoveryModeFocusGeneration=event.focusGeneration;
        const auto ref=context_;
        const auto sid=session_;
        const auto keyEpoch=event.epoch;
        const auto keyFocus=event.focusGeneration;
        const auto raw=event.raw; const auto keyTime=event.time;
        request.recoveryModeFallback=[this,ref,sid,keyEpoch,keyFocus,raw,keyTime,recoveryKeyId] {
            auto pending=std::find_if(keys_.begin(),keys_.end(),[recoveryKeyId](const PendingKey &key) {
                return key.recoveryKeyId==recoveryKeyId;
            });
            if(pending!=keys_.end()) keys_.erase(pending);
            auto *ic=ref.get();
            if(ic && sid==session_ && keyEpoch==epoch_ && keyFocus==focusGeneration_ &&
               active_ && ic==context_.get() && ic->hasFocus())
                forwardRawKey(ic,raw,false,keyTime);
        };
        const bool queued=client_.enqueue(std::move(request));
        return queued;
    } else {
        // Defer even passthrough/release keys behind pending commits. Do not retain KeyEvent.
        auto ref=context_; auto sid=session_; auto raw=event.raw;
        auto release=event.release; auto time=event.time; auto epoch=event.epoch;
        const bool queued=client_.enqueueLocal([this, ref, sid, raw, release, time, epoch] {
            auto *ic=ref.get();
            if (ic && sid==session_ && epoch==epoch_ && !resetChecking_ && active_ && ic->hasFocus())
                forwardRawKey(ic,raw,release,time);
        });
        return queued;
    }
}
bool Engine::nativeWayland(const fcitx::InputContext *ic) const {
    return ic && ic->frontendName()=="wayland";
}
void Engine::forwardRawKey(fcitx::InputContext *ic,const fcitx::Key &key,bool release,int time) {
    if (!ic) return;
    if (nativeWayland(ic) && key.code()) {
        if (release) {
            auto it=std::find(nativeForwardedCodes_.begin(),nativeForwardedCodes_.end(),uint32_t(key.code()));
            if (it==nativeForwardedCodes_.end()) return;
            nativeForwardedCodes_.erase(it);
        } else if (std::find(nativeForwardedCodes_.begin(),nativeForwardedCodes_.end(),uint32_t(key.code()))==nativeForwardedCodes_.end()) {
            if (nativeForwardedCodes_.size()>=256) return;
            nativeForwardedCodes_.push_back(uint32_t(key.code()));
        }
        ic->forwardKey(fcitx::Key(FcitxKey_None,fcitx::KeyStates(),key.code()),release,time);
        return;
    }
    ic->forwardKey(key,release,time);
}
void Engine::reply(const Request &q, const Reply &r) {
    if (r.type==InputQuarantined && r.session==q.session && q.session==session_ &&
        r.noticeSchema==1 &&
        (r.noticeReason==1 || r.noticeReason==2)) {
        if (r.noticeReason==2) {
            if (!inputQuarantined_ || inputQuarantineSession_!=q.session) return;
            clearInputQuarantineStatus();
            if (modeReadbackEnabled() && q.type==Key &&
                q.payload==integers({27,0xff1b,0})) {
                modeKnown_=false;
                characterTypeKnown_=false;
                characterTypeFailed_=false;
                characterTypeQueryPending_=false;
                characterTypeQueryEpoch_=0;
                modeQueryDeferred_=false;
                characterTypeQueryDeferred_=false;
                recoveryModeReadbackPending_=true;
                recoveryKeyRebasePending_=true;
                retryRecoveryModeReadback();
            }
        } else {
            inputQuarantined_=true;
            inputQuarantineSession_=q.session;
            syncInputQuarantineStatus();
        }
        return;
    }
    // Keep the IPC reply arbitration order explicit. Each branch below is a
    // feature-local handler; only this dispatcher decides which transaction
    // owns a reply. Session/epoch/ticket checks stay inside the handler that
    // owns the corresponding request.
    if (q.type==QueryExplain) { explainReply(q,r); return; }
    if (q.type==QueryPrediction) { handlePredictionReply(q,r); return; }
    if (r.type==AudioChunk) { handleAudioChunkReply(q,r); return; }
    if (q.type==QueryCurrentSpan || q.type==QueryCurrentSpanCache) { handleCurrentSpanReply(q,r); return; }
    if (q.detailSettingsProbe) { handleDetailSettingsProbeReply(q,r); return; }
    if (q.detailSettingsQuery) { handleDetailSettingsQueryReply(q,r); return; }
    if (q.candidateKeyQuery) { handleCandidateKeyReply(q,r); return; }
    if (q.type==QueryDictionaryAvailability) { handleDictionaryAvailabilityReply(q,r); return; }
    if (q.type==EnsureDetail) { handleEnsureDetailReply(q,r); return; }
    if (q.type==GetDetail) { handleGetDetailReply(q,r); return; }
    if (q.type==QueryDictionaries) { handleQueryDictionariesReply(q,r); return; }
    if (q.type==SearchDictionary || q.type==QuerySpanLink) { handleSearchDictionaryReply(q,r); return; }
    handleInputReply(q,r);
}

void Engine::clearInputQuarantineStatus() {
    detachInputQuarantineStatus();
    inputQuarantined_=false;
    inputQuarantineSession_=0;
}

void Engine::detachInputQuarantineStatus() {
    if (quarantineAction_) {
        if (auto *ic=context_.get()) {
            ic->statusArea().removeAction(quarantineAction_.get());
            ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea);
        }
    }
}

void Engine::syncInputQuarantineStatus() {
    if (!inputQuarantined_ || !session_ || inputQuarantineSession_!=session_) return;
    auto *ic=context_.get();
    if (!ic || !active_ || !ic->hasFocus()) return;
    if (!quarantineAction_) {
        quarantineAction_=std::make_unique<fcitx::SimpleAction>();
        quarantineAction_->connect<fcitx::SimpleAction::Activated>(
            [](fcitx::InputContext *) {});
        quarantineAction_->registerAction("atokx3-input-quarantine",&instance_->userInterfaceManager());
    }
    quarantineAction_->setShortText("ATOK: 入力を保護中 — Escapeで手動復旧");
    quarantineAction_->setIcon("dialog-warning");
    ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,quarantineAction_.get());
    ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea);
}

} // namespace atok
