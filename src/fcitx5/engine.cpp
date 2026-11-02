#include "engine.h"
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
// Canonical exported electronic-dictionary identity: "electronic:" followed by
// one decimal slot digit (the worker currently assigns 0..9 from the
// dictionary path, never from a slot index).
bool canonicalElectronicDictionaryId(const std::string &id) {
    static const std::string prefix="electronic:";
    if(id.size()!=prefix.size()+1 || id.rfind(prefix,0)!=0) return false;
    const char digit=id.back();
    return digit>='0' && digit<='9';
}
// Verbatim internal-link target: 1..256 UTF-16 code units with no C0 ASCII,
// space, DEL, backslash, colon or slash. A trailing U+3000 is data, not
// padding, so nothing is trimmed or normalized.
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
        if(cp<0x20 || cp==0x7f || cp=='\\' || cp==':' || cp=='/') return false;
        units+=cp>=0x10000 ? 2u : 1u;
        if(units>256) return false;
    }
    return units>=1;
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
std::string snapshotPageKey(const SnapshotData &state) {
    std::string key=std::to_string(state.pageStart)+":"+std::to_string(state.total)+":"+
        std::to_string(state.candidates.size())+":";
    auto append=[&](const std::string &value) {
        key+=std::to_string(value.size()); key.push_back(':'); key+=value;
    };
    for(size_t i=0;i<state.candidates.size();++i) {
        append(state.candidates[i].utf8);
        if(i<state.comments.size()) append(state.comments[i].utf8); else append({});
    }
    return key;
}
bool coherentDetailCandidate(const SnapshotData &state, bool hiddenEnd) {
    if (!state.focused || !state.ordinal || state.ordinal>state.total || state.ordinal>65535 ||
        state.candidates.empty() || state.candidates.size()>9 || state.pageOrdinal<1 ||
        state.pageOrdinal>state.candidates.size() || state.pageStart+state.pageOrdinal!=state.ordinal ||
        state.pageStart+state.candidates.size()>state.total) return false;
    return state.visible || (hiddenEnd && !state.preedit.utf8.empty());
}
bool coherentCurrentSpan(const SnapshotData &state) {
    if (!state.focused || state.visible || state.total || state.ordinal || state.pageOrdinal || state.pageStart ||
        !state.candidates.empty() || state.preedit.utf8.empty() || state.feedback.size()+1!=state.preedit.offsets.size()) return false;
    return std::all_of(state.feedback.begin(),state.feedback.end(),[](uint32_t value){ return value==1; });
}
// The correction chips measured on 2026-10-27/28 accompany a preedit whose
// feedback is a leading reverse run followed by underlined text (for example
// 111222... or 112222...). Do not treat arbitrary mixtures/decorations as a
// correction query opportunity. Ordinary abbreviation prediction keeps its
// original all-underline gate below.
bool measuredCorrectionFeedback(const std::vector<uint32_t> &feedback) {
    if (feedback.size()<2 || feedback.front()!=1) return false;
    size_t i=0;
    while (i<feedback.size() && feedback[i]==1) ++i;
    if (i==feedback.size()) return false;
    for (;i<feedback.size();++i) if (feedback[i]!=2) return false;
    return true;
}
bool sameDisplayedDetailIdentity(const SnapshotData &shown, const SnapshotData &heartbeat, bool currentSpan) {
    // Hidden heartbeat STATE snapshots may repeat the conversion behind an
    // explicitly requested detail window. The caller permits retention only
    // when both the displayed snapshot and heartbeat are hidden.
    const bool sameCommon=shown.focused && heartbeat.focused && shown.visible==heartbeat.visible &&
        shown.preedit.utf8==heartbeat.preedit.utf8 && shown.cursor==heartbeat.cursor &&
        shown.feedback==heartbeat.feedback && shown.detailFlags==heartbeat.detailFlags;
    const bool sameCandidate=sameCommon && coherentDetailCandidate(shown,true) &&
        coherentDetailCandidate(heartbeat,true) && shown.ordinal==heartbeat.ordinal &&
        snapshotPageKey(shown)==snapshotPageKey(heartbeat);
    const bool sameSpan=sameCommon && coherentCurrentSpan(shown) && coherentCurrentSpan(heartbeat);
    return currentSpan ? sameSpan : sameCandidate;
}
bool sameSnapshotIdentity(const SnapshotData &a,const SnapshotData &b) {
    if(a.focused!=b.focused || a.visible!=b.visible || a.total!=b.total || a.ordinal!=b.ordinal ||
       a.pageOrdinal!=b.pageOrdinal || a.pageStart!=b.pageStart || a.cursor!=b.cursor ||
       a.preedit.utf8!=b.preedit.utf8 || a.feedback!=b.feedback || a.detailFlags!=b.detailFlags ||
       a.candidates.size()!=b.candidates.size() || a.comments.size()!=b.comments.size()) return false;
    for(size_t i=0;i<a.candidates.size();++i) if(a.candidates[i].utf8!=b.candidates[i].utf8) return false;
    for(size_t i=0;i<a.comments.size();++i) if(a.comments[i].utf8!=b.comments[i].utf8) return false;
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
bool decodeInputMode(const Bytes &b, int &mode) {
    if (b.size()<12) return false;
    const auto ni=u32(b.data()+4), ns=u32(b.data()+8);
    if (ni!=7 || ns!=3 || b.size()<12+size_t(ni)*4) return false;
    uint32_t ints[7]; for (uint32_t i=0;i<7;++i) ints[i]=u32(b.data()+12+4*i);
    std::vector<std::vector<uint16_t>> storage; std::vector<aux_value> values; size_t off=12+size_t(ni)*4;
    for (uint32_t i=0;i<ns;++i) {
        if (off+4>b.size()) return false;
        auto n=u32(b.data()+off); off+=4;
        if (n>32768 || uint64_t(n)*2>b.size()-off) return false;
        storage.emplace_back(); storage.back().reserve(n);
        for (uint32_t j=0;j<n;++j) { storage.back().push_back(uint16_t(b[off])<<8|b[off+1]); off+=2; }
        values.push_back({n,storage.back().data()});
    }
    return off==b.size() && kana_mode_from_reply(ints,ni,values.data(),ns,1,&mode)==0;
}
Bytes modeQueryPayload() {
    Bytes b=integers({4,5,2,5,2,0x04200003,1,1});
    auto append=[&b](std::initializer_list<uint16_t> s) { put(b,s.size()); for (auto c:s) { b.push_back(c>>8); b.push_back(c); } };
    append({0x5165,0x529b,0x30fb,0x5909,0x63db}); append({0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9});
    return b;
}
Bytes characterTypeQueryPayload() {
    Bytes b=integers({4,5,2,5,2,0x04200003,1,1});
    auto append=[&b](std::initializer_list<uint16_t> s) { put(b,s.size()); for (auto c:s) { b.push_back(c>>8); b.push_back(c); } };
    append({0x5165,0x529b,0x30fb,0x5909,0x63db}); append({0x5165,0x529b,0x6587,0x5b57,0x7a2e});
    return b;
}
bool decodeCharacterType(const Bytes &b,uint32_t token,bool &alphabet) {
    if (b.size()<40 || u32(b.data())!=4 || u32(b.data()+4)!=7 || u32(b.data()+8)!=3) return false;
    const uint32_t expected[]={7,3,0x04300003,token,1,0,1};
    for (size_t i=0;i<7;++i) if (u32(b.data()+12+i*4)!=expected[i]) return false;
    size_t off=40;
    std::vector<std::vector<uint16_t>> strings;
    for (int i=0;i<3;++i) {
        if (off+4>b.size()) return false;
        uint32_t n=u32(b.data()+off); off+=4;
        if (n>32768 || uint64_t(n)*2>b.size()-off) return false;
        strings.emplace_back(); strings.back().reserve(n);
        for (uint32_t j=0;j<n;++j) { strings.back().push_back(uint16_t(b[off])<<8|b[off+1]); off+=2; }
    }
    const std::vector<uint16_t> section={0x5165,0x529b,0x30fb,0x5909,0x63db};
    const std::vector<uint16_t> key={0x5165,0x529b,0x6587,0x5b57,0x7a2e};
    if (off!=b.size() || strings[0]!=section || strings[1]!=key) return false;
    const auto &v=strings[2];
    const std::vector<uint16_t> wa={0x5168,0x89d2,0x82f1,0x6570}, ha={0x534a,0x89d2,0x82f1,0x6570};
    const std::vector<uint16_t> hi={0x3072,0x3089,0x304c,0x306a}, wk={0x5168,0x89d2,0x30ab,0x30bf,0x30ab,0x30ca}, hk={0x534a,0x89d2,0x30ab,0x30bf,0x30ab,0x30ca};
    if (v==wa || v==ha) { alphabet=true; return true; }
    if (v==hi || v==wk || v==hk) { alphabet=false; return true; }
    return false;
}
void appendAuxText(Bytes &b,std::initializer_list<uint16_t> text) {
    put(b,text.size());
    for (auto c:text) { b.push_back(c>>8); b.push_back(c); }
}
Bytes detailSettingsQueryPayload() {
    // Get the two PropertyAux radio fields together. Token 1 is nonzero and
    // outside the reserved token range used by the dictionary-set overlay.
    Bytes b=integers({4,5,3,5,3,0x04200003,1,2});
    appendAuxText(b,{0x5165,0x529b,0x30fb,0x5909,0x63db});
    appendAuxText(b,{0x540c,0x97f3,0x8a9e,0x7528,0x4f8b,0x306e,0x8868,0x793a});
    appendAuxText(b,{0x540c,0x97f3,0x8a9e,0x7528,0x4f8b,0x306e,0x9045,0x5ef6,0x8868,0x793a});
    return b;
}
bool parseDetailSettingsReply(const Bytes &b,int &mode) {
    // Return false for every acquisition/shape/label failure. The getter
    // returns requested keys in its envelope; an absent stored value is an
    // empty label and uses the schema default "する".
    if (b.size()<12 || u32(b.data())!=4) return false;
    const uint32_t ni=u32(b.data()+4), ns=u32(b.data()+8);
    if (ni!=7 || ns!=5 || uint64_t(ni)*4>b.size()-12) return false;
    const uint32_t rows=2;
    uint32_t ints[7]{};
    size_t off=12;
    for(uint32_t i=0;i<ni;++i) { ints[i]=u32(b.data()+off); off+=4; }
    if(ints[0]!=ni || ints[1]!=ns || ints[2]!=0x04300003 || ints[3]!=1 ||
       ints[4]!=1 || ints[5]!=0 || ints[6]!=rows) return false;
    auto readText=[&](std::u16string &out)->bool {
        if(off+4>b.size()) return false;
        uint32_t n=u32(b.data()+off); off+=4;
        if(n>32768 || uint64_t(n)*2>b.size()-off) return false;
        bool high=false;
        out.clear(); out.reserve(n);
        for(uint32_t i=0;i<n;++i) {
            uint16_t c=uint16_t(b[off])<<8|b[off+1]; off+=2;
            if(!c || (c>=0xdc00 && c<=0xdfff && !high) || (high && (c<0xdc00 || c>0xdfff))) return false;
            high=c>=0xd800 && c<=0xdbff;
            out.push_back(char16_t(c));
        }
        return !high;
    };
    std::u16string section;
    if(!readText(section) || section!=u"入力・変換") return false;
    bool displaySeen=false,delaySeen=false;
    std::u16string display,delay;
    for(uint32_t i=0;i<rows;++i) {
        std::u16string key,value;
        if(!readText(key) || !readText(value)) return false;
        if(key==u"同音語用例の表示") {
            if(displaySeen) return false;
            displaySeen=true; display=std::move(value);
        } else if(key==u"同音語用例の遅延表示") {
            if(delaySeen) return false;
            delaySeen=true; delay=std::move(value);
        } else return false;
    }
    if(off!=b.size()) return false;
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
using LookupCallback = std::function<void(uint32_t, uint32_t)>;
class LookupWord : public fcitx::CandidateWord {
public:
    LookupWord(const std::string &text, const std::string &comment, const std::string &customLabel,
               uint32_t ordinal, LookupCallback callback,
               fcitx::TrackableObjectReference<fcitx::InputContext> context)
        : CandidateWord(fcitx::Text(text)), ordinal_(ordinal), callback_(std::move(callback)), context_(context) {
        if (!comment.empty()) setComment(fcitx::Text(comment));
        if (!customLabel.empty()) setCustomLabel(fcitx::Text(customLabel));
    }
    void select(fcitx::InputContext *ic) const override {
        if (ic && context_.get()==ic) callback_(1, ordinal_);
    }
private:
    uint32_t ordinal_;
    LookupCallback callback_;
    fcitx::TrackableObjectReference<fcitx::InputContext> context_;
};
// Only the LE's current page is cached. Never locally paginate or commit it.
class LookupList : public fcitx::CandidateList, public fcitx::PageableCandidateList {
public:
    LookupList(const SnapshotData &state, LookupCallback callback,
               fcitx::TrackableObjectReference<fcitx::InputContext> context,
               bool homonymMarkersEnabled=true, bool prediction=false)
        : cursor_(prediction && state.pageOrdinal==0 ? -1 : int(state.pageOrdinal)-1), previous_(state.pageStart>0),
          next_(state.pageStart+state.candidates.size()<state.total), noLabels_(prediction), callback_(std::move(callback)) {
        setPageable(this);
        for (size_t i=0; i<state.candidates.size(); ++i) {
            if (prediction) labels_.emplace_back(fcitx::Text(std::string{}));
            else labels_.emplace_back(std::to_string(i+1));
            std::string comment=state.comments[i].utf8;
            const uint32_t flags = (i<state.detailFlags.size()) ? state.detailFlags[i] : 0u;
            const bool showHomonym = homonymMarkersEnabled && (flags & 1u);
            const bool showDictionary = (flags & 2u) != 0u;
            if (showHomonym || showDictionary) {
                if (!comment.empty()) comment.push_back(' ');
                if (showHomonym) comment += "▶";
                if (showDictionary) comment += "＞";
            }
            const std::string customLabel = prediction ? std::string{} : std::to_string(i+1) + ". ";
            words_.push_back(std::make_unique<LookupWord>(state.candidates[i].utf8,comment,customLabel,
                state.pageStart+i+1, callback_, context));
        }
    }
    const fcitx::Text &label(int i) const override { return noLabels_ ? emptyLabel_ : labels_.at(i); }
    const fcitx::CandidateWord &candidate(int i) const override { return *words_.at(i); }
    int size() const override { return words_.size(); }
    int cursorIndex() const override { return cursor_; }
    fcitx::CandidateLayoutHint layoutHint() const override { return fcitx::CandidateLayoutHint::Vertical; }
    bool hasPrev() const override { return previous_; }
    bool hasNext() const override { return next_; }
    void prev() override { if (previous_) callback_(7, 0); }
    void next() override { if (next_) callback_(6, 0); }
    bool usedNextBefore() const override { return previous_; }
private:
    int cursor_;
    bool previous_, next_;
    bool noLabels_;
    fcitx::Text emptyLabel_;
    LookupCallback callback_;
    std::vector<fcitx::Text> labels_;
    std::vector<std::unique_ptr<LookupWord>> words_;
};
}
const char *Engine::detailReasonName(DetailReason reason) {
    switch (reason) {
    case DetailReason::HelperStarted: return "helper_started";
    case DetailReason::HelperUnavailable: return "helper_unavailable";
    case DetailReason::FeatureOff: return "feature_off";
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
    }
    return "unknown";
}
Engine::Engine(fcitx::Instance *instance)
    : instance_(instance), client_(instance->eventLoop(),
        [this](const Request &q, const Reply &r) { reply(q, r); },
        [this](const std::string &reason) { failure(reason); }) {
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
    });
    client_.setLocalDrainHook([this] { retryPredictionLookup(); });
    if (const char *helper=std::getenv("ATOK_FCITX_DETAIL_HELPER"); helper && *helper) {
        // This selects the executable only. The ATOK property readback below
        // remains authoritative and can disable the detail feature.
        detailEnvExplicit_=true;
        detailHelperPath_=helper;
    }
    detailSettingsAvailable_=detailEnvExplicit_ || access(ATOK_DEFAULT_DETAIL_VIEWER,X_OK)==0;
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
            if (detailDisplayed_ && ic==context_.get()) traceCursor("cursor_changed",ic);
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
                const bool readbackPending=modeQueryPending_ || detailSettingsPending_ ||
                    (modeReadbackEnabled() && !modeKnown_) || (auxService_ && auxService_->savePending());
                // Preserve the frontend's normal dispatch when there is no
                // preceding input whose completion could change composition.
                if (!compositionActive_ && !client_.busy() && keys_.empty() &&
                    startupKeys_.empty() && deferredKeys_.empty() && !readbackPending && !resetChecking_ &&
                    !conversionBarrierPending_) return;
                if (conversionBarrierPending_) {
                    routeQueuedFrontendKey(key);
                    return;
                }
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
void Engine::routeConversionTrigger(fcitx::KeyEvent &event,bool barrierReserved,
                                   uint64_t capturedFocusGeneration) {
    auto *ic=event.inputContext();
    if (!ic || !active_ || !session_ || ic!=context_.get() || !ic->hasFocus() || failed_)
        return;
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
        if (release) {
            // The release belongs to the original focused context even if the
            // preceding trigger caused Fcitx to deactivate this Engine.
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
        if (compositionActive_) {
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
        // Empty state: replay through Fcitx's normal key pipeline so its current
        // Henkan/Muhenkan global assignments (including user overrides) remain authoritative.
        struct ReplayGuard {
            bool &flag;
            uint64_t &token;
            std::optional<Request> &request;
            ReplayGuard(bool &f,uint64_t &t,std::optional<Request> &r,uint64_t value)
                : flag(f),token(t),request(r) { flag=true; token=value; request.reset(); }
            ~ReplayGuard() { flag=false; token=0; }
        } guard(replayingConversionTrigger_,conversionReplayToken_,conversionReplayRequest_,token);
        fcitx::KeyEvent replay(target,raw,release,time);
        const bool accepted=target->keyEvent(replay);
        if (conversionReplayRequest_) return std::move(conversionReplayRequest_);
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
        }
        if (conversionBarrierPending_) --conversionBarrierPending_;
        return;
    }
    event.filterAndAccept();
}
void Engine::routeQueuedFrontendKey(fcitx::KeyEvent &event,bool barrierReserved,
                                   uint64_t capturedFocusGeneration) {
    auto *ic=event.inputContext();
    if (!ic || ic!=context_.get() || !ic->hasFocus()) return;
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
void Engine::dispatchDeferredKey(const DeferredKey &key) {
    auto *ic=context_.get();
    if (!ic || key.epoch!=epoch_ || !active_ || !ic->hasFocus()) return;
    if (key.conversionTrigger) {
        fcitx::KeyEvent trigger(ic,key.raw,key.release,key.time);
        routeConversionTrigger(trigger,true,key.focusGeneration);
    } else if (key.frontendReplay) {
        fcitx::KeyEvent replay(ic,key.raw,key.release,key.time);
        routeQueuedFrontendKey(replay,true,key.focusGeneration);
    } else submitKey(key);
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
        [this](bool ok) {
            traceSettings("save_callback", ok ? "ok" : "save_failed", 0);
            if (!ok) { client_.abort("PropertyAux save/finish failed; input mode is unknown"); return; }
            // The previous presentation and all of its scheduled/queued reads
            // belong to the pre-save settings. The settings refresh below
            // closes them before its probe/GetProperty transactions can run.
            modeKnown_=false; modeReplySeen_=false; queriedMode_=-1;
            characterTypeKnown_=false; characterTypeQueryPending_=false; characterTypeFailed_=false;
            if (active_ && !resetChecking_) {
                Request q{AuxGet,session_,modeQueryPayload(),epoch_}; q.inputModeQuery=true;
                modeQueryPending_=client_.enqueue(std::move(q));
                if (!modeQueryPending_) client_.abort("could not queue post-save input mode readback");
            }
            clearPrediction(); refreshDetailSettings();
        }, allowNativeSave, allowDicut, installed);
    if (!service->start(path)) return false;
    auxService_=std::move(service);
    return true;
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
    clearDetailFetch(); detailBridge_.reset(); workerExitTimer_.reset(); workerReadyTimer_.reset(); if (auxService_) auxService_->close(); candidateLifetime_.reset(); client_.close(); if (nativeWorker_) nativeWorker_->stop();
}
void Engine::setConfig(const fcitx::RawConfig &raw) {
    if (client_.busy() || resetChecking_ || compositionActive_) {
        FCITX_WARN() << "ATOK connector layout change rejected: finish input and wait until idle"; return;
    }
    ConnectorConfig next=config_; next.load(raw);
    auto layout=std::make_unique<KanaLayout>(); std::string error;
    if (!layout->loadFile(*next.kanaKeymap,error)) {
        FCITX_ERROR() << "ATOK connector configuration rejected: " << error; return;
    }
    if (!fcitx::safeSaveAsIni(next,"conf/atokx3.conf")) {
        FCITX_ERROR() << "ATOK connector configuration could not be saved"; return;
    }
    config_=next; kanaLayout_=std::move(layout); layoutConfigValid_=true;
    kanaMode_=config_.kanaMode.value();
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
    layoutConfigValid_=layout->loadFile(*next.kanaKeymap,error);
    kanaMode_=config_.kanaMode.value();
    if (layoutConfigValid_) kanaLayout_=std::move(layout);
    else FCITX_ERROR() << "ATOK connector custom keymap unavailable: " << error;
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
    detailSelectionPending_=false;
    detailSelectionFamily_=0;
    detailSelectionDictionaryId_.clear();
    detailSelectionSnapshot_=SnapshotData{};
    detailSelectionSnapshotValid_=false;
}
void Engine::requestDetailSelection(uint32_t family,const std::string &targetDictionaryId,
                                    const SnapshotData &expectedSnapshot) {
    detailSelectionPending_=true;
    detailSelectionFamily_=(family==1 || family==2) ? family : 0;
    detailSelectionDictionaryId_=targetDictionaryId;
    detailSelectionSnapshot_=expectedSnapshot;
    detailSelectionSnapshotValid_=true;
}
void Engine::applyDetailSelection() {
    if(!detailSelectionPending_) return;
    if(!detailDisplayed_ || !detailBridge_ || !detailBridge_->enabled()) return;
    if(!detailSelectionSnapshotValid_ || !detailDisplaySnapshotValid_ ||
       !sameSnapshotIdentity(detailDisplaySnapshot_,detailSelectionSnapshot_)) {
        // A display for another candidate/snapshot is not the one the user
        // asked to select; never apply a stale notification later.
        clearDetailSelection();
        return;
    }
    const auto selected=std::find(detailDisplayDictionaryIds_.begin(),detailDisplayDictionaryIds_.end(),
                                  detailSelectionDictionaryId_);
    const auto targetDictionaryId=selected!=detailDisplayDictionaryIds_.end()
        ? detailSelectionDictionaryId_ : std::string{};
    detailBridge_->selectDetail(session_,detailContextGeneration_,detailDisplayGeneration_,
        detailDisplayOrdinal_,detailDisplayDictionary_,detailDisplayCurrentSpan_,
        detailSelectionFamily_,targetDictionaryId);
    clearDetailSelection();
}
void Engine::clearDetailFetch() {
    clearDetailSelection();
    detailTicket_=0; detailExpectedOrdinal_=0; detailReplySeen_=false; pendingDetail_=DetailData{};
    detailExpectedPageKey_.clear(); detailExpectedPreedit_.clear();
    pendingDictionaries_=DictionariesData{}; dictionaryReplySeen_=false; dictionaryQueryActive_=false;
    dictionaryRequestId_=0;
    pendingAudio_.clear(); pendingAudioFailed_=false; pendingAudioRequestId_=0;
    detailCurrentSpanPending_=false; detailSpanSnapshotSeen_=false; detailSpanReplySeen_=false; detailSpanExpectedPreedit_.clear();
    // Any accepted input/lookup/hide/focus boundary abandons an in-flight
    // traversal too. Its late reply must never resurrect or replace content.
    clearDictionarySearch();
    detailEnsuring_=false; detailEnsureSnapshotSeen_=false;
    latestSnapshotValid_=false;
    detailQueryPending_=false; detailImmediateRequested_=false; detailQueryRetries_=0;
    if (detailQueryTimer_) detailQueryTimer_->setEnabled(false);
}
void Engine::stopDetailAudio() {
    if (detailBridge_ && detailBridge_->enabled() && detailDisplayed_)
        detailBridge_->stopAudio(session_,detailContextGeneration_,detailDisplayGeneration_,
                                 detailDisplayOrdinal_,detailDisplayDictionary_,detailDisplayCurrentSpan_);
}
void Engine::hideDetail(DetailReason reason) {
    // A real close boundary advances the helper generation even when nothing
    // was displayed, so a late display from the previous lifetime can never
    // resurrect the window.  No frame is sent unless a body is visible.
    const bool sent=detailDisplayed_ && detailBridge_ && detailBridge_->enabled();
    preferredElectronicDictionary_.clear();
    stopDetailAudio();
    ++compositionGeneration_;
    if (sent) detailBridge_->hide(session_,detailContextGeneration_,compositionGeneration_,detailDisplayCurrentSpan_);
    traceDetail("hide",reason,-1,0,detailDisplayOrdinal_,compositionGeneration_,0);
    clearDetailFetch();
    ++dictionaryAvailabilitySerial_; if (!dictionaryAvailabilitySerial_) ++dictionaryAvailabilitySerial_;
    dictionaryAvailabilityPending_=false;
    dictionaryAvailabilityPendingPage_.clear();
    dictionaryAvailabilityPendingInputGeneration_=0;
    dictionaryAvailabilityPendingEpoch_=0;
    dictionaryAvailabilityPendingSession_=0;
    dictionaryAvailabilityPendingOrdinal_=0;
    dictionaryAvailabilityLastPage_.clear();
    detailEnsureSent_=false;
    detailDisplayed_=false; detailDisplaySnapshot_=SnapshotData{}; detailDisplaySnapshotValid_=false;
    detailDisplayGeneration_=0; detailDisplayOrdinal_=0; detailDisplayDictionary_="homonym"; detailDisplayCurrentSpan_=false;
    detailDisplayDictionaryIds_.clear();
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
    state.detailDisplayed = detailDisplayed_ && detailBridge_ && detailBridge_->enabled();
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
        if (detailDisplayed_ && detailBridge_->enabled()) {
            ++compositionGeneration_;
            detailBridge_->hide(session_,detailContextGeneration_,compositionGeneration_,detailDisplayCurrentSpan_);
        }
        // Protocol/side-effect faults keep the existing fail-closed policy:
        // stop the optional helper and continue normal input without detail.
        detailBridge_->disable();
    }
    clearDetailFetch();
    detailEnsureSent_=false;
    detailDisplayed_=false; detailDisplaySnapshot_=SnapshotData{}; detailDisplaySnapshotValid_=false;
    detailDisplayGeneration_=0; detailDisplayOrdinal_=0; detailDisplayDictionary_="homonym"; detailDisplayCurrentSpan_=false;
    detailDisplayDictionaryIds_.clear();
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
        (unsigned long long)detailContextGeneration_,detailDisplayed_ ? 1 : 0,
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
            classified,relative?1:0,scale,ic->hasFocus()?1:0,detailDisplayed_?1:0,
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
        session_,ic->hasFocus()?1:0,detailDisplayed_?1:0,latestSnapshotValid_?1:0,
        latestSnapshotValid_&&latestSnapshot_.visible?1:0,(unsigned long long)now);
    std::fflush(stderr);
}
void Engine::traceSettings(const char *event, const char *reason, uint32_t request) {
    if (!traceDetail_) return;
    const bool detailReady = detailMode_==DetailMode::Manual || detailMode_==DetailMode::Automatic ||
        detailMode_==DetailMode::Disabled;
    const bool focus = context_.get() && context_.get()->hasFocus();
    std::fprintf(stderr,
        "ATOK detail component=settings event=%s reason=%s session=%u request=%u "
        "generation=%llu epoch=%llu active=%d focus=%d busy=%d created=%d failed=%d "
        "reset_pending=%d composition_active=%d mode_pending=%d settings_pending=%d "
        "settings_attempted=%d detail_ready=%d helper_available=%d deferred_keys=%zu\n",
        event ? event : "unknown", reason ? reason : "unknown", session_, request,
        (unsigned long long)detailSettingsGeneration_, (unsigned long long)epoch_,
        active_ ? 1 : 0, focus ? 1 : 0, client_.busy() ? 1 : 0, created_ ? 1 : 0,
        failed_ ? 1 : 0, resetChecking_ ? 1 : 0, compositionActive_ ? 1 : 0,
        modeQueryPending_ ? 1 : 0, detailSettingsPending_ ? 1 : 0,
        detailSettingsAttempted_ ? 1 : 0, detailReady ? 1 : 0,
        detailSettingsAvailable_ ? 1 : 0, deferredKeys_.size());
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
    if (detailMode_!=DetailMode::Automatic && detailMode_!=DetailMode::Manual) {
        if (detailBridge_) {
            // Send the last hide before closing the helper's stdin.  The
            // bridge performs a non-blocking fd close and a bounded detached
            // reap, so disabling the option never blocks the Fcitx loop.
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
    auto bridge=std::make_unique<DetailBridge>(instance_->eventLoop());
    const auto &path=detailEnvExplicit_ ? detailHelperPath_ : std::string(ATOK_DEFAULT_DETAIL_VIEWER);
    if (!bridge->start(path)) {
        // A missing, unsafe or otherwise unstartable helper disables only the
        // optional detail window; normal input remains untouched.
        traceDetail("helper",DetailReason::HelperUnavailable);
        FCITX_WARN() << "ATOK installed detail viewer unavailable or unsafe; detail view disabled";
        return false;
    }
    detailBridge_=std::move(bridge);
    detailBridge_->setNavigationHandler([this](const DetailNavigationAction &action){ navigationAction(action); });
    traceDetail("helper",DetailReason::HelperStarted);
    return true;
}
void Engine::refreshDetailSettings() {
    traceSettings("refresh", "none", 0);
    hideDetail(DetailReason::SettingsChanged);
    ++detailSettingsGeneration_;
    if (!detailSettingsGeneration_) ++detailSettingsGeneration_;
    detailMode_=DetailMode::Unknown;
    detailSettingsPending_=false; detailSettingsAttempted_=false;
    detailSettingsProbeSeen_=false; detailSettingsProbeIdle_=false;
    detailSettingsProbeError_=false; detailSettingsQueryError_=false;
    detailSettingsReplySeen_=false; detailSettingsReplyBytes_.clear();
    detailSettingsQuerySnapshotSeen_=false; detailSettingsQuerySnapshotIdle_=false;
    if (!detailSettingsAvailable_) {
        // A build without the optional viewer has no detail feature to gate;
        // avoid delaying ordinary input for settings that cannot be used.
        detailSettingsAttempted_=true;
        detailMode_=DetailMode::Failed;
        syncDetailFeature();
        return;
    }
    syncDetailFeature();
    queueDetailSettingsProbe();
}
void Engine::queueDetailSettingsProbe() {
    if (detailSettingsAttempted_ || detailSettingsPending_ ||
        detailMode_==DetailMode::Automatic || detailMode_==DetailMode::Manual ||
        detailMode_==DetailMode::Disabled || detailMode_==DetailMode::Failed ||
        !active_ || resetChecking_ || !session_ || !client_.alive() ||
        !context_.get() || !context_.get()->hasFocus()) return;
    detailSettingsPending_=true;
    detailSettingsProbeSeen_=false; detailSettingsProbeIdle_=false; detailSettingsProbeError_=false;
    Request probe{State,session_,{},epoch_};
    probe.detailSettingsProbe=true;
    probe.detailSettingsGeneration=detailSettingsGeneration_;
    const bool probeQueued=client_.enqueue(std::move(probe));
    if (probeQueued) {
        traceSettings("probe_queued", "ok", 0);
    } else {
        completeDetailReadback(false);
        traceSettings("probe_queued", "enqueue_failed", 0);
    }
}
void Engine::completeDetailReadback(bool valid, const char *queryDoneReason, uint32_t request) {
    detailSettingsPending_=false;
    detailSettingsAttempted_=true;
    const DetailMode previousMode=detailMode_;
    if (valid) {
        int mode=-1;
        if (!parseDetailSettingsReply(detailSettingsReplyBytes_,mode)) {
            valid=false;
            if (queryDoneReason && std::string_view(queryDoneReason)=="ok")
                queryDoneReason="invalid_reply";
        } else {
            detailMode_=mode==0 ? DetailMode::Disabled : mode==1 ? DetailMode::Manual : DetailMode::Automatic;
        }
    }
    if (!valid) detailMode_=DetailMode::Failed;
    detailSettingsReplySeen_=false; detailSettingsReplyBytes_.clear();
    detailSettingsProbeSeen_=false; detailSettingsProbeIdle_=false; detailSettingsProbeError_=false;
    detailSettingsQueryError_=false; detailSettingsQuerySnapshotSeen_=false; detailSettingsQuerySnapshotIdle_=false;
    syncDetailFeature();
    // A confirmed mode change can alter candidate annotations. Refresh the
    // already visible candidate list without waiting for another snapshot,
    // but only under the same focus/state guards as ordinary snapshot handling.
    if (previousMode!=detailMode_ && latestSnapshotValid_ && latestSnapshot_.visible &&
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
    if (modeQueryPending_ || characterTypeQueryPending_ || characterTypeFailed_ || detailSettingsPending_ || resetChecking_ ||
        (auxService_ && auxService_->savePending())) return;
    auto deferred=std::move(deferredKeys_); deferredKeys_.clear();
    for (const auto &key:deferred) {
        if (!client_.alive()) break;
        dispatchDeferredKey(key);
    }
}
void Engine::scheduleDetailRetry() {
    if (detailQueryPending_) return;
    if (detailMode_==DetailMode::Manual && !detailDisplayed_ && !detailImmediateRequested_) return;
    detailQueryPending_=true;
    detailPendingEpoch_=epoch_;
    detailPendingSession_=session_;
    detailPendingOrdinal_=latestSnapshot_.ordinal;
    detailPendingGeneration_=compositionGeneration_;
    detailQueryRetries_=0;
    // Recreate a completed one-shot source instead of relying on re-enabling
    // it while it is being removed from the event loop.
    detailQueryTimer_.reset();
    const auto delay=(detailDisplayed_ || detailImmediateRequested_) ? 0 : kNativeSelectionDelayUsec;
    detailQueryTimer_=instance_->eventLoop().addTimeEvent(CLOCK_MONOTONIC,
        fcitx::now(CLOCK_MONOTONIC)+delay,1,[this](fcitx::EventSourceTime *event,uint64_t) {
            if (!detailQueryPending_) return false;
            if (epoch_!=detailPendingEpoch_ || session_!=detailPendingSession_ ||
                !detailBridge_ || !detailBridge_->enabled() || !active_ || resetChecking_ || !created_ ||
                !latestSnapshotValid_ || !coherentDetailCandidate(latestSnapshot_,detailImmediateRequested_) ||
                latestSnapshot_.ordinal!=detailPendingOrdinal_ ||
                compositionGeneration_!=detailPendingGeneration_ ||
                !context_.get() || !context_.get()->hasFocus()) {
                detailQueryPending_=false; detailImmediateRequested_=false; detailQueryRetries_=0; return false;
            }
            if (client_.busy()) {
                // Local pass-through work may remain queued behind the press,
                // or a still in-flight ensure waits for the worker.  Retry
                // without restarting the quiet interval; any newly accepted
                // key/lookup cancels this reservation.
                if (++detailQueryRetries_>512) {
                    detailQueryPending_=false; detailImmediateRequested_=false; detailQueryRetries_=0; return false;
                }
                event->setTime(fcitx::now(CLOCK_MONOTONIC)+1000); event->setOneShot(); return true;
            }
            // The LE-side ensure waits for the quiet reservation and must be
            // armed before the read-only query is issued.
            if (!detailEnsureSent_) issueDetailEnsure();
            if (!detailEnsureSent_) {
                if (++detailQueryRetries_>512) {
                    detailQueryPending_=false; detailImmediateRequested_=false; detailQueryRetries_=0; return false;
                }
                event->setTime(fcitx::now(CLOCK_MONOTONIC)+1000); event->setOneShot(); return true;
            }
            detailQueryPending_=false; detailQueryRetries_=0;
            issueDetailQuery();
            return false;
        });
}
void Engine::issueDetailRequest() {
    // First automatic display in a composition (or after a real close/session
    // boundary) needs the LE-side ensure.  Later candidate changes within the
    // same composition read the read-only cache directly.
    if (!detailEnsureSent_) {
        if (!detailEnsuring_) issueDetailEnsure(); // May wait for a drained passthrough.
        return;
    }
    issueDetailQuery();
}
void Engine::issueDetailEnsure() {
    if (!detailBridge_ || !detailBridge_->enabled() || !client_.alive() || client_.busy() ||
        !active_ || resetChecking_ || !created_ || !session_ || !latestSnapshotValid_ ||
        !coherentDetailCandidate(latestSnapshot_,detailImmediateRequested_) ||
        !context_.get() || !context_.get()->hasFocus()) return;
    const auto ticket=++compositionGeneration_;
    detailTicket_=ticket; detailExpectedOrdinal_=latestSnapshot_.ordinal; detailContextGeneration_=epoch_;
    detailExpectedPageKey_=snapshotPageKey(latestSnapshot_);
    detailExpectedPreedit_=latestSnapshot_.preedit.utf8;
    // Keep an already armed quiet reservation aligned with the ensure ticket.
    detailPendingGeneration_=compositionGeneration_;
    detailEnsuring_=true; detailEnsureSnapshotSeen_=false; detailReplySeen_=false; pendingDetail_=DetailData{};
    Request ensure{EnsureDetail,session_,integers({1,detailExpectedOrdinal_}),epoch_}; ensure.auxTag=ticket;
    if (!client_.enqueue(std::move(ensure))) {
        detailTicket_=0; detailEnsuring_=false;
        traceDetail("ensure",DetailReason::QueryQueueFailed,-1,0,detailExpectedOrdinal_,ticket,0);
        return;
    }
    traceDetail("ensure",DetailReason::EnsureIssued,-1,0,detailExpectedOrdinal_,ticket,ticket);
}
void Engine::issueDetailQuery() {
    if (!detailBridge_ || !detailBridge_->enabled() || !client_.alive() || client_.busy() ||
        !active_ || resetChecking_ || !created_ || !session_ || !latestSnapshotValid_ ||
        !coherentDetailCandidate(latestSnapshot_,detailImmediateRequested_) ||
        !context_.get() || !context_.get()->hasFocus()) return;
    const auto ticket=++compositionGeneration_;
    detailTicket_=ticket; detailExpectedOrdinal_=latestSnapshot_.ordinal; detailContextGeneration_=epoch_;
    detailExpectedPageKey_=snapshotPageKey(latestSnapshot_);
    detailExpectedPreedit_=latestSnapshot_.preedit.utf8;
    detailEnsuring_=false; detailReplySeen_=false; pendingDetail_=DetailData{};
    Request detail{GetDetail,session_,integers({2}),epoch_}; detail.auxTag=ticket;
    if (!client_.enqueue(std::move(detail))) {
        detailTicket_=0;
        traceDetail("query",DetailReason::QueryQueueFailed,-1,0,detailExpectedOrdinal_,ticket,0);
        return;
    }
    traceDetail("query",DetailReason::QueryIssued,-1,0,detailExpectedOrdinal_,ticket,ticket);
}
void Engine::requestDictionaryAvailability() {
    // Metadata refresh is part of the optional detail feature. Keep the normal
    // query available whenever the viewer bridge is usable, and also allow the
    // confirmed-disabled case to refresh stale worker availability without
    // reviving the window. Unknown/Failed/unavailable configurations do not
    // gain an extra query path.
    const bool viewerAvailable = detailBridge_ && detailBridge_->enabled();
    const bool disabledMetadataRefresh = detailMode_==DetailMode::Disabled && detailSettingsAvailable_;
    if(!(viewerAvailable || disabledMetadataRefresh) || !client_.alive() ||
       !latestSnapshotValid_ || !latestSnapshot_.visible || !latestSnapshot_.focused ||
       latestSnapshot_.candidates.empty() || !latestSnapshot_.ordinal || latestSnapshot_.ordinal>65535 ||
       !active_ || resetChecking_ || !created_ || !context_.get() || !context_.get()->hasFocus()) {
        if(!latestSnapshotValid_ || !latestSnapshot_.visible || latestSnapshot_.candidates.empty())
            dictionaryAvailabilityLastPage_.clear();
        return;
    }
    const auto page=snapshotPageKey(latestSnapshot_);
    if(dictionaryAvailabilityPending_ || page==dictionaryAvailabilityLastPage_) return;
    const auto ticket=++dictionaryAvailabilitySerial_;
    Request request{QueryDictionaryAvailability,session_,integers({1,latestSnapshot_.ordinal}),epoch_};
    request.auxTag=ticket;
    dictionaryAvailabilityPending_=true;
    dictionaryAvailabilityPendingPage_=page;
    dictionaryAvailabilityPendingInputGeneration_=dictionaryAvailabilityInputGeneration_;
    dictionaryAvailabilityPendingEpoch_=epoch_;
    dictionaryAvailabilityPendingSession_=session_;
    dictionaryAvailabilityPendingOrdinal_=latestSnapshot_.ordinal;
    dictionaryAvailabilityLastPage_=page;
    traceDetail("dictionary_availability",DetailReason::QueryIssued,-1,0,
                latestSnapshot_.ordinal,ticket,ticket);
    if(!client_.enqueue(std::move(request))) {
        dictionaryAvailabilityPending_=false;
        dictionaryAvailabilityPendingPage_.clear();
        dictionaryAvailabilityLastPage_.clear();
    }
}
void Engine::clearDictionarySearch() {
    dictionarySearchPending_=false;
    dictionarySearchTicket_=0;
    dictionarySearchEpoch_=0;
    dictionarySearchContextGeneration_=0;
    dictionarySearchGeneration_=0;
    dictionarySearchSession_=0;
    dictionarySearchOrdinal_=0;
    dictionarySearchRequestId_=0;
    dictionarySearchReplyOrdinal_=0;
    dictionarySearchReplySeen_=false;
    dictionarySearchMiss_=false;
    dictionarySearchWord_.clear();
    dictionarySearchSourceId_.clear();
    dictionarySearchToken_.clear();
    dictionarySearchRequestToken_.clear();
    pendingDictionarySearchEntry_=DictionaryEntry{};
    pendingDictionarySearchHeadword_=Text{};
    pendingAudio_.clear(); pendingAudioFailed_=false; pendingAudioRequestId_=0;
}
void Engine::retainDisplayedDictionaries(const std::vector<DictionaryEntry> &entries,bool includeHomonym) {
    detailDisplayDictionaryIds_.clear();
    for(const auto &entry:entries) detailDisplayDictionaryIds_.push_back(entry.id.utf8);
    if(includeHomonym) detailDisplayDictionaryIds_.push_back("homonym");
}
void Engine::sendNavigationCancel() {
    // An engine-side rejection is not a miss: tell the waiting viewer to clear
    // its pending action without substituting or re-showing old content.
    if(!dictionarySearchPending_ || !detailBridge_ || !detailBridge_->enabled()) return;
    DetailNavigationResult result;
    result.token=dictionarySearchToken_;
    result.requestToken=dictionarySearchRequestToken_;
    result.session=dictionarySearchSession_;
    result.contextGeneration=dictionarySearchContextGeneration_;
    result.compositionGeneration=dictionarySearchGeneration_;
    result.ordinal=dictionarySearchOrdinal_;
    result.dictionaryId=dictionarySearchSourceId_;
    result.word=dictionarySearchWord_;
    result.miss=false;
    result.cancel=true;
    if(!detailBridge_->navigationResult(result))
        traceDictionary("nav_cancel_write_failed",0,dictionarySearchOrdinal_,0,0,0,dictionarySearchTicket_);
}
void Engine::navigationAction(const DetailNavigationAction &action) {
    // The optional detail feature may already be gone; a late click is ignored.
    if(!detailBridge_ || !detailBridge_->enabled()) return;
    // One explicit traversal at a time. A click while a request is in flight is
    // ignored; the viewer's bounded timeout/supersede keeps future clicks live.
    if(dictionarySearchPending_) return;
    if(!detailDisplayed_ || !active_ || resetChecking_ || !created_ || !session_ ||
       !context_.get() || !context_.get()->hasFocus()) return;
    if(client_.busy()) return;
    if(!latestSnapshotValid_ || !latestSnapshot_.visible || !latestSnapshot_.focused ||
       !latestSnapshot_.ordinal) return;
    // Complete identity: the source tab must belong to the display that is
    // still shown, and the ordinal must still be the focused candidate. An
    // obsolete ordinal or unrelated generation is ignored without disabling
    // the helper.
    if(action.session!=session_) return;
    if(action.contextGeneration!=detailContextGeneration_) return;
    if(action.compositionGeneration!=detailDisplayGeneration_) return;
    if(action.token!=std::to_string(detailDisplayGeneration_)) return;
    if(action.ordinal!=detailDisplayOrdinal_ || action.ordinal!=latestSnapshot_.ordinal) return;
    if(action.ordinal>65535) return;
    // Only canonical exported electronic ids are searchable sources.
    if(!canonicalElectronicDictionaryId(action.dictionaryId)) return;
    const bool known=std::find(detailDisplayDictionaryIds_.begin(),detailDisplayDictionaryIds_.end(),
                               action.dictionaryId)!=detailDisplayDictionaryIds_.end();
    if(!known) return;
    uint32_t units=0;
    if(!navigationWordUnits(action.word,units)) return;
    Bytes payload=integers({2,action.ordinal});
    if(!appendUtf16Text(payload,action.dictionaryId) || !appendUtf16Text(payload,action.word)) return;
    if(payload.size()>MaxFrame-16) return;
    // A deliberate dictionary traversal replaces the currently selected tab;
    // stop its audio before waiting for the resolved entry or a miss.
    stopDetailAudio();
    const auto ticket=++navigationSerial_;
    dictionarySearchPending_=true;
    dictionarySearchTicket_=ticket;
    dictionarySearchEpoch_=epoch_;
    dictionarySearchContextGeneration_=action.contextGeneration;
    dictionarySearchGeneration_=action.compositionGeneration;
    dictionarySearchSession_=action.session;
    dictionarySearchOrdinal_=action.ordinal;
    dictionarySearchRequestId_=0;
    dictionarySearchReplyOrdinal_=0;
    dictionarySearchReplySeen_=false;
    dictionarySearchMiss_=false;
    dictionarySearchWord_=action.word;
    dictionarySearchSourceId_=action.dictionaryId;
    dictionarySearchToken_=action.token;
    dictionarySearchRequestToken_=action.requestToken;
    pendingDictionarySearchEntry_=DictionaryEntry{};
    pendingDictionarySearchHeadword_=Text{};
    Request search{SearchDictionary,session_,std::move(payload),epoch_};
    search.internal=true;
    search.auxTag=ticket;
    traceDictionary("nav_issued",0,action.ordinal,0,0,0,ticket);
    if(!client_.enqueue(std::move(search))) {
        traceDictionary("nav_queue_failed",0,action.ordinal,0,0,0,ticket);
        clearDictionarySearch();
    }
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
    if (detailMode_==DetailMode::Manual && !detailDisplayed_) return;
    // A KEY can carry a window action (show/page/hide) and leave the selected
    // candidate unchanged. That action updates the already displayed window;
    // it must not trigger a second detail read from the same KEY transaction.
    if (detailDisplayed_ && q.type==Key && std::any_of(latestSnapshot_.windowActions.begin(),
        latestSnapshot_.windowActions.end(),[](const auto &action){return action.origin==1;})) return;
    // The fixed BasicAux ensure must reach the LE before the read-only cache
    // read, so CAtokSessionMng stores the homonym status for the whole
    // conversion.  It is issued at the same moment the quiet reservation is
    // armed; even when the client is still draining a passthrough release the
    // armed hook retries it without extending the reservation.
    if (!detailEnsureSent_ && !detailEnsuring_) issueDetailEnsure();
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
        }, context_, detailMode_!=DetailMode::Disabled));
    syncDetailAnchor();
}
void Engine::clearPrediction(bool updateUI) {
    ++predictionGeneration_; if (!predictionGeneration_) ++predictionGeneration_;
    predictionVisible_=false; predictionReplySeen_=predictionSnapshotSeen_=false;
    predictionRequestId_=predictionRevisionHi_=predictionRevisionLo_=0;
    predictionSnapshot_=SnapshotData{};
    predictionExpectedSnapshot_=SnapshotData{}; predictionCandidates_.clear(); predictionCursor_=predictionKind_=0; predictionPoisoned_=false;
    predictionLookupPending_=false; // Any pending one-shot belonged to this state.
    predictionLookupRetries_=0;
    if (updateUI) if (auto *ic=context_.get(); ic && !candidatesVisible_) {
        ic->inputPanel().setCandidateList(nullptr);
        ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
    }
}
bool Engine::maybeQueryPrediction(const Request &q) {
    // A boundary that invalidates the press itself consumes the one-shot
    // reservation. These are not conditions the idle drain can repair.
    if (q.type!=Key || q.epoch!=epoch_ || q.session!=session_ || !active_ || failed_ || resetChecking_ ||
        predictionDisabled_ || candidatesVisible_ || predictionVisible_) {
        predictionLookupPending_=false; predictionLookupRetries_=0;
        return false;
    }
    auto *ic=context_.get();
    if (!ic || !ic->hasFocus()) {
        predictionLookupPending_=false; predictionLookupRetries_=0;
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
        predictionLookupPending_=false; predictionLookupRetries_=0;
        return false;
    }
    const bool ordinaryPrediction=std::all_of(s.feedback.begin(),s.feedback.end(),[](uint32_t f){ return f==2; });
    const bool correction=measuredCorrectionFeedback(s.feedback);
    if (!ordinaryPrediction && !correction) {
        predictionLookupPending_=false; predictionLookupRetries_=0;
        return false;
    }
    predictionInputGeneration_=dictionaryAvailabilityInputGeneration_;
    predictionSnapshot_=SnapshotData{}; predictionExpectedSnapshot_=s; predictionReplySeen_=predictionSnapshotSeen_=false;
    predictionPoisoned_=false; predictionCandidates_.clear(); predictionCursor_=predictionKind_=0;
    predictionLookupPending_=false; predictionLookupRetries_=0;
    Request query{QueryPrediction,session_,integers({2}),epoch_};
    if (!client_.enqueue(std::move(query))) { clearPrediction(); return false; }
    return true;
}
void Engine::retryPredictionLookup() {
    if (!predictionLookupPending_) return;
    // Runs only on the idle drain boundary (the caller guarantees no current
    // request). A Key still in flight owns the first evaluation at its own
    // Done, and an already displayed prediction is not re-queried (this is a
    // retry of the skipped lookup, never a visible-0 retry of the old state).
    if (client_.currentRequestType()==Key) return;
    if (predictionVisible_) { predictionLookupPending_=false; predictionLookupRetries_=0; return; }
    if (!client_.alive() || predictionDisabled_ || candidatesVisible_ ||
        !context_.get() || !context_.get()->hasFocus()) {
        predictionLookupPending_=false; predictionLookupRetries_=0;
        return;
    }
    // A still-busy client or a snapshot that is momentarily invalid is retried
    // at the next drain boundary, not on a timer and not indefinitely. Each
    // boundary is one opportunity; a genuine state change (press/reset/focus)
    // re-arms a fresh reservation.
    if (client_.busy() || !latestSnapshotValid_) {
        if (++predictionLookupRetries_>=kPredictionDrainRetryLimit) {
            predictionLookupPending_=false; predictionLookupRetries_=0;
        }
        return;
    }
    maybeQueryPrediction(Request{Key,session_,{},epoch_});
    if (predictionLookupPending_ && ++predictionLookupRetries_>=kPredictionDrainRetryLimit) {
        predictionLookupPending_=false; predictionLookupRetries_=0;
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
        detailBridge_->explainHide(session_,detailContextGeneration_,++explainDisplaySerial_);
    explainDisplayed_=false;
    syncDetailAnchor();
    traceExplain("hide",reason,0,0,0);
}
void Engine::failExplainClosed(const char *reason) {
    explainDisabled_=true;
    explainQueryPending_=false;
    explainReplySeen_=explainSnapshotSeen_=false;
    explainFault_=false;
    pendingExplain_=ExplainData{};
    // Malformed optional data or an old worker must not tear down the existing
    // dictionary viewer or affect the input connection.
    closeExplainPane(reason);
    explainAppliedRevision_=0;
}
void Engine::maybeQueryExplain(const Request &q) {
    if (q.type!=Key || q.epoch!=epoch_ || q.session!=session_ || !active_ || failed_ ||
        resetChecking_ || explainDisabled_ || explainQueryPending_ || !detailSettingsAvailable_ || !created_ ||
        !client_.alive() || !context_.get() || !context_.get()->hasFocus() ||
        !latestSnapshotValid_ || !latestSnapshot_.focused) return;
    explainExpectedSnapshot_=latestSnapshot_;
    explainExpectedPreedit_=latestSnapshot_.preedit.utf8;
    explainExpectedEpoch_=epoch_;
    explainInputGeneration_=dictionaryAvailabilityInputGeneration_;
    explainReplySeen_=explainSnapshotSeen_=explainFault_=false;
    explainRequestId_=0;
    pendingExplain_=ExplainData{};
    explainQueryPending_=true;
    if (!client_.enqueue({QueryExplain,session_,integers({1}),epoch_}))
        failExplainClosed("query_enqueue");
}
void Engine::explainReply(const Request &q,const Reply &r) {
    if (!explainQueryPending_ || q.type!=QueryExplain) return;
    if (q.epoch!=explainExpectedEpoch_ || q.epoch!=epoch_ || q.session!=session_ ||
        !active_ || failed_ || resetChecking_ || explainInputGeneration_!=dictionaryAvailabilityInputGeneration_ ||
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
            !context_.get()->hasFocus() || explainInputGeneration_!=dictionaryAvailabilityInputGeneration_) {
            // A stale completion is not authoritative. Keep the previous pane.
            explainReplySeen_=explainSnapshotSeen_=false;
            pendingExplain_=ExplainData{};
            return;
        }
        explainReplySeen_=explainSnapshotSeen_=false;
        if (!pendingExplain_.visible) {
            if (detailBridge_ && detailBridge_->enabled())
                detailBridge_->explainHide(session_,detailContextGeneration_,++explainDisplaySerial_);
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
        detailBridge_->explainDisplay(session_,detailContextGeneration_,generation,heading,pendingExplain_.lines);
        explainDisplayed_=true;
        // The 0x87 notification selects the explanation tab; this does not
        // replace or advance any detail snapshot.
        detailBridge_->selectExplain(session_,detailContextGeneration_,generation);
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
    if (predictionVisible_ && action==8) {
        if (generation!=candidateGeneration_ || !ic || !ic->hasFocus() || !active_ || resetChecking_ ||
            failed_ || !created_ || !session_ || !client_.alive() || client_.busy() ||
            predictionInputGeneration_!=dictionaryAvailabilityInputGeneration_ || !latestSnapshotValid_ ||
            !sameSnapshotIdentity(predictionSnapshot_,latestSnapshot_)) return;
        if (ordinal==0 || ordinal>predictionCandidates_.size()) return;
        explainQueryPending_=false;
        if(explainDisplayed_) closeExplainPane("candidate_changed");
        const auto hi=predictionRevisionHi_, lo=predictionRevisionLo_;
        clearPrediction(); ++candidateGeneration_;
        client_.enqueue({SelectPrediction,session_,integers({2,hi,lo,ordinal-1}),epoch_});
        return;
    }
    if (generation!=candidateGeneration_ || !candidatesVisible_ || !ic || !ic->hasFocus() ||
        !active_ || resetChecking_ || failed_ || !created_ || !session_ || !client_.alive() || client_.busy()) return;
    // Invalidate this page immediately: duplicate clicks must not queue commits.
    ++candidateGeneration_;
    ++dictionaryAvailabilityInputGeneration_;
    explainQueryPending_=false;
    if(explainDisplayed_) closeExplainPane("candidate_changed");
    // Candidate movement abandons only the pending fetch.  The already shown
    // body stays until a newer valid reply or a real close boundary.
    traceDetail("fetch_invalidated",DetailReason::Lookup,-1,0,detailExpectedOrdinal_,
                detailTicket_,detailTicket_);
    stopDetailAudio();
    clearDetailFetch();
    client_.enqueue({Lookup, session_, integers({action, ordinal}), epoch_});
}
void Engine::observeNativeWorkerExit(const char *context) {
    if (!ipcDiagnostic() || !nativeWorker_ || workerExitTimer_) return;
    workerExitContext_=context;
    workerExitPid_=nativeWorker_->pid();
    workerExitAttempts_=0;
    if (nativeWorker_->exited()) {
        logNativeWorkerExit(context,workerExitPid_,true,nativeWorker_->exitStatus());
        return;
    }
    // Socket EOF can arrive a few milliseconds before the child is reapable.
    // Poll waitpid from the event loop (not by sleeping) for at most 500ms.
    workerExitTimer_=instance_->eventLoop().addTimeEvent(CLOCK_MONOTONIC,
        fcitx::now(CLOCK_MONOTONIC)+10000,0,[this](fcitx::EventSourceTime *timer,uint64_t) {
            ++workerExitAttempts_;
            const bool observed=nativeWorker_ && nativeWorker_->exited();
            if (observed || workerExitAttempts_>=50) {
                const int status=nativeWorker_ ? nativeWorker_->exitStatus() : -1;
                logNativeWorkerExit(workerExitContext_.c_str(),workerExitPid_,observed,status);
                return false; // Leave the source allocated until the next start/destruction.
            }
            timer->setNextInterval(10000); timer->setOneShot(); return true;
        });
}
void Engine::failure(const std::string &reason) {
    // This runs on real socket EOF/deadline failures, so waitpid records the
    // supervised worker's exit code or terminating signal here.
    traceSettings("client_failure", "worker_failed", 0);
    observeNativeWorkerExit("failure");
    if (auxService_) auxService_->close();
    clearPrediction(); predictionDisabled_=false; explainQueryPending_=false; if(explainDisplayed_) closeExplainPane("worker_failure"); hideDetail(DetailReason::WorkerFailure);
    resetChecking_=false; resetEmpty_=false; handoffCancel_=false;
    pendingHandoffTarget_.unwatch();
    resetCancel_=false; resetSawState_=false;
    deferredKeys_.clear(); conversionBarrierPending_=0; ++epoch_;
    failed_=true; active_=false; created_=false; keys_.clear(); nativeForwardedCodes_.clear(); clearPanel();
    FCITX_ERROR() << "ATOK isolated prototype disabled: " << reason;
}
void Engine::activate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &event) {
    traceLifecycle("activate",event.inputContext(),event.type());
    if (failed_) return;
    auto *ic=event.inputContext();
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
            compositionActive_ || !deferredKeys_.empty() || modeQueryPending_ || detailSettingsPending_ ||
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
            const std::size_t gateDeferredKeys=deferredKeys_.size();
            const int gateModeQueryPending=modeQueryPending_ ? 1 : 0;
            const int gateDetailSettingsPending=detailSettingsPending_ ? 1 : 0;
            const int gateAuxSavePending=(auxService_ && auxService_->savePending()) ? 1 : 0;
            if (compositionActive_ && !resetChecking_ && client_.alive()) {
                handoffCancel_=true; resetChecking_=true; resetEmpty_=false;
                resetCancel_=false; resetSawState_=false;
                client_.enqueue({Focus,session_,integers({1}),0,true});
                client_.enqueue({State,session_,{},0,true});
            }
            FCITX_INFO() << "ATOK context handoff deferred until previous frontend is safely idle"
                         << " handoffReady=" << gateHandoffReady
                         << " created=" << gateCreated
                         << " busy=" << gateBusy
                         << " resetChecking=" << gateResetChecking
                         << " compositionActive=" << gateCompositionActive
                         << " deferredKeys=" << gateDeferredKeys
                         << " modeQueryPending=" << gateModeQueryPending
                         << " detailSettingsPending=" << gateDetailSettingsPending
                         << " auxSavePending=" << gateAuxSavePending;
            return;
        }
        if(explainDisplayed_) closeExplainPane("context_change");
        explainQueryPending_=false; explainAppliedRevision_=0; explainAppliedSession_=0;
        hideDetail(DetailReason::ContextChange);
        ++epoch_; ++candidateGeneration_; candidatesVisible_=false;
        context_.unwatch(); context_=ic->watch(); handoffReady_=false;
        keys_.clear(); nativeForwardedCodes_.clear();
    }
    if (!session_) {
        const char *allow=std::getenv("ATOK_FCITX_ALLOW_ISOLATED");
        const char *path=std::getenv("ATOK_FCITX_SOCKET");
        const bool useNative=(!allow || std::string_view(allow)!="1" || !path) && nativeRequested_;
        if ((!allow || std::string_view(allow)!="1" || !path) && !useNative) {
            FCITX_WARN() << "ATOK requires an explicit isolated socket or native-worker opt-in"; return;
        }
        if (!nextSession_) { client_.abort("session IDs exhausted"); return; }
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
                if (!nativeWorker_->start(error)) { FCITX_ERROR() << "ATOK native worker: " << error; session_=0; return; }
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
                            if (!client_.connect(nativeWorker_->socketPath()) || !client_.enqueue({Create,session_,{}}))
                                client_.abort("native worker connection failed");
                            else {
                                const bool focused=active_;
                                client_.enqueue({Focus,session_,integers({focused ? 1u : 0u}),epoch_});
                                if (focused && modeReadbackEnabled() && !modeKnown_) {
                                    Request query{AuxGet,session_,modeQueryPayload(),epoch_}; query.inputModeQuery=true;
                                    modeQueryPending_=client_.enqueue(std::move(query)); modeReplySeen_=false; queriedMode_=-1;
                                    if (!modeQueryPending_) { client_.abort("could not queue native input mode query"); return false; }
                                }
                                auto queued=std::move(startupKeys_); startupKeys_.clear();
                                for (const auto &key:queued) if (key.epoch==epoch_ && focused) {
                                    if (modeQueryPending_ || characterTypeQueryPending_ || detailSettingsPending_) deferredKeys_.push_back(key);
                                    else dispatchDeferredKey(key);
                                }
                                if (focused && queued.empty()) refreshDetailSettings();
                                if (auto *ic=context_.get()) {
                                    if (propertyAuxAction_) { ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,propertyAuxAction_.get()); ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea); }
                                    if (dicutAction_) { ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,dicutAction_.get()); ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea); }
                                    if (helpAction_) { ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,helpAction_.get()); ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea); }
                                }
                            }
                            return false;
                        }
                        if (!nativeWorker_ || nativeWorker_->exited() || fcitx::now(CLOCK_MONOTONIC)>=workerReadyDeadline_) {
                            workerStarting_=false; startupKeys_.clear(); conversionBarrierPending_=0;
                            active_=false; created_=false; failed_=true;
                            session_=0; context_.unwatch(); keys_.clear(); nativeForwardedCodes_.clear();
                            if (nativeWorker_) {
                                const pid_t timedOutPid=nativeWorker_->pid();
                                nativeWorker_->stop();
                                const int status=nativeWorker_->exitStatus();
                                logNativeWorkerExit("startup_timeout",timedOutPid,status>=0,status);
                            }
                            FCITX_ERROR()<<"ATOK native worker failed to become ready before the startup deadline";
                            return false;
                        }
                        timer->setNextInterval(20000); timer->setOneShot(); return true;
                    });
                return;
            }
            if (!client_.connect(path)) return;
        }
        if (!client_.enqueue({Create, session_, {}})) return;
    }
    active_=true;
    lastCursorSample_.clear(); cursorSamples_=0;
    traceCursor("activate",ic);
    handoffReady_=false;
    if (!resetChecking_) {
        client_.enqueue({Focus, session_, integers({1}), epoch_});
        if (modeReadbackEnabled() && !modeKnown_ && !modeQueryPending_) {
            Request q{AuxGet,session_,modeQueryPayload(),epoch_}; q.inputModeQuery=true;
            modeQueryPending_=client_.enqueue(std::move(q)); modeReplySeen_=false; queriedMode_=-1;
        } else if (modeReadbackEnabled() && modeKnown_ && !characterTypeKnown_ && !characterTypeQueryPending_ && !characterTypeFailed_) {
            Request q{AuxGet,session_,characterTypeQueryPayload(),epoch_}; q.characterTypeQuery=true;
            characterTypeQueryPending_=client_.enqueueAhead(std::move(q)); characterTypeReplySeen_=false; characterTypeReplyBytes_.clear();
        }
        refreshDetailSettings();
    }
    if (workerStarting_) return;
    if (propertyAuxAction_) { ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,propertyAuxAction_.get()); ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea); }
    if (dicutAction_) { ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,dicutAction_.get()); ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea); }
    if (helpAction_) { ic->statusArea().addAction(fcitx::StatusGroup::InputMethod,helpAction_.get()); ic->updateUserInterface(fcitx::UserInterfaceComponent::StatusArea); }
}
void Engine::deactivate(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &event) {
    traceLifecycle("deactivate",event.inputContext(),event.type());
    if (context_.get()!=event.inputContext() || !session_) return;
    if (workerStarting_) {
        workerStarting_=false; active_=false; startupKeys_.clear(); conversionBarrierPending_=0;
        ++epoch_; session_=0; created_=false;
        context_.unwatch(); if (nativeWorker_) nativeWorker_->stop(); return;
    }
    const bool needsCancel=compositionActive_ &&
        !event.inputContext()->capabilityFlags().test(fcitx::CapabilityFlag::Preedit);
    const auto deactivatedFromEpoch=epoch_;
    keyActionSnapshotPending_=false; keyActionSnapshot_.windowActions.clear(); keyActionHideQuerySnapshotValid_=false; preferredElectronicDictionary_.clear(); explainKeyClosePending_=false;
    clearPrediction(); explainQueryPending_=false; if(explainDisplayed_) closeExplainPane("deactivate"); hideDetail(DetailReason::Deactivate); active_=false; ++epoch_; deferredKeys_.clear(); startupKeys_.clear(); nativeForwardedCodes_.clear(); clearPanel();
    conversionOffFromEpoch_=replayingConversionTrigger_ ? deactivatedFromEpoch : 0;
    conversionOffToEpoch_=replayingConversionTrigger_ ? epoch_ : 0;
    conversionOffSession_=replayingConversionTrigger_ ? session_ : 0;
    conversionOffFocusGeneration_=replayingConversionTrigger_ ? focusGeneration_ : 0;
    ++detailSettingsGeneration_; if (!detailSettingsGeneration_) ++detailSettingsGeneration_;
    detailMode_=DetailMode::Unknown; detailSettingsPending_=false; detailSettingsAttempted_=false;
    detailSettingsProbeSeen_=false; detailSettingsReplySeen_=false; detailSettingsReplyBytes_.clear();
    syncDetailFeature();
    handoffReady_=false;
    if (modeQueryPending_ || characterTypeQueryPending_) { modeQueryPending_=false; modeKnown_=false; }
    characterTypeKnown_=false; characterTypeQueryPending_=false; characterTypeFailed_=false; characterTypeReplySeen_=false; characterTypeReplyBytes_.clear();
    if (auxService_) auxService_->invalidateBinding();
    // Keep LE focused until the internal cancellation transaction completes.
    if (client_.alive() && !resetChecking_) {
        if (needsCancel) {
            handoffCancel_=true; resetChecking_=true; resetEmpty_=false;
            resetCancel_=false; resetSawState_=false;
            client_.enqueue({Focus,session_,integers({1}),0,true});
            client_.enqueue({State,session_,{},0,true});
        } else client_.enqueue({Focus, session_, integers({0}), epoch_});
    }
}
void Engine::reset(const fcitx::InputMethodEntry &, fcitx::InputContextEvent &event) {
    traceLifecycle("reset",event.inputContext(),event.type());
    if (context_.get()!=event.inputContext() || !session_ || !client_.alive()) return;
    nativeForwardedCodes_.clear();
    keyActionSnapshotPending_=false; keyActionSnapshot_.windowActions.clear(); keyActionHideQuerySnapshotValid_=false; preferredElectronicDictionary_.clear(); explainKeyClosePending_=false;
    clearPrediction(); explainQueryPending_=false; if(explainDisplayed_) closeExplainPane("reset"); hideDetail(DetailReason::Reset); ++epoch_; deferredKeys_.clear(); clearPanel();
    ++detailSettingsGeneration_; if (!detailSettingsGeneration_) ++detailSettingsGeneration_;
    detailMode_=DetailMode::Unknown; detailSettingsPending_=false; detailSettingsAttempted_=false;
    detailSettingsProbeSeen_=false; detailSettingsReplySeen_=false; detailSettingsReplyBytes_.clear();
    syncDetailFeature();
    if (modeQueryPending_ || characterTypeQueryPending_) { modeQueryPending_=false; modeKnown_=false; }
    characterTypeKnown_=false; characterTypeQueryPending_=false; characterTypeFailed_=false; characterTypeReplySeen_=false; characterTypeReplyBytes_.clear();
    if (auxService_) auxService_->invalidateBinding();
    if (resetChecking_) return; // Duplicate reset also discards input preceding this reset.
    resetChecking_=true; resetEmpty_=false;
    resetCancel_=false; resetSawState_=false;
    // Drain all accepted work first. Restore LE focus if a prior FOCUS=0 was queued.
    // Internal tags distinguish this barrier from an already pending heartbeat STATE.
    client_.enqueue({Focus,session_,integers({1}),0,true});
    client_.enqueue({State,session_,{},0,true});
}
void Engine::destroyContext(fcitx::InputContext *ic) {
    traceLifecycle("destroy",ic,fcitx::EventType::InputContextDestroyed);
    if (pendingHandoffTarget_.get()==ic) pendingHandoffTarget_.unwatch();
    if (context_.get()!=ic || !session_) return;
    keyActionSnapshotPending_=false; keyActionSnapshot_.windowActions.clear(); keyActionHideQuerySnapshotValid_=false; preferredElectronicDictionary_.clear(); explainKeyClosePending_=false;
    clearPrediction(false); explainQueryPending_=false; if(explainDisplayed_) closeExplainPane("destroy"); hideDetail(DetailReason::Destroy); ++detailContextGeneration_;
    ++detailSettingsGeneration_; if (!detailSettingsGeneration_) ++detailSettingsGeneration_;
    detailMode_=DetailMode::Unknown; detailSettingsPending_=false; detailSettingsAttempted_=false;
    detailSettingsProbeSeen_=false; detailSettingsReplySeen_=false; detailSettingsReplyBytes_.clear();
    syncDetailFeature();
    // The LE session ends with this context, and so does every value it
    // verified.  A later context receives a new session and must read
    // 漢字入力モード back before any key; otherwise the FE would keep the
    // config default while the LE kept its own stored mode.  A pending query
    // belongs to the destroyed session and its late replies are dropped by the
    // epoch/session checks, so it must not gate the new context forever.
    modeKnown_=false; modeQueryPending_=false; modeReplySeen_=false; queriedMode_=-1;
    modeReplyBytes_.clear();
    characterTypeKnown_=false; characterTypeQueryPending_=false; characterTypeFailed_=false; characterTypeReplySeen_=false; characterTypeReplyBytes_.clear(); alphabetCharacterType_=false;
    kanaMode_=config_.kanaMode.value();
    if (workerStarting_) {
        workerStarting_=false; startupKeys_.clear(); session_=0; active_=false; created_=false;
        context_.unwatch(); if (nativeWorker_) nativeWorker_->stop(); ++epoch_; return;
    }
    pendingHandoffTarget_.unwatch(); handoffCancel_=false;
    active_=false; created_=false;
    // The pre-input-method destroy watcher runs while the frontend is tearing
    // down its UI. Invalidate callbacks/state, but never schedule UI work on it.
    ++candidateGeneration_; candidatesVisible_=false;
    if (auxService_) auxService_->invalidateBinding();
    resetChecking_=false; resetCancel_=false; deferredKeys_.clear(); ++epoch_;
    auto old=session_; session_=0; context_.unwatch(); keys_.clear(); nativeForwardedCodes_.clear();
    if (client_.alive()) client_.enqueue({Destroy, old, {}});
}
void Engine::keyEvent(const fcitx::InputMethodEntry &, fcitx::KeyEvent &event) {
    const auto incoming=event.rawKey();
    if (nativeWayland(event.inputContext()) && nativeModifierKey(incoming.sym())) return;
    if (workerStarting_ && context_.get()==event.inputContext()) {
        if (startupKeys_.size()>=256) { if (client_.alive()) client_.abort("native worker startup input queue limit exceeded"); return; }
        startupKeys_.push_back({event.rawKey(),event.isRelease(),event.time(),epoch_});
        event.filterAndAccept(); return;
    }
    if (!active_ || failed_ || context_.get()!=event.inputContext() || !client_.alive()) return;
    const auto conversionSym=incoming.sym();
    if (config_.blockIdleConversionKeys.value() && !compositionActive_ &&
        (conversionSym==FcitxKey_Henkan || conversionSym==FcitxKey_Muhenkan)) {
        event.filterAndAccept(); return;
    }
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
    if (resetChecking_) {
        if (deferredKeys_.size()>=256) { client_.abort("reset input queue limit exceeded"); return; }
        deferredKeys_.push_back({event.rawKey(),event.isRelease(),event.time(),epoch_});
        event.filterAndAccept(); return;
    }
    if (modeQueryPending_ || characterTypeQueryPending_ || characterTypeFailed_ || detailSettingsPending_ || (modeReadbackEnabled() && !modeKnown_) ||
        (auxService_ && auxService_->savePending())) {
        if (deferredKeys_.size()>=256) { client_.abort("input mode query queue limit exceeded"); return; }
        deferredKeys_.push_back({event.rawKey(),event.isRelease(),event.time(),epoch_});
        event.filterAndAccept(); return;
    }
    auto raw=event.rawKey();
    // Ctrl+C is sent to ATOK only while the current input state has a
    // composition.  If an earlier IPC transaction is outstanding, make the
    // decision at its drain boundary rather than using the arrival snapshot.
    const auto capsNumRepeat=fcitx::KeyStates{fcitx::KeyState::CapsLock,fcitx::KeyState::NumLock,
                                                fcitx::KeyState::Repeat};
    const auto ctrl=fcitx::KeyStates(fcitx::KeyState::Ctrl);
    const bool ctrlCopySym=raw.sym()==FcitxKey_c || raw.sym()==FcitxKey_C;
    if (!event.isRelease() && ctrlCopySym && (raw.states() & ctrl) &&
        !((raw.states() & ~capsNumRepeat) & ~ctrl) && !compositionActive_ &&
        (!client_.busy() || replayingConversionTrigger_) && !nativeWayland(event.inputContext()))
        return; // Preserve the frontend's natural application-shortcut path while idle.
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
        preferredElectronicDictionary_.clear();
        clearPrediction();
        stopDetailAudio();
        ++dictionaryAvailabilityInputGeneration_;
        if (detailTicket_ || detailQueryPending_)
            traceDetail("fetch_invalidated",DetailReason::KeyPress,-1,0,detailExpectedOrdinal_,
                        detailTicket_,detailTicket_);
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
        if (predictionInputGeneration_!=dictionaryAvailabilityInputGeneration_)
            predictionLookupPending_=true;
    }
    if (submitKey({event.rawKey(),event.isRelease(),event.time(),epoch_})) event.filterAndAccept();
}
bool Engine::submitKey(const DeferredKey &event) {
    const auto ctrl=fcitx::KeyStates(fcitx::KeyState::Ctrl);
    const auto tolerated=fcitx::KeyStates{fcitx::KeyState::Ctrl,fcitx::KeyState::CapsLock,
                                           fcitx::KeyState::NumLock,fcitx::KeyState::Repeat};
    const auto sym=event.raw.sym();
    if (!nativeWayland(context_.get()) && !event.release && (sym==FcitxKey_c || sym==FcitxKey_C) &&
        (event.raw.states() & ctrl) && !(event.raw.states() & ~tolerated)) {
        auto ref=context_; const auto sid=session_; const auto epoch=event.epoch;
        const auto token=client_.busy() ? nextPendingKeyToken_++ : 0;
        if (token) keys_.push_back({event.raw,event.time,{},false,token});
        auto decide=[this,ref,sid,event,epoch,token]() -> std::optional<Request> {
            auto placeholder=token ? std::find_if(keys_.begin(),keys_.end(),[token](const PendingKey &key) {
                return key.token==token;
            }) : keys_.end();
            auto *ic=ref.get();
            if (!ic || sid!=session_ || epoch!=epoch_ || resetChecking_ || !active_ || !ic->hasFocus()) {
                if (placeholder!=keys_.end()) keys_.erase(placeholder);
                return std::nullopt;
            }
            if (!compositionActive_) {
                forwardRawKey(ic,event.raw,false,event.time);
                if (placeholder!=keys_.end()) keys_.erase(placeholder);
                return std::nullopt;
            }
            auto mapped=kanaMode_ && !alphabetCharacterType_ ? kanaLayout_->map(event.raw) : mapKey(event.raw);
            if (!mapped) {
                forwardRawKey(ic,event.raw,false,event.time);
                if (placeholder!=keys_.end()) keys_.erase(placeholder);
                return std::nullopt;
            }
            ++candidateGeneration_;
            if (placeholder!=keys_.end()) {
                placeholder->wire=*mapped;
                placeholder->token=0;
            } else keys_.push_back({event.raw,event.time,*mapped,false});
            return Request{Key,session_,integers({(*mapped)[0],(*mapped)[1],(*mapped)[2]}),event.epoch};
        };
        if (token) {
            const bool queued=client_.enqueueDecision(std::move(decide));
            if (!queued) {
                auto placeholder=std::find_if(keys_.begin(),keys_.end(),[token](const PendingKey &key) {
                    return key.token==token;
                });
                if (placeholder!=keys_.end()) keys_.erase(placeholder);
            }
            return queued;
        }
        auto request=decide();
        return !request || client_.enqueue(std::move(*request));
    }
    const bool effectiveKana=kanaMode_ && !alphabetCharacterType_;
    if (effectiveKana && !layoutConfigValid_) {
        client_.abort("configured kana keymap unavailable"); return true;
    }
    if (effectiveKana && !event.release && !event.raw.code()) {
        client_.abort("kana input requires a frontend XKB hardware keycode"); return true;
    }
    auto mapped=event.release ? std::nullopt :
        (kanaMode_ && !alphabetCharacterType_ ? kanaLayout_->map(event.raw) : mapKey(event.raw));
    if (mapped) {
        ++candidateGeneration_;
        keys_.push_back({event.raw, event.time, *mapped, false});
        return client_.enqueue({Key, session_, integers({(*mapped)[0], (*mapped)[1], (*mapped)[2]}),event.epoch});
    } else {
        // Defer even passthrough/release keys behind pending commits. Do not retain KeyEvent.
        auto ref=context_; auto sid=session_; auto raw=event.raw;
        auto release=event.release; auto time=event.time; auto epoch=event.epoch;
        return client_.enqueueLocal([this, ref, sid, raw, release, time, epoch] {
            auto *ic=ref.get();
            if (ic && sid==session_ && epoch==epoch_ && !resetChecking_ && active_ && ic->hasFocus())
                forwardRawKey(ic,raw,release,time);
        });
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
    if (q.type==QueryExplain) { explainReply(q,r); return; }
    if (q.type==QueryPrediction) {
        if (q.epoch!=epoch_ || q.session!=session_ || !active_ || resetChecking_ || !context_.get() ||
            !context_.get()->hasFocus() || predictionInputGeneration_!=dictionaryAvailabilityInputGeneration_) return;
        auto poison=[this]() {
            predictionPoisoned_=true; predictionVisible_=false; ++candidateGeneration_;
            if(auto *ctx=context_.get()) { ctx->inputPanel().setCandidateList(nullptr); ctx->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel); }
        };
        if (r.type==Snapshot) {
            if (r.session!=q.session || predictionSnapshotSeen_ || predictionPoisoned_ ||
                !sameSnapshotIdentity(predictionExpectedSnapshot_,r.state)) { poison(); return; }
            predictionSnapshotSeen_=true; predictionSnapshot_=r.state;
            latestSnapshot_=r.state; latestSnapshotValid_=true;
            return;
        }
        if (r.session!=q.session || r.type==Commit || r.type==Forward || r.type==Error || (r.type==Done && r.code)) {
            if(r.type==Error || (r.type==Done && r.code==1)) predictionDisabled_=true;
            poison();
            if(r.type==Done) clearPrediction();
            return;
        }
        if (r.type==PredictionReply) {
            if (predictionReplySeen_ || predictionPoisoned_ || !r.request) { poison(); return; }
            predictionReplySeen_=true; predictionRequestId_=r.request;
            predictionRevisionHi_=r.prediction.revisionHi; predictionRevisionLo_=r.prediction.revisionLo;
            if (r.prediction.visible) { predictionCandidates_=r.prediction.candidates; predictionCursor_=r.prediction.cursor; predictionKind_=r.prediction.kind; }
            return;
        }
        if (r.type==Done) {
            if (predictionPoisoned_ || !predictionSnapshotSeen_ || !predictionReplySeen_ || !r.request || r.request!=predictionRequestId_ ||
                r.code!=0 || !latestSnapshotValid_ || predictionInputGeneration_!=dictionaryAvailabilityInputGeneration_ ||
                !context_.get() || !context_.get()->hasFocus() || !sameSnapshotIdentity(predictionSnapshot_,latestSnapshot_)) { clearPrediction(); return; }
            const bool ordinaryFeedback=std::all_of(predictionSnapshot_.feedback.begin(),predictionSnapshot_.feedback.end(),
                [](uint32_t f){ return f==2; });
            const bool correctionFeedback=measuredCorrectionFeedback(predictionSnapshot_.feedback);
            // The worker's schema-2 kind is authoritative only after reply.
            // Never let a correction-state response masquerade as ordinary
            // abbreviation (or vice versa); all transaction/snapshot guards
            // above remain mandatory for both kinds.
            const bool kindMatches=(predictionKind_==1 && ordinaryFeedback) ||
                                   (predictionKind_==2 && correctionFeedback);
            if (predictionCandidates_.empty() || predictionCursor_>predictionCandidates_.size() ||
                (predictionCursor_==0 && predictionCandidates_.size()!=1) ||
                !kindMatches) { clearPrediction(); return; }
            predictionVisible_=true; candidatesVisible_=false; ++candidateGeneration_;
            const auto gen=candidateGeneration_; std::weak_ptr<int> life=candidateLifetime_;
            auto state=predictionSnapshot_; state.visible=true; state.total=predictionCandidates_.size(); state.ordinal=0; state.pageStart=0; state.pageOrdinal=predictionCursor_;
            state.candidates=predictionCandidates_; state.pageOrdinal=predictionCursor_; state.comments.assign(state.candidates.size(),Text{}); state.detailFlags.clear();
            context_.get()->inputPanel().setCandidateList(std::make_unique<LookupList>(state,
                [this,life,gen](uint32_t,uint32_t ordinal){ if(life.lock()) lookup(gen,8,ordinal); },context_,false,true));
            context_.get()->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
            return;
        }
        if(r.type!=Done) poison();
        return;
    }
    if (r.type==AudioChunk) {
        const bool supported=q.type==QueryDictionaries || q.type==SearchDictionary || q.type==QueryCurrentSpan;
        const bool ticketCurrent=q.type==SearchDictionary ?
            (dictionarySearchPending_ && q.auxTag==dictionarySearchTicket_ && q.epoch==dictionarySearchEpoch_) :
            (q.auxTag==detailTicket_);
        const bool current=supported && r.session==q.session && q.session==session_ && q.epoch==epoch_ &&
            active_ && !resetChecking_ && ticketCurrent && detailBridge_ && detailBridge_->enabled();
        const bool requestCurrent=!pendingAudioRequestId_ || pendingAudioRequestId_==r.request;
        if (current && r.request && requestCurrent) {
            if (!pendingAudioRequestId_) pendingAudioRequestId_=r.request;
            const bool appended=pendingAudio_.append(r.audioChunk);
            if (traceDetail_) std::fprintf(stderr,"ATOK detail component=audio event=chunk request=%u type=%u session_match=%d epoch_match=%d ticket_match=%d request_match=%d append=%d failed=%d\n",
                r.request,q.type,r.session==q.session,q.epoch==epoch_,ticketCurrent,requestCurrent,appended,pendingAudioFailed_);
            if (!appended) { pendingAudioFailed_=true; pendingAudio_.clear(); }
        } else if (current) { pendingAudioFailed_=true; pendingAudio_.clear(); }
        return;
    }
    if (q.type==QueryCurrentSpan) {
        if (!detailCurrentSpanPending_ || !detailBridge_ || !detailBridge_->enabled()) { preferredElectronicDictionary_.clear(); return; }
        if (r.type==Snapshot) {
            if (r.session!=q.session) return;
            const bool current=q.auxTag==detailTicket_ && q.session==session_ && q.epoch==epoch_ &&
                active_ && !failed_ && !resetChecking_ && context_.get() && context_.get()->hasFocus() &&
                dictionaryAvailabilityInputGeneration_==detailSpanInputGeneration_ && coherentCurrentSpan(r.state) &&
                r.state.preedit.utf8==detailSpanExpectedPreedit_ &&
                r.state.cursor==detailSpanExpectedCaret_;
            if (!current) { clearDetailFetch(); preferredElectronicDictionary_.clear(); return; }
            latestSnapshot_=r.state; latestSnapshotValid_=true; detailSpanSnapshotSeen_=true; return;
        }
        const bool current=q.auxTag && q.auxTag==detailTicket_ && q.session==session_ && q.epoch==epoch_ &&
            active_ && !failed_ && !resetChecking_ && context_.get() && context_.get()->hasFocus() &&
            dictionaryAvailabilityInputGeneration_==detailSpanInputGeneration_ && latestSnapshotValid_ &&
            coherentCurrentSpan(latestSnapshot_) &&
            latestSnapshot_.preedit.utf8==detailSpanExpectedPreedit_ &&
            latestSnapshot_.cursor==detailSpanExpectedCaret_;
        if (!current) { clearDetailFetch(); preferredElectronicDictionary_.clear(); return; }
        if (r.session!=q.session || r.type==Commit || r.type==Forward || r.type==Error ||
            (r.type==Done && r.code)) { clearDetailFetch(); preferredElectronicDictionary_.clear(); return; }
        if (r.type==CurrentSpanReply) {
            if (detailSpanReplySeen_ || !r.request) { clearDetailFetch(); preferredElectronicDictionary_.clear(); return; }
            detailRequestId_=r.request; pendingDictionaries_=r.dictionaries; detailSpanReplySeen_=true; return;
        }
        if (r.type==Done) {
            bool attached=true;
            if (!r.code && detailSpanReplySeen_ && !pendingAudioFailed_ &&
                (!pendingAudioRequestId_ || pendingAudioRequestId_==r.request) &&
                !(attached=pendingAudio_.attach(pendingDictionaries_.entries))) pendingAudioFailed_=true;
            if(traceDetail_) std::fprintf(stderr,"ATOK detail component=audio event=attach request=%u type=%u entries=%zu request_match=%d attach=%d failed=%d\n",
                r.request,q.type,pendingDictionaries_.entries.size(),!pendingAudioRequestId_ || pendingAudioRequestId_==r.request,attached,pendingAudioFailed_);
            pendingAudio_.clear(); pendingAudioRequestId_=0;
            if (pendingAudioFailed_) { pendingAudioFailed_=false; clearDetailFetch(); preferredElectronicDictionary_.clear(); return; }
            const bool displayable=detailSpanSnapshotSeen_ && detailSpanReplySeen_ && r.request==detailRequestId_ &&
                pendingDictionaries_.ordinal==0 && pendingDictionaries_.title.utf8==detailSpanExpectedPreedit_ &&
                !pendingDictionaries_.entries.empty();
            if (displayable) {
                const SnapshotData authenticatedSpan=latestSnapshot_;
                auto selected=std::find_if(pendingDictionaries_.entries.begin(),pendingDictionaries_.entries.end(),
                    [&](const auto &entry){return entry.id.utf8==preferredElectronicDictionary_;});
                const auto displayDictionary=selected!=pendingDictionaries_.entries.end()
                    ? preferredElectronicDictionary_ : pendingDictionaries_.entries.front().id.utf8;
                detailBridge_->display(session_,detailContextGeneration_,detailTicket_,0,
                    pendingDictionaries_.title.utf8,{},pendingDictionaries_.entries,false,{},true,preferredElectronicDictionary_);
                detailDisplayed_=true; detailDisplayCurrentSpan_=true; detailDisplayGeneration_=detailTicket_;
                syncDetailAnchor();
                detailDisplaySnapshot_=authenticatedSpan; detailDisplaySnapshotValid_=true;
                lastCursorSample_.clear(); cursorSamples_=0;
                traceCursor("display",context_.get());
                detailDisplayOrdinal_=0; detailDisplayDictionary_=displayDictionary;
                retainDisplayedDictionaries(pendingDictionaries_.entries,false);
                applyDetailSelection();
                preferredElectronicDictionary_.clear();
                clearDetailFetch();
                latestSnapshot_=authenticatedSpan; latestSnapshotValid_=true;
                return;
            }
            clearDetailFetch(); preferredElectronicDictionary_.clear(); return;
        }
        clearDetailFetch(); preferredElectronicDictionary_.clear(); return;
    }
    if (q.detailSettingsProbe) {
        if (!detailSettingsPending_ || q.detailSettingsGeneration!=detailSettingsGeneration_ ||
            q.session!=session_ || q.epoch!=epoch_ || !active_ || resetChecking_) return;
        if (r.type==Snapshot) {
            // A STATE transaction broadcasts snapshots for every surviving
            // session. Only the queried input session can establish that its
            // state is idle; notifications from other live GUI sessions are
            // unrelated and must not poison this readback.
            if (r.session!=q.session) return;
            if (!context_.get() || !context_.get()->hasFocus()) {
                detailSettingsProbeError_=true; return;
            }
            detailSettingsProbeSeen_=true;
            detailSettingsProbeIdle_=r.state.focused && !r.state.visible &&
                r.state.preedit.utf8.empty();
            compositionActive_=!r.state.preedit.utf8.empty() || r.state.visible;
            return;
        }
        if (r.type==Error || r.type==Commit || r.type==Forward ||
            (r.type==Done && r.code) || (r.type!=Done && r.type!=Snapshot)) {
            detailSettingsProbeError_=true;
            if (r.type!=Done) return;
        }
        if (r.type==Done) {
            if (detailSettingsProbeError_ || !detailSettingsProbeSeen_) {
                traceSettings("probe_done", "worker_failed", 0);
                completeDetailReadback(false); return;
            }
            if (!detailSettingsProbeIdle_) {
                // An active composition is not a readback opportunity. Keep
                // the setting unknown and retry after a later idle snapshot.
                traceSettings("probe_done", "not_idle", 0);
                detailSettingsPending_=false; detailSettingsProbeSeen_=false;
                detailSettingsProbeIdle_=false; detailSettingsProbeError_=false;
                drainDeferredKeysIfReady(); return;
            }
            if (!context_.get() || !context_.get()->hasFocus()) {
                // Only a real focus loss cancels this readback.  Queued
                // transport work (for example the GUI peer's session cleanup)
                // is not a reason to abandon it: enqueue behind it and keep
                // the deferred input queued until the readback completes.
                traceSettings("probe_done", "focus_lost", 0);
                detailSettingsPending_=false; detailSettingsProbeSeen_=false;
                detailSettingsProbeIdle_=false; drainDeferredKeysIfReady(); return;
            }
            traceSettings("probe_done", "ok", 0);
            detailSettingsReplySeen_=false; detailSettingsReplyBytes_.clear();
            detailSettingsQueryError_=false; detailSettingsQuerySnapshotSeen_=false;
            detailSettingsQuerySnapshotIdle_=false;
            Request query{AuxGet,session_,detailSettingsQueryPayload(),epoch_};
            query.detailSettingsQuery=true;
            query.detailSettingsGeneration=detailSettingsGeneration_;
            const bool queryQueued=client_.enqueue(std::move(query));
            if (queryQueued) {
                traceSettings("query_queued", "ok", 0);
            } else {
                completeDetailReadback(false);
                traceSettings("query_queued", "enqueue_failed", 0);
            }
            return;
        }
        return;
    }
    if (q.detailSettingsQuery) {
        if (!detailSettingsPending_ || q.detailSettingsGeneration!=detailSettingsGeneration_ ||
            q.session!=session_ || q.epoch!=epoch_ || !active_ || resetChecking_) return;
        if (r.type==AuxReply) {
            if (r.session!=q.session || !r.request || detailSettingsReplySeen_) {
                detailSettingsQueryError_=true; return;
            }
            detailSettingsReplyBytes_=r.opaqueBytes; detailSettingsReplySeen_=true; return;
        }
        if (r.type==Snapshot) {
            // GetProperty likewise fans out state for all live sessions.
            // Ignore other sessions, but require a valid idle snapshot from
            // this request's session before accepting the property values.
            if (r.session!=q.session) return;
            detailSettingsQuerySnapshotSeen_=true;
            detailSettingsQuerySnapshotIdle_=r.state.focused && !r.state.visible &&
                r.state.preedit.utf8.empty();
            if (!detailSettingsQuerySnapshotIdle_) detailSettingsQueryError_=true;
            return;
        }
        if (r.type==Error || r.type==Commit || r.type==Forward ||
            (r.type!=Done && r.type!=Snapshot)) detailSettingsQueryError_=true;
        if (r.type==Done) {
            const bool current=context_.get() && context_.get()->hasFocus() &&
                !compositionActive_ && !detailSettingsQueryError_ && !r.code &&
                detailSettingsReplySeen_ && detailSettingsQuerySnapshotSeen_ &&
                detailSettingsQuerySnapshotIdle_;
            const char *queryDoneReason="invalid_reply";
            if (current) queryDoneReason="ok";
            else if (r.code) queryDoneReason="worker_failed";
            else if (!detailSettingsQuerySnapshotIdle_) queryDoneReason="not_idle";
            else if (detailSettingsQueryError_) queryDoneReason="invalid_reply";
            completeDetailReadback(current, queryDoneReason, r.request);
            return;
        }
        return;
    }
    if(q.type==QueryDictionaryAvailability) {
        const bool ticketMatches=dictionaryAvailabilityPending_ && q.auxTag &&
            q.auxTag==dictionaryAvailabilitySerial_ && q.epoch==dictionaryAvailabilityPendingEpoch_ &&
            q.session==dictionaryAvailabilityPendingSession_;
        if(r.type==Snapshot) {
            if(ticketMatches && r.session==session_ && session_==dictionaryAvailabilityPendingSession_ &&
               epoch_==dictionaryAvailabilityPendingEpoch_ && dictionaryAvailabilityInputGeneration_==dictionaryAvailabilityPendingInputGeneration_ &&
               active_ && !resetChecking_ && context_.get() && context_.get()->hasFocus()) {
                if(!r.state.visible || r.state.candidates.empty() || !r.state.focused) {
                    hideDetail(!r.state.focused ? DetailReason::SnapshotUnfocused : DetailReason::SnapshotHidden);
                    return;
                }
                if(r.state.ordinal==dictionaryAvailabilityPendingOrdinal_ &&
                   snapshotPageKey(r.state)==dictionaryAvailabilityPendingPage_) {
                    latestSnapshot_=r.state; latestSnapshotValid_=true;
                    showCandidates(r.state);
                    if(auto *ic=context_.get()) ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
                }
            }
            return;
        }
        if(r.type==Error) {
            if(ticketMatches) {
                dictionaryAvailabilityPending_=false;
                if(dictionaryAvailabilityInputGeneration_!=dictionaryAvailabilityPendingInputGeneration_)
                    dictionaryAvailabilityLastPage_.clear();
                dictionaryAvailabilityPendingPage_.clear();
            }
            return;
        }
        if(r.type==Done) {
            if(ticketMatches) {
                const auto oldPage=dictionaryAvailabilityPendingPage_;
                const bool current=dictionaryAvailabilityPendingInputGeneration_==dictionaryAvailabilityInputGeneration_ &&
                    dictionaryAvailabilityPendingEpoch_==epoch_ && dictionaryAvailabilityPendingSession_==session_ &&
                    latestSnapshotValid_ && latestSnapshot_.visible && latestSnapshot_.focused &&
                    latestSnapshot_.ordinal==dictionaryAvailabilityPendingOrdinal_ &&
                    snapshotPageKey(latestSnapshot_)==oldPage;
                dictionaryAvailabilityPending_=false;
                dictionaryAvailabilityPendingPage_.clear();
                if(!current && dictionaryAvailabilityLastPage_==oldPage) dictionaryAvailabilityLastPage_.clear();
                // A changed page can have arrived while this read was in flight.
                // Refresh it only when no newer input is awaiting its snapshot.
                if(!current && dictionaryAvailabilityInputGeneration_==dictionaryAvailabilityPendingInputGeneration_ &&
                   latestSnapshotValid_ && client_.alive()) requestDictionaryAvailability();
            }
            return;
        }
        return;
    }
    if (q.type==EnsureDetail) {
        if (!detailBridge_ || !detailBridge_->enabled()) { clearDetailFetch(); return; }
        if (r.type==Snapshot) {
            // The ensure transaction's own snapshot refreshes the ordinal this
            // request was issued for.  It is not a detail query completion.
            if (r.session==session_ && q.session==session_ && q.epoch==epoch_ && active_ &&
                !resetChecking_ && q.auxTag==detailTicket_ && detailEnsuring_) {
                compositionActive_=!r.state.preedit.utf8.empty() || r.state.visible;
                latestSnapshot_=r.state; latestSnapshotValid_=true;
                detailEnsureSnapshotSeen_=true;
                if (!coherentDetailCandidate(r.state,detailImmediateRequested_) ||
                    r.state.ordinal!=detailExpectedOrdinal_ ||
                    snapshotPageKey(r.state)!=detailExpectedPageKey_ ||
                    r.state.preedit.utf8!=detailExpectedPreedit_) {
                    hideDetail(DetailReason::SnapshotHidden);
                    return;
                }
                if (!r.state.visible || r.state.candidates.empty()) {
                    if (!detailImmediateRequested_ || !coherentDetailCandidate(r.state,true))
                        hideDetail(DetailReason::SnapshotHidden);
                }
                else if (!r.state.focused)
                    hideDetail(DetailReason::SnapshotUnfocused);
            }
            return;
        }
        if (r.session!=q.session) { failDetailClosed(DetailReason::ReplySessionMismatch); return; }
        if (r.type==Commit || r.type==Forward) { failDetailClosed(DetailReason::ReplySideEffect); return; }
        if (r.type==Error || (r.type==Done && r.code)) { failDetailClosed(DetailReason::WorkerError); return; }
        if (r.type!=Done) { failDetailClosed(DetailReason::UnexpectedReply); return; }
        if (!q.auxTag || q.auxTag!=detailTicket_ || !detailEnsuring_ || q.epoch!=epoch_ ||
            q.session!=session_ || !active_ || resetChecking_ || !context_.get() ||
            !context_.get()->hasFocus()) {
            const auto reason=q.auxTag!=detailTicket_ ? DetailReason::StaleTicket : DetailReason::StaleEpoch;
            traceDetail("stale_discard",reason,-1,0,0,q.auxTag,detailTicket_);
            if (q.auxTag==detailTicket_) clearDetailFetch();
            return;
        }
        if (!detailEnsureSnapshotSeen_ || !latestSnapshotValid_ ||
            !coherentDetailCandidate(latestSnapshot_,detailImmediateRequested_) ||
            latestSnapshot_.ordinal!=detailExpectedOrdinal_ ||
            snapshotPageKey(latestSnapshot_)!=detailExpectedPageKey_ ||
            latestSnapshot_.preedit.utf8!=detailExpectedPreedit_) {
            traceDetail("retain",DetailReason::NoReply,-1,0,0,detailTicket_,detailTicket_);
            clearDetailFetch();
            return;
        }
        detailEnsureSent_=true; detailEnsuring_=false;
        traceDetail("ensure",DetailReason::EnsureComplete,-1,0,detailExpectedOrdinal_,detailTicket_,detailTicket_);
        // Release this transaction and let the already armed quiet reservation
        // finish; the reservation's timer hook then reads the read-only cache
        // without a second quiet interval.
        detailTicket_=0; detailExpectedOrdinal_=0; detailEnsureSnapshotSeen_=false;
        pendingDetail_=DetailData{};
        if (!detailQueryPending_) scheduleDetailRetry();
        return;
    }
    if (q.type==GetDetail) {
        if (!detailBridge_ || !detailBridge_->enabled()) return;
        // Worker transactions fan out snapshots for all live sessions. Those
        // are unrelated state notifications and must not invalidate the
        // detail-only feature or influence the requesting input context.
        // An authoritative snapshot for our own session can still arrive in
        // the same transaction; treat a closed candidate UI as a boundary and
        // invalidate this request before its late detail reply is evaluated.
        if (r.type==Snapshot) {
            if (r.session==session_ && q.session==session_ && q.epoch==epoch_ && active_ &&
                !resetChecking_ && q.auxTag==detailTicket_) {
                const bool current=coherentDetailCandidate(r.state,detailImmediateRequested_) &&
                    r.state.ordinal==detailExpectedOrdinal_ &&
                    snapshotPageKey(r.state)==detailExpectedPageKey_ &&
                    r.state.preedit.utf8==detailExpectedPreedit_;
                if (!r.state.focused) hideDetail(DetailReason::SnapshotUnfocused);
                else if (!current) hideDetail(DetailReason::SnapshotHidden);
                else { latestSnapshot_=r.state; latestSnapshotValid_=true; }
            }
            return;
        }
        if (r.session!=q.session) { failDetailClosed(DetailReason::ReplySessionMismatch); return; }
        if (r.type==Commit || r.type==Forward) { failDetailClosed(DetailReason::ReplySideEffect); return; }
        if (r.type==Error || (r.type==Done && r.code)) { failDetailClosed(DetailReason::WorkerError); return; }
        const int replyKind=r.type==DetailReply ? int(r.detail.kind) : -1;
        const uint32_t replyRequest=r.type==DetailReply ? r.request : 0;
        const uint32_t replyOrdinal=r.type==DetailReply ? r.detail.ordinal : 0;
        if (!q.auxTag || q.auxTag!=detailTicket_ || q.epoch!=epoch_ || q.session!=session_ ||
            !active_ || resetChecking_ || !context_.get() || !context_.get()->hasFocus()) {
            // A reply whose request was invalidated (key press, lookup, close
            // boundary, worker restart) must never display or resurrect a body.
            const auto reason=q.auxTag!=detailTicket_ ? DetailReason::StaleTicket : DetailReason::StaleEpoch;
            traceDetail("stale_discard",reason,replyKind,replyRequest,replyOrdinal,q.auxTag,detailTicket_);
            return;
        }
        if (r.type==DetailReply) {
            if (detailReplySeen_ || r.request==0) { failDetailClosed(DetailReason::DuplicateReply); return; }
            detailRequestId_=r.request; pendingDetail_=r.detail; detailReplySeen_=true;
            traceDetail("detail_reply",DetailReason::ReplyReceived,replyKind,replyRequest,replyOrdinal,
                        q.auxTag,detailTicket_);
            return;
        }
        if (r.type==Done) {
            if (detailReplySeen_ && r.request==detailRequestId_ && q.epoch==epoch_ && q.auxTag==detailTicket_) {
                    const bool snapshotCurrent=latestSnapshotValid_ &&
                    coherentDetailCandidate(latestSnapshot_,detailImmediateRequested_) &&
                    latestSnapshot_.ordinal==detailExpectedOrdinal_ &&
                    snapshotPageKey(latestSnapshot_)==detailExpectedPageKey_ &&
                    latestSnapshot_.preedit.utf8==detailExpectedPreedit_;
                if (snapshotCurrent &&
                    ((pendingDetail_.kind==0 && pendingDetail_.ordinal==0) ||
                     (pendingDetail_.kind==1 && pendingDetail_.ordinal==detailExpectedOrdinal_))) {
                    // Best-effort electronic dictionaries are an independent worker
                    // transaction. Older workers may simply return Done without a
                    // dictionary response; the valid homonym body remains displayable.
                    Request dictionaries{QueryDictionaries,session_,integers({2,detailExpectedOrdinal_}),epoch_};
                    dictionaries.auxTag=detailTicket_;
                    dictionaryQueryActive_=(latestSnapshot_.visible || detailImmediateRequested_) &&
                        client_.enqueue(std::move(dictionaries));
                    traceDictionary("issued",0,detailExpectedOrdinal_,0,0,0,detailTicket_);
                    if(!dictionaryQueryActive_) traceDictionary("fallback",0,detailExpectedOrdinal_,0,0,0,detailTicket_);
                    if(!dictionaryQueryActive_ && pendingDetail_.kind==1) {
                        detailBridge_->display(q.session,detailContextGeneration_,detailTicket_,pendingDetail_.ordinal,
                                                pendingDetail_.title.utf8,pendingDetail_.body.utf8,{},true,pendingDetail_.homonyms,false,preferredElectronicDictionary_);
                        detailDisplayed_=true; detailDisplayGeneration_=detailTicket_; detailDisplayOrdinal_=pendingDetail_.ordinal;
                        syncDetailAnchor();
                        detailDisplaySnapshot_=latestSnapshot_; detailDisplaySnapshotValid_=true;
                        detailDisplayDictionary_="homonym";
                        preferredElectronicDictionary_.clear();
                        retainDisplayedDictionaries({},true);
                        applyDetailSelection();
                    }
                    // Keep request identity until the optional dictionary transaction
                    // finishes; stale checks continue to use this ticket.
                    return;
                } else {
                    const auto reason=pendingDetail_.kind!=1 ? DetailReason::KindEmpty :
                        (pendingDetail_.ordinal!=detailExpectedOrdinal_ ? DetailReason::InvalidOrdinal :
                         DetailReason::SnapshotNotCurrent);
                    // No-detail/invalid candidates preserve the retained body.
                    // Before the first display this emits no frame at all.
                    traceDetail("retain",reason,pendingDetail_.kind,detailRequestId_,
                                pendingDetail_.ordinal,detailTicket_,detailTicket_);
                }
            } else {
                traceDetail("retain",DetailReason::NoReply,-1,r.request,0,detailTicket_,detailTicket_);
            }
            detailTicket_=0; detailExpectedOrdinal_=0; detailReplySeen_=false; pendingDetail_=DetailData{};
            detailImmediateRequested_=false; return;
        }
        failDetailClosed(DetailReason::UnexpectedReply); return;
    }
    if(q.type==QueryDictionaries) {
        if(!detailBridge_ || !detailBridge_->enabled()) {
            if(q.auxTag && q.auxTag==detailTicket_) preferredElectronicDictionary_.clear();
            return;
        }
        if(r.type==Snapshot) {
            if(r.session==session_ && q.session==session_ && q.epoch==epoch_ && q.auxTag==detailTicket_) {
                const bool current=coherentDetailCandidate(r.state,detailImmediateRequested_) &&
                    r.state.ordinal==detailExpectedOrdinal_ &&
                    snapshotPageKey(r.state)==detailExpectedPageKey_ &&
                    r.state.preedit.utf8==detailExpectedPreedit_;
                if(!r.state.focused) hideDetail(DetailReason::SnapshotUnfocused);
                else if(!current) hideDetail(DetailReason::SnapshotHidden);
                else { latestSnapshot_=r.state; latestSnapshotValid_=true; }
            }
            return;
        }
        const bool valid=q.auxTag && q.auxTag==detailTicket_ && q.epoch==epoch_ && q.session==session_ &&
            active_ && !resetChecking_ && context_.get() && context_.get()->hasFocus() &&
            latestSnapshotValid_ && coherentDetailCandidate(latestSnapshot_,detailImmediateRequested_) &&
            latestSnapshot_.ordinal==detailExpectedOrdinal_ &&
            snapshotPageKey(latestSnapshot_)==detailExpectedPageKey_ &&
            latestSnapshot_.preedit.utf8==detailExpectedPreedit_;
        auto displayPending=[&] {
            if(!valid) return;
            const bool hasDetail=pendingDetail_.kind==1 && pendingDetail_.ordinal==detailExpectedOrdinal_;
            const bool hasDictionaries=dictionaryReplySeen_ && pendingDictionaries_.ordinal==detailExpectedOrdinal_ &&
                !pendingDictionaries_.entries.empty();
            if(!hasDetail && !hasDictionaries) return;
            if(hasDictionaries && hasDetail)
                detailBridge_->display(session_,detailContextGeneration_,detailTicket_,detailExpectedOrdinal_,
                    pendingDetail_.title.utf8,pendingDetail_.body.utf8,pendingDictionaries_.entries,true,pendingDetail_.homonyms,false,preferredElectronicDictionary_);
            else if(hasDictionaries) {
                detailBridge_->display(session_,detailContextGeneration_,detailTicket_,detailExpectedOrdinal_,
                    pendingDictionaries_.title.utf8,{},pendingDictionaries_.entries,false,{},false,preferredElectronicDictionary_);
                auto selected=std::find_if(pendingDictionaries_.entries.begin(),pendingDictionaries_.entries.end(),
                    [&](const auto &entry){return entry.id.utf8==preferredElectronicDictionary_;});
                detailDisplayDictionary_=selected!=pendingDictionaries_.entries.end()
                    ? preferredElectronicDictionary_ : pendingDictionaries_.entries.front().id.utf8;
            } else {
                detailBridge_->display(session_,detailContextGeneration_,detailTicket_,detailExpectedOrdinal_,
                    pendingDetail_.title.utf8,pendingDetail_.body.utf8,{},true,pendingDetail_.homonyms);
                detailDisplayDictionary_="homonym";
            }
            if(hasDetail && hasDictionaries) {
                auto selected=std::find_if(pendingDictionaries_.entries.begin(),pendingDictionaries_.entries.end(),
                    [&](const auto &entry){return entry.id.utf8==preferredElectronicDictionary_;});
                detailDisplayDictionary_=selected!=pendingDictionaries_.entries.end()
                    ? preferredElectronicDictionary_ : "homonym";
            }
            if(hasDictionaries && hasDetail) retainDisplayedDictionaries(pendingDictionaries_.entries,true);
            else if(hasDictionaries) retainDisplayedDictionaries(pendingDictionaries_.entries,false);
            else retainDisplayedDictionaries({},true);
            detailDisplayed_=true; detailDisplayGeneration_=detailTicket_; detailDisplayOrdinal_=detailExpectedOrdinal_;
            preferredElectronicDictionary_.clear();
            syncDetailAnchor();
            detailDisplaySnapshot_=latestSnapshot_; detailDisplaySnapshotValid_=true;
            applyDetailSelection();
            lastCursorSample_.clear(); cursorSamples_=0;
            traceCursor("display",context_.get());
            traceDetail("display",DetailReason::Displayable,pendingDetail_.kind,detailRequestId_,
                        detailExpectedOrdinal_,detailTicket_,detailTicket_);
            detailTicket_=0; detailExpectedOrdinal_=0; detailReplySeen_=false; pendingDetail_=DetailData{};
            pendingDictionaries_=DictionariesData{}; dictionaryReplySeen_=false; dictionaryQueryActive_=false;
            detailImmediateRequested_=false;
        };
        if(!valid || r.session!=session_) {
            traceDictionary("stale",r.request,detailExpectedOrdinal_,0,
                            dictionaryReplySeen_ ? 1 : 0,r.code,detailTicket_);
            if(q.auxTag && q.auxTag==detailTicket_) preferredElectronicDictionary_.clear();
            dictionaryQueryActive_=false; return;
        }
        if(r.type==DictionariesReply) {
            if(!dictionaryReplySeen_ && r.request) {
                dictionaryRequestId_=r.request; pendingDictionaries_=r.dictionaries; dictionaryReplySeen_=true;
            }
            traceDictionary("reply",r.request,r.dictionaries.ordinal,
                            r.dictionaries.entries.size(),dictionaryReplySeen_ ? 1 : 0,0,detailTicket_);
            return;
        }
        if(r.type==Error) {
            traceDictionary("error",r.request,detailExpectedOrdinal_,0,
                            dictionaryReplySeen_ ? 1 : 0,r.code,detailTicket_);
            pendingDictionaries_=DictionariesData{}; dictionaryReplySeen_=false; return;
        }
        if(r.type==Done) {
            bool attached=true;
            if (!r.code && dictionaryReplySeen_ && !pendingAudioFailed_ &&
                (!pendingAudioRequestId_ || pendingAudioRequestId_==r.request) &&
                !(attached=pendingAudio_.attach(pendingDictionaries_.entries))) pendingAudioFailed_=true;
            if(traceDetail_) std::fprintf(stderr,"ATOK detail component=audio event=attach request=%u type=%u entries=%zu request_match=%d attach=%d failed=%d\n",
                r.request,q.type,pendingDictionaries_.entries.size(),!pendingAudioRequestId_ || pendingAudioRequestId_==r.request,attached,pendingAudioFailed_);
            pendingAudio_.clear(); pendingAudioRequestId_=0;
            // Missing/unsupported dictionaries are optional; a current homonym
            // result still opens the viewer.
            if(dictionaryReplySeen_ && dictionaryRequestId_!=r.request) {
                pendingDictionaries_=DictionariesData{}; dictionaryReplySeen_=false;
            }
            const bool replySeen=dictionaryReplySeen_ && dictionaryRequestId_==r.request;
            if (pendingAudioFailed_) {
                pendingAudioFailed_=false; dictionaryReplySeen_=false; pendingDictionaries_=DictionariesData{};
                detailTicket_=0; detailExpectedOrdinal_=0; detailReplySeen_=false; pendingDetail_=DetailData{};
                dictionaryQueryActive_=false; detailImmediateRequested_=false;
                preferredElectronicDictionary_.clear(); return;
            }
            const bool hasDictionaryEntries=replySeen &&
                pendingDictionaries_.ordinal==detailExpectedOrdinal_ &&
                !pendingDictionaries_.entries.empty();
            const size_t dictionaryEntries=replySeen ? pendingDictionaries_.entries.size() : 0;
            // displayPending() consumes the ticket and expected ordinal.
            const uint32_t expectedOrdinal=detailExpectedOrdinal_;
            const uint64_t ticket=detailTicket_;
            traceDictionary("done",r.request,expectedOrdinal,
                            dictionaryEntries,replySeen ? 1 : 0,r.code,ticket);
            if(!replySeen)
                traceDictionary("reply_missing",r.request,expectedOrdinal,0,0,r.code,ticket);
            const bool displayedBefore=detailDisplayed_;
            displayPending();
            if(!displayedBefore && detailDisplayed_)
                traceDictionary(hasDictionaryEntries ? "display" : "fallback",
                                r.request,expectedOrdinal,
                                hasDictionaryEntries ? dictionaryEntries : 0,
                                replySeen ? 1 : 0,r.code,ticket);
            if(!detailDisplayed_) {
                detailTicket_=0; detailExpectedOrdinal_=0; detailReplySeen_=false; pendingDetail_=DetailData{};
                pendingDictionaries_=DictionariesData{}; dictionaryQueryActive_=false; detailImmediateRequested_=false;
                preferredElectronicDictionary_.clear();
            }
            return;
        }
        return;
    }
    if(q.type==SearchDictionary) {
        if(!detailBridge_ || !detailBridge_->enabled()) { clearDictionarySearch(); return; }
        const bool ticketMatches=dictionarySearchPending_ && q.auxTag && q.auxTag==dictionarySearchTicket_ &&
            q.epoch==dictionarySearchEpoch_ && q.session==dictionarySearchSession_;
        if(r.type==Snapshot) {
            // Only this transaction's own lifecycle snapshot may close the
            // window; unrelated session snapshots are ignored.
            if(ticketMatches && r.session==session_ && epoch_==dictionarySearchEpoch_ && active_ &&
               !resetChecking_ && context_.get() && context_.get()->hasFocus()) {
                if(!r.state.visible || r.state.candidates.empty()) hideDetail(DetailReason::SnapshotHidden);
                else if(!r.state.focused) hideDetail(DetailReason::SnapshotUnfocused);
            }
            return;
        }
        if(!ticketMatches) {
            // A newer input/lookup/hide/focus boundary already dropped this
            // traversal. A late reply is metadata only and never resurrects.
            traceDictionary("nav_stale",r.request,dictionarySearchOrdinal_,0,
                            dictionarySearchReplySeen_?1:0,r.code,0);
            return;
        }
        if(r.type==Commit || r.type==Forward) { failDetailClosed(DetailReason::ReplySideEffect); return; }
        if(r.type==Error) {
            traceDictionary("nav_error",r.request,dictionarySearchOrdinal_,0,
                            dictionarySearchReplySeen_?1:0,r.code,dictionarySearchTicket_);
            sendNavigationCancel();
            clearDictionarySearch();
            return;
        }
        if(r.type==DictionarySearchReply) {
            if(dictionarySearchReplySeen_ || !r.request) { clearDictionarySearch(); return; }
            dictionarySearchRequestId_=r.request;
            dictionarySearchReplyOrdinal_=r.dictionarySearch.ordinal;
            dictionarySearchReplySeen_=true;
            pendingDictionarySearchHeadword_=r.dictionarySearch.headword;
            pendingDictionarySearchEntry_=r.dictionarySearch.entry;
            if (pendingAudioRequestId_ && pendingAudioRequestId_!=r.request) pendingAudioFailed_=true;
            traceDictionary("nav_reply",r.request,r.dictionarySearch.ordinal,1,1,0,dictionarySearchTicket_);
            return;
        }
        if(r.type==Done) {
            if (!r.code && dictionarySearchReplySeen_ && !pendingAudioFailed_ &&
                (!pendingAudioRequestId_ || pendingAudioRequestId_==r.request)) {
                std::vector<DictionaryEntry> entries{pendingDictionarySearchEntry_};
                if (!pendingAudio_.attach(entries)) pendingAudioFailed_=true;
                else if (!entries.empty()) pendingDictionarySearchEntry_=std::move(entries.front());
            }
            pendingAudio_.clear(); pendingAudioRequestId_=0;
            if (pendingAudioFailed_) {
                pendingAudioFailed_=false; sendNavigationCancel(); clearDictionarySearch(); return;
            }
            const bool ok=dictionarySearchReplySeen_ && r.request==dictionarySearchRequestId_ && r.code==0;
            // Re-validate the displayed identity after the worker transaction;
            // input/focus changes during the round trip drop the result.
            const bool current=session_==dictionarySearchSession_ && epoch_==dictionarySearchEpoch_ &&
                detailContextGeneration_==dictionarySearchContextGeneration_ &&
                detailDisplayGeneration_==dictionarySearchGeneration_ &&
                detailDisplayed_ && active_ && !resetChecking_ && context_.get() && context_.get()->hasFocus() &&
                latestSnapshotValid_ && latestSnapshot_.visible && latestSnapshot_.focused &&
                latestSnapshot_.ordinal==dictionarySearchOrdinal_;
            if(!ok || !current) {
                traceDictionary("nav_drop",r.request,dictionarySearchOrdinal_,0,ok?1:0,r.code,dictionarySearchTicket_);
                if(!ok) sendNavigationCancel();
                clearDictionarySearch();
                return;
            }
            const auto &entry=pendingDictionarySearchEntry_;
            const bool miss=entry.id.utf8.empty();
            const bool echo=pendingDictionarySearchHeadword_.utf8==dictionarySearchWord_;
            const bool ordinalOk=dictionarySearchReplyOrdinal_==dictionarySearchOrdinal_;
            const bool entryOk=miss ? (entry.name.utf8.empty() && entry.body.utf8.empty()) :
                canonicalElectronicDictionaryId(entry.id.utf8);
            if(!echo || !ordinalOk || !entryOk) {
                traceDictionary("nav_invalid",r.request,dictionarySearchOrdinal_,0,1,0,dictionarySearchTicket_);
                sendNavigationCancel();
                clearDictionarySearch();
                return;
            }
            DetailNavigationResult result;
            result.token=dictionarySearchToken_;
            result.requestToken=dictionarySearchRequestToken_;
            result.session=dictionarySearchSession_;
            result.contextGeneration=dictionarySearchContextGeneration_;
            result.compositionGeneration=dictionarySearchGeneration_;
            result.ordinal=dictionarySearchOrdinal_;
            result.dictionaryId=dictionarySearchSourceId_;
            result.word=dictionarySearchWord_;
            result.miss=miss;
            if(!miss) { result.id=entry.id.utf8; result.name=entry.name.utf8; result.body=entry.body.utf8; result.resources=entry.resources; }
            const bool sent=detailBridge_->navigationResult(result);
            traceDictionary(miss?"nav_miss":"nav_hit",r.request,dictionarySearchOrdinal_,
                            miss?0:1,1,0,dictionarySearchTicket_);
            if(sent && !miss) {
                // The resolved tab becomes selectable for a further traversal;
                // the engine never re-queries by itself.
                detailDisplayDictionary_=entry.id.utf8;
                if(std::find(detailDisplayDictionaryIds_.begin(),detailDisplayDictionaryIds_.end(),entry.id.utf8)==
                   detailDisplayDictionaryIds_.end())
                    detailDisplayDictionaryIds_.push_back(entry.id.utf8);
            }
            clearDictionarySearch();
            return;
        }
        return;
    }
    if (auxService_ && auxService_->onReply(q,r)) return;
    if (q.inputModeQuery && r.type==AuxReply) {
        if (q.epoch!=epoch_ || resetChecking_ || !active_ || q.session!=session_) return;
        if (modeReplySeen_) { client_.abort("duplicate input mode AUX reply"); return; }
        modeReplyBytes_=r.opaqueBytes; modeReplySeen_=true; return;
    }
    if (q.characterTypeQuery && r.type==AuxReply) {
        if (q.epoch!=epoch_ || resetChecking_ || !active_ || q.session!=session_) return;
        if (characterTypeReplySeen_) { client_.abort("duplicate character type AUX reply"); return; }
        characterTypeReplyBytes_=r.opaqueBytes; characterTypeReplySeen_=true; return;
    }
    if (r.type==AuxReply) { client_.abort("unexpected AUX reply outside a routed GUI request"); return; }
    if (r.type==Done && r.code) { if(q.type==Key){keyActionSnapshotPending_=false;keyActionSnapshot_.windowActions.clear();keyActionHideQuerySnapshotValid_=false;} client_.abort("worker rejected request"); return; }
    if (!session_ || r.session!=session_) return; // A destroyed context must never receive late output.
    if (r.type==Snapshot && q.type!=QueryExplain && explainDisplayed_ &&
        (!r.state.focused || !sameSnapshotIdentity(explainExpectedSnapshot_,r.state))) {
        explainQueryPending_=false;
        closeExplainPane("snapshot_changed");
    }
    if (r.type==Snapshot) compositionActive_=!r.state.preedit.utf8.empty() || r.state.visible;
    if(r.type==Snapshot && q.type==Key && r.session==q.session && q.epoch==epoch_ && q.session==session_) {
        if (latestSnapshotValid_) {
            keyActionPreviousSnapshot_=latestSnapshot_;
            keyActionPreviousSnapshotValid_=true;
        } else if (keyActionSnapshot_.focused && keyActionSnapshotSession_==q.session &&
                   keyActionSnapshotEpoch_==q.epoch) {
            // A preceding hidden/empty KEY snapshot is intentionally not kept
            // as latestSnapshot_ by the close path. It is still the relevant
            // comparison point for this next KEY's candidate identity.
            keyActionPreviousSnapshot_=keyActionSnapshot_;
            keyActionPreviousSnapshotValid_=true;
        } else {
            keyActionPreviousSnapshotValid_=false;
        }
        keyActionSnapshot_=r.state; keyActionSnapshotPending_=true;
        keyActionSnapshotSession_=q.session; keyActionSnapshotEpoch_=q.epoch;
    }
    auto *ic=context_.get();
    if (r.type==Snapshot && r.session==session_ && q.epoch==epoch_ && !resetChecking_ && active_) {
        const bool retainedHiddenHeartbeat=detailDisplayed_ && detailDisplaySnapshotValid_ &&
            !detailDisplaySnapshot_.visible && !r.state.visible &&
            sameDisplayedDetailIdentity(detailDisplaySnapshot_,r.state,detailDisplayCurrentSpan_);
        // Hidden heartbeat snapshots normally close the window when conversion
        // identity changes. Only the exact hidden identity captured at display
        // time is retained. A visible snapshot with an empty candidate list is
        // the same user-visible closed state as visible=0 (the protocol permits
        // it). Ordinary visible snapshots keep the retained body until a new
        // valid detail replaces it; kind=0 does not close it.
        if (!r.state.visible || r.state.candidates.empty()) {
            const bool hiddenConversion=!r.state.visible && !r.state.preedit.utf8.empty() &&
                coherentDetailCandidate(r.state,true);
            // A completed conversion can have no candidate page at all. Keep
            // only an authenticated, focused all-current span snapshot for the
            // subsequent explicit End span query. A displayed span survives only
            // the exact identity check above; all other cases close/invalidate.
            const bool hiddenCurrentSpan=!r.state.visible && coherentCurrentSpan(r.state);
            if (retainedHiddenHeartbeat) {
                if(q.type==State) traceDetail("retain",DetailReason::HiddenHeartbeat);
                latestSnapshot_=r.state;
                latestSnapshotValid_=true;
            } else {
                hideDetail(DetailReason::SnapshotHidden);
                if (hiddenConversion || hiddenCurrentSpan) { latestSnapshot_=r.state; latestSnapshotValid_=true; }
            }
        }
        else if (!r.state.focused) hideDetail(DetailReason::SnapshotUnfocused);
    }
    if (q.internal && q.type==Focus) {
        if (r.type!=Snapshot && r.type!=Done) client_.abort("unexpected output during reset focus barrier");
        return;
    }
    if (q.internal && resetChecking_ && (q.type==State || (resetCancel_ && q.type==Key))) {
        if (r.type==Snapshot) {
            if (resetSawState_ || !r.state.focused) {
                client_.abort("reset requires one focused LE snapshot"); return;
            }
            resetSawState_=true;
            resetEmpty_=r.state.preedit.utf8.empty() && !r.state.visible;
            if (resetCancel_ && !resetEmpty_) {
                client_.abort("internal Escape did not clear LE composition");
                return;
            }
            return;
        }
        if (r.type==Done) {
            if (!resetSawState_) { client_.abort("reset transaction missing LE snapshot"); return; }
            if (!resetEmpty_) {
                resetCancel_=true; resetSawState_=false;
                client_.enqueue({Key,session_,integers({27,0xff1b,0}),0,true});
                return;
            }
            resetChecking_=false;
            clearPanel();
            if (handoffCancel_) {
                if (active_) {
                    handoffCancel_=false;
                    client_.enqueue({Focus,session_,integers({1}),epoch_});
                } else client_.enqueue({Focus,session_,integers({0}),epoch_});
                return;
            }
            client_.enqueue({Focus,session_,integers({active_ ? 1u : 0u}),epoch_});
            if (modeReadbackEnabled() && active_ && !modeKnown_ && !modeQueryPending_ &&
                !(auxService_ && auxService_->savePending())) {
                Request q{AuxGet,session_,modeQueryPayload(),epoch_}; q.inputModeQuery=true;
                modeQueryPending_=client_.enqueue(std::move(q)); modeReplySeen_=false; queriedMode_=-1;
                if (!modeQueryPending_) { client_.abort("could not queue post-reset input mode query"); return; }
            } else if (modeReadbackEnabled() && active_ && modeKnown_ && !characterTypeKnown_ &&
                       !characterTypeQueryPending_ && !characterTypeFailed_ &&
                       !(auxService_ && auxService_->savePending())) {
                Request q{AuxGet,session_,characterTypeQueryPayload(),epoch_}; q.characterTypeQuery=true;
                characterTypeQueryPending_=client_.enqueueAhead(std::move(q)); characterTypeReplySeen_=false; characterTypeReplyBytes_.clear();
                if (!characterTypeQueryPending_) { client_.abort("could not queue post-reset character type query"); return; }
            }
            if (active_) refreshDetailSettings();
            FCITX_INFO() << "ATOK reset confirmed empty LE state; connection retained; cancelled=" << resetCancel_;
            resetCancel_=false;
            if (modeQueryPending_ || characterTypeQueryPending_ || characterTypeFailed_ || detailSettingsPending_ || (auxService_ && auxService_->savePending())) return;
            auto deferred=std::move(deferredKeys_); deferredKeys_.clear();
            for (const auto &key:deferred) {
                if (!client_.alive()) break;
                dispatchDeferredKey(key);
            }
            return;
        }
        client_.abort("unexpected output during reset STATE validation");
        return;
    }
    if (q.type==State && r.type==Snapshot && predictionVisible_) {
        if (r.session==session_ && q.session==session_ && q.epoch==epoch_ && active_ && !failed_ &&
            !resetChecking_ && context_.get() && context_.get()->hasFocus() &&
            sameSnapshotIdentity(predictionSnapshot_,r.state)) {
            // Heartbeats may repeat the exact state which authenticated this
            // one-shot prediction. Preserve its panel without refreshing the
            // ticket or issuing another prediction query.
            latestSnapshot_=r.state; latestSnapshotValid_=true;
            return;
        }
        clearPrediction();
    }
    if (r.type==Done) {
        if(q.type==Key) {
            if(explainKeyClosePending_) {
                explainKeyClosePending_=false;
                if(!r.code && keyActionSnapshotPending_ && q.epoch==epoch_ &&
                   sameSnapshotIdentity(explainExpectedSnapshot_,keyActionSnapshot_)) {
                    /* The notification KEY can leave conversion identity
                     * unchanged; keep the independent ExplainView scope alive. */
                } else closeExplainPane("input_changed");
            }
            if(!r.code && keyActionSnapshotPending_ && q.epoch==epoch_ && q.session==session_ &&
               active_ && !resetChecking_ && ic && ic->hasFocus() && keyActionSnapshot_.focused) {
                auto actions=std::move(keyActionSnapshot_.windowActions);
                bool showRequested=false;
                for(const auto &action:actions) {
                    traceDetail("window_action",DetailReason::KeyPress,static_cast<int>(action.kind),action.origin,
                                action.family,action.sequence,detailTicket_);
                    if(action.origin!=1 || action.sequence<=lastWindowActionSequence_) continue;
                    lastWindowActionSequence_=action.sequence;
                    if(detailMode_!=DetailMode::Manual && detailMode_!=DetailMode::Automatic) continue;
                    if(action.kind==3) {
                        // A product HIDE is a detail-window close. It must not
                        // keep the independent explanation feature disabled by
                        // an earlier optional-query failure: the same KEY still
                        // owns one fresh q25 attempt.
                        explainDisabled_=false;
                        // A product HIDE can accompany the first visible
                        // snapshot for a newly selected candidate.  That closes
                        // the old window, but must not discard the authenticated
                        // snapshot needed by the automatic first-display path.
                        // A HIDE for the same conversion identity remains an
                        // explicit close and is never reopened.
                        const bool newCandidate=keyActionPreviousSnapshotValid_ &&
                            coherentDetailCandidate(keyActionSnapshot_,false) &&
                            (!coherentDetailCandidate(keyActionPreviousSnapshot_,true) ||
                             keyActionPreviousSnapshot_.preedit.utf8!=keyActionSnapshot_.preedit.utf8 ||
                             keyActionPreviousSnapshot_.ordinal!=keyActionSnapshot_.ordinal ||
                             snapshotPageKey(keyActionPreviousSnapshot_)!=snapshotPageKey(keyActionSnapshot_));
                        const auto authenticated=keyActionSnapshot_;
                        hideDetail(DetailReason::SnapshotHidden);
                        if(newCandidate) {
                            latestSnapshot_=authenticated; latestSnapshotValid_=true;
                        } else {
                            // The HIDE closes the viewer. The same KEY's snapshot
                            // remains the authority for the independent q23/q25
                            // queries, evaluated after detail handling so this
                            // close cannot auto-reopen the window.
                            keyActionHideQuerySnapshot_=authenticated;
                            keyActionHideQuerySnapshotValid_=true;
                        }
                        continue;
                    }
                    if(action.kind==2) {
                        keyActionHideQuerySnapshotValid_=false;
                        traceDetail("window_next_gate",DetailReason::KeyPress,detailDisplayed_?1:0,
                                    detailDisplaySnapshotValid_?1u:0u,detailDisplayOrdinal_,action.sequence,detailTicket_);
                        if(detailDisplayed_ && detailBridge_ && detailDisplaySnapshotValid_ &&
                           sameSnapshotIdentity(detailDisplaySnapshot_,keyActionSnapshot_))
                            detailBridge_->next(session_,detailContextGeneration_,detailDisplayGeneration_,detailDisplayOrdinal_,detailDisplayDictionary_,detailDisplayCurrentSpan_);
                        continue;
                    }
                    if(action.kind==1) {
                        keyActionHideQuerySnapshotValid_=false;
                        // A live snapshot already shown by this producer: the
                        // SHOW notification selects its tab instead of being
                        // discarded or re-fetched.
                        if(detailDisplayed_ && detailBridge_ && detailBridge_->enabled() &&
                           detailDisplaySnapshotValid_ &&
                           sameSnapshotIdentity(detailDisplaySnapshot_,keyActionSnapshot_)) {
                            const auto selected=std::find(detailDisplayDictionaryIds_.begin(),detailDisplayDictionaryIds_.end(),
                                                          action.selectedDictionaryId);
                            const auto targetDictionaryId=selected!=detailDisplayDictionaryIds_.end()
                                ? action.selectedDictionaryId : std::string{};
                            detailBridge_->selectDetail(session_,detailContextGeneration_,
                                detailDisplayGeneration_,detailDisplayOrdinal_,detailDisplayDictionary_,
                                detailDisplayCurrentSpan_,action.family,targetDictionaryId);
                            continue;
                        }
                        if(detailDisplayed_ || !detailBridge_ || !detailBridge_->enabled() ||
                           !(coherentDetailCandidate(keyActionSnapshot_,true) ||
                             (!keyActionSnapshot_.visible && coherentCurrentSpan(keyActionSnapshot_)))) continue;
                        if(showRequested) {
                            if(!action.selectedDictionaryId.empty()) preferredElectronicDictionary_=action.selectedDictionaryId;
                            requestDetailSelection(action.family,action.selectedDictionaryId,keyActionSnapshot_);
                            continue;
                        }
                        showRequested=true;
                        preferredElectronicDictionary_=action.selectedDictionaryId;
                        latestSnapshot_=keyActionSnapshot_; latestSnapshotValid_=true;
                        detailImmediateRequested_=true;
                        if(!keyActionSnapshot_.visible && coherentCurrentSpan(keyActionSnapshot_)) {
                            const SnapshotData authenticatedSpan=keyActionSnapshot_;
                            clearDetailFetch(); latestSnapshot_=authenticatedSpan; latestSnapshotValid_=true;
                            detailCurrentSpanPending_=true; detailSpanSnapshotSeen_=false; detailSpanReplySeen_=false;
                            detailSpanExpectedPreedit_=latestSnapshot_.preedit.utf8;
                            detailSpanExpectedCaret_=latestSnapshot_.cursor;
                            detailSpanInputGeneration_=dictionaryAvailabilityInputGeneration_;
                            detailTicket_=++compositionGeneration_; detailContextGeneration_=epoch_;
                            Request span{QueryCurrentSpan,session_,integers({1}),epoch_}; span.auxTag=detailTicket_;
                            if(!client_.enqueue(std::move(span))) clearDetailFetch();
                        } else {
                            if(!detailQueryPending_) scheduleDetailRetry();
                            if(detailQueryTimer_) { detailQueryTimer_->setTime(fcitx::now(CLOCK_MONOTONIC)); detailQueryTimer_->setOneShot(); }
                        }
                        if(detailCurrentSpanPending_ || detailQueryPending_)
                            requestDetailSelection(action.family,action.selectedDictionaryId,keyActionSnapshot_);
                    }
                }
            }
            keyActionSnapshotPending_=false; keyActionSnapshot_.windowActions.clear();
            keyActionPreviousSnapshotValid_=false;
        }
        // A key accepted just before focus-out can produce a composition only
        // when its serialized reply reaches the client. If focus-out's
        // FOCUS=0 was already queued, re-enter the verified cancellation path
        // here rather than mistaking that barrier for an empty handoff.
        if (q.type==Focus && !active_ && q.payload.size()==4 &&
            u32(q.payload.data())==0 && compositionActive_ && ic &&
            !ic->capabilityFlags().test(fcitx::CapabilityFlag::Preedit) && created_ &&
            !resetChecking_ && client_.alive() && !modeQueryPending_ &&
            !(auxService_ && auxService_->savePending())) {
            handoffCancel_=true; resetChecking_=true; resetEmpty_=false;
            resetCancel_=false; resetSawState_=false;
            client_.enqueue({Focus,session_,integers({1}),0,true});
            client_.enqueue({State,session_,{},0,true});
            return;
        }
        if (q.type==Focus && !active_ && !compositionActive_ && q.payload.size()==4 &&
            u32(q.payload.data())==0 && created_ && client_.alive() &&
            !resetChecking_ && !modeQueryPending_ && !(auxService_ && auxService_->savePending())) {
            handoffReady_=true;
            handoffCancel_=false;
            if (auto *target=pendingHandoffTarget_.get(); target && target->hasFocus()) {
                if(explainDisplayed_) closeExplainPane("context_change");
                explainQueryPending_=false; explainAppliedRevision_=0; explainAppliedSession_=0;
                hideDetail(DetailReason::ContextChange);
                ++epoch_; ++candidateGeneration_; candidatesVisible_=false;
                context_.unwatch(); context_=target->watch(); pendingHandoffTarget_.unwatch();
                handoffReady_=false; keys_.clear(); nativeForwardedCodes_.clear(); compositionActive_=false;
                active_=true;
                client_.enqueue({Focus,session_,integers({1}),epoch_});
                refreshDetailSettings();
            } else pendingHandoffTarget_.unwatch();
        }
        if (q.type==Create) { created_=true; drainDeferredKeysIfReady(); }
        if (q.type==Key && !keys_.empty()) keys_.pop_front();
        if (q.inputModeQuery) {
            if (q.epoch!=epoch_ || resetChecking_ || !active_ || !ic || !ic->hasFocus() || q.session!=session_) {
                modeQueryPending_=false; modeKnown_=false; return;
            }
            if (!modeReplySeen_ || !decodeInputMode(modeReplyBytes_,queriedMode_) ||
                (queriedMode_!=0 && queriedMode_!=1)) { client_.abort("input mode query missing valid LE AUX reply"); return; }
            modeReplyBytes_.clear();
            kanaMode_=queriedMode_==1; modeKnown_=true; modeQueryPending_=false;
            characterTypeKnown_=false; characterTypeFailed_=false;
            Request character{AuxGet,session_,characterTypeQueryPayload(),epoch_}; character.characterTypeQuery=true;
            characterTypeQueryPending_=client_.enqueueAhead(std::move(character)); characterTypeReplySeen_=false; characterTypeReplyBytes_.clear();
            if (!characterTypeQueryPending_) { client_.abort("could not queue character type readback"); return; }
        }
        if (q.characterTypeQuery) {
            if (q.epoch!=epoch_ || resetChecking_ || !active_ || !ic || !ic->hasFocus() || q.session!=session_) {
                characterTypeQueryPending_=false; return;
            }
            bool alphabet=false;
            if (!characterTypeReplySeen_ || !decodeCharacterType(characterTypeReplyBytes_,1,alphabet)) {
                characterTypeQueryPending_=false; characterTypeFailed_=true; deferredKeys_.clear();
                client_.abort("character type query missing valid LE AUX reply");
                return;
            }
            characterTypeReplyBytes_.clear(); alphabetCharacterType_=alphabet; characterTypeKnown_=true;
            characterTypeQueryPending_=false;
        }
        if (q.inputModeQuery || q.characterTypeQuery) drainDeferredKeysIfReady();
        maybeQueryDetail(q);
        // A HIDE notification belongs to the detail window only. Restore the
        // authenticated snapshot after detail handling, before the optional
        // correction/explanation queries, so Home/q23 tooltips are not
        // suppressed by the close. Same-identity HIDE never reaches the
        // detail auto-open path above.
        if (keyActionHideQuerySnapshotValid_) {
            keyActionHideQuerySnapshotValid_=false;
            if (q.epoch==epoch_ && q.session==session_ && active_ && !resetChecking_ &&
                ic && ic->hasFocus() && keyActionHideQuerySnapshot_.focused) {
                latestSnapshot_=keyActionHideQuerySnapshot_;
                latestSnapshotValid_=true;
            }
        }
        maybeQueryPrediction(q);
        maybeQueryExplain(q);
        if (!detailSettingsAttempted_ && !detailSettingsPending_ && !compositionActive_)
            queueDetailSettingsProbe();
        return;
    }
    if (r.type==Forward) {
        if (q.type!=Key || q.session!=session_ || keys_.empty()) {
            client_.abort("unexpected FORWARD without pending KEY"); return;
        }
        if (keys_.front().forwarded || keys_.front().wire!=r.key) {
            client_.abort("unexpected FORWARD key mismatch"); return;
        }
        auto &key=keys_.front(); key.forwarded=true;
        if (ic && q.epoch==epoch_ && !resetChecking_ && active_ && ic->hasFocus()) forwardRawKey(ic,key.raw,false,key.time);
    } else if (r.type==Commit) {
        if (traceLifecycle_ && (q.epoch!=epoch_ || resetChecking_))
            FCITX_INFO() << "ATOK discarded stale COMMIT session=" << q.session << " epoch=" << q.epoch;
        if (ic && q.epoch==epoch_ && !resetChecking_ && active_ && ic->hasFocus()) {
            clearPrediction(); ic->commitString(r.text.utf8);
            // Commit is a genuine close boundary.  Moving between candidates
            // never reaches here.
            hideDetail(DetailReason::Commit);
        }
    } else if (r.type==Snapshot && q.epoch==epoch_ && !resetChecking_ && ic && active_ && ic->hasFocus() && r.state.focused) {
        if (q.type!=State) {
            latestSnapshot_=r.state; latestSnapshotValid_=true;
            // A schema-1/flagless snapshot rebuilds the candidate list without
            // the electronic marker. Do not let the page dedupe suppress the
            // fresh availability read that restores it.
            if (r.state.detailFlags.empty() && !r.state.candidates.empty())
                dictionaryAvailabilityLastPage_.clear();
        }
        fcitx::Text text;
        if (!r.state.preedit.utf8.empty()) {
            auto &state=r.state;
            for (size_t first=0;first<state.feedback.size();) {
                size_t end=first+1;
                while (end<state.feedback.size() && state.feedback[end]==state.feedback[first]) ++end;
                fcitx::TextFormatFlags flags(fcitx::TextFormatFlag::DontCommit);
                if (state.feedback[first]&1) flags|=fcitx::TextFormatFlag::HighLight;
                if (state.feedback[first]&2) flags|=fcitx::TextFormatFlag::Underline;
                text.append(state.preedit.utf8.substr(state.preedit.offsets[first],
                    state.preedit.offsets[end]-state.preedit.offsets[first]),flags);
                first=end;
            }
            text.setCursor(r.state.cursor);
        }
        if (ic->capabilityFlags().test(fcitx::CapabilityFlag::Preedit)) {
            ic->inputPanel().setPreedit(fcitx::Text());
            ic->inputPanel().setClientPreedit(text);
        } else {
            ic->inputPanel().setClientPreedit(fcitx::Text());
            ic->inputPanel().setPreedit(text);
        }
        showCandidates(r.state);
        ic->updatePreedit(); ic->updateUserInterface(fcitx::UserInterfaceComponent::InputPanel);
        if(q.type!=State) requestDictionaryAvailability();
    }
}
} // namespace atok
