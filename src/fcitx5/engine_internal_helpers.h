#ifndef ATOK_FCITX_ENGINE_DETAIL_HELPERS_H
#define ATOK_FCITX_ENGINE_DETAIL_HELPERS_H
// Pure predicates shared by the Engine's detail/settings reply handlers.
// They are header-inline so the .cpp split does not introduce a second copy
// of the candidate/detail identity rules.
#include "protocol.h"
#include "kana_save_policy.h"
#include "candidate_key_labels.h"
#include <fcitx/candidatelist.h>
#include <fcitx-utils/utf8.h>
#include <functional>
#include <memory>
#include <algorithm>
#include <initializer_list>
#include <string>
#include <vector>

namespace atok {
namespace detail_internal {

// Canonical exported electronic-dictionary identity: "electronic:" followed by
// one decimal slot digit (the worker currently assigns 0..9 from the
// dictionary path, never from a slot index).
inline bool canonicalElectronicDictionaryId(const std::string &id) {
    static const std::string prefix="electronic:";
    if(id.size()!=prefix.size()+1 || id.rfind(prefix,0)!=0) return false;
    const char digit=id.back();
    return digit>='0' && digit<='9';
}
inline std::string snapshotPageKey(const SnapshotData &state) {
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
inline bool coherentDetailCandidate(const SnapshotData &state, bool hiddenEnd) {
    if (!state.focused || !state.ordinal || state.ordinal>state.total || state.ordinal>65535 ||
        state.candidates.empty() || state.candidates.size()>9 || state.pageOrdinal<1 ||
        state.pageOrdinal>state.candidates.size() || state.pageStart+state.pageOrdinal!=state.ordinal ||
        state.pageStart+state.candidates.size()>state.total) return false;
    return state.visible || (hiddenEnd && !state.preedit.utf8.empty());
}
inline bool coherentCurrentSpan(const SnapshotData &state) {
    if (!state.focused || state.visible || state.total || state.ordinal || state.pageOrdinal || state.pageStart ||
        !state.candidates.empty() || state.preedit.utf8.empty() || state.feedback.size()+1!=state.preedit.offsets.size()) return false;
    return std::all_of(state.feedback.begin(),state.feedback.end(),[](uint32_t value){ return value==1; });
}
// The correction chips measured on 2026-10-27/28 accompany a preedit whose
// feedback is a leading reverse run followed by underlined text (for example
// 111222... or 112222...). Do not treat arbitrary mixtures/decorations as a
// correction query opportunity. Ordinary abbreviation prediction keeps its
// original all-underline gate below.
inline bool measuredCorrectionFeedback(const std::vector<uint32_t> &feedback) {
    if (feedback.size()<2 || feedback.front()!=1) return false;
    size_t i=0;
    while (i<feedback.size() && feedback[i]==1) ++i;
    if (i==feedback.size()) return false;
    for (;i<feedback.size();++i) if (feedback[i]!=2) return false;
    return true;
}
inline bool coherentCorrectionSpan(const SnapshotData &state) {
    return state.focused && !state.visible && !state.total && !state.ordinal &&
        !state.pageOrdinal && !state.pageStart && state.candidates.empty() &&
        !state.preedit.utf8.empty() && state.feedback.size()+1==state.preedit.offsets.size() &&
        measuredCorrectionFeedback(state.feedback);
}
inline std::string correctionLookupPrefix(const SnapshotData &state) {
    if (!coherentCorrectionSpan(state)) return {};
    size_t units=0;
    while (units<state.feedback.size() && state.feedback[units]==1) ++units;
    const int begin=state.preedit.offsets.front(), end=state.preedit.offsets[units];
    if (begin<0 || end<begin || static_cast<size_t>(end)>state.preedit.utf8.size()) return {};
    return state.preedit.utf8.substr(static_cast<size_t>(begin),static_cast<size_t>(end-begin));
}
inline bool sameDisplayedDetailIdentity(const SnapshotData &shown, const SnapshotData &heartbeat, bool currentSpan) {
    // Hidden heartbeat STATE snapshots may repeat the conversion behind an
    // explicitly requested detail window. The caller permits retention only
    // when both the displayed snapshot and heartbeat are hidden.
    const bool sameCommon=shown.focused && heartbeat.focused && shown.visible==heartbeat.visible &&
        shown.preedit.utf8==heartbeat.preedit.utf8 && shown.cursor==heartbeat.cursor &&
        shown.feedback==heartbeat.feedback && shown.detailFlags==heartbeat.detailFlags;
    const bool sameCandidate=sameCommon && coherentDetailCandidate(shown,true) &&
        coherentDetailCandidate(heartbeat,true) && shown.ordinal==heartbeat.ordinal &&
        snapshotPageKey(shown)==snapshotPageKey(heartbeat);
    const bool sameSpan=sameCommon &&
        ((coherentCurrentSpan(shown) && coherentCurrentSpan(heartbeat)) ||
         (coherentCorrectionSpan(shown) && coherentCorrectionSpan(heartbeat)));
    return currentSpan ? sameSpan : sameCandidate;
}
inline bool sameSnapshotIdentity(const SnapshotData &a,const SnapshotData &b) {
    if(a.focused!=b.focused || a.visible!=b.visible || a.total!=b.total || a.ordinal!=b.ordinal ||
       a.pageOrdinal!=b.pageOrdinal || a.pageStart!=b.pageStart || a.cursor!=b.cursor ||
       a.preedit.utf8!=b.preedit.utf8 || a.feedback!=b.feedback || a.detailFlags!=b.detailFlags ||
       a.candidates.size()!=b.candidates.size() || a.comments.size()!=b.comments.size()) return false;
    for(size_t i=0;i<a.candidates.size();++i) if(a.candidates[i].utf8!=b.candidates[i].utf8) return false;
    for(size_t i=0;i<a.comments.size();++i) if(a.comments[i].utf8!=b.comments[i].utf8) return false;
    return true;
}

// Read-only settings / character-type query payloads. They are pure wire
// builders and decoders, shared by the engine entry points and the reply
// handlers without depending on Engine instance state.
inline bool decodeInputMode(const Bytes &b, int &mode) {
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
inline Bytes modeQueryPayload() {
    Bytes b=integers({4,5,2,5,2,0x04200003,1,1});
    auto append=[&b](std::initializer_list<uint16_t> s) { put(b,s.size()); for (auto c:s) { b.push_back(c>>8); b.push_back(c); } };
    append({0x5165,0x529b,0x30fb,0x5909,0x63db}); append({0x6f22,0x5b57,0x5165,0x529b,0x30e2,0x30fc,0x30c9});
    return b;
}
inline Bytes characterTypeQueryPayload() {
    Bytes b=integers({4,5,2,5,2,0x04200003,1,1});
    auto append=[&b](std::initializer_list<uint16_t> s) { put(b,s.size()); for (auto c:s) { b.push_back(c>>8); b.push_back(c); } };
    append({0x5165,0x529b,0x30fb,0x5909,0x63db}); append({0x5165,0x529b,0x6587,0x5b57,0x7a2e});
    return b;
}
inline bool decodeCharacterType(const Bytes &b,uint32_t token,bool &alphabet) {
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
inline void appendAuxText(Bytes &b,std::initializer_list<uint16_t> text) {
    put(b,text.size());
    for (auto c:text) { b.push_back(c>>8); b.push_back(c); }
}
inline Bytes detailSettingsQueryPayload() {
    // Get the two PropertyAux radio fields together. Token 1 is nonzero and
    // outside the reserved token range used by the dictionary-set overlay.
    Bytes b=integers({4,5,3,5,3,0x04200003,1,2});
    appendAuxText(b,{0x5165,0x529b,0x30fb,0x5909,0x63db});
    appendAuxText(b,{0x540c,0x97f3,0x8a9e,0x7528,0x4f8b,0x306e,0x8868,0x793a});
    appendAuxText(b,{0x540c,0x97f3,0x8a9e,0x7528,0x4f8b,0x306e,0x9045,0x5ef6,0x8868,0x793a});
    return b;
}
inline Bytes candidateKeyQueryPayload(uint32_t token) {
    // Fixed read-only PropertyAux GetProperty; never expose an AUX command to IPC callers.
    Bytes b=integers({4,5,2,5,2,0x04200003,token,1});
    appendAuxText(b,{0x5165,0x529b,0x30fb,0x5909,0x63db});
    appendAuxText(b,{0x5019,0x88dc,0x9078,0x629e,0x30ad,0x30fc});
    return b;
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
               bool homonymMarkersEnabled=true, bool prediction=false,
               CandidateKeyPolicy keyPolicy=CandidateKeyPolicy::Numeric)
        : cursor_(prediction && state.pageOrdinal==0 ? -1 : int(state.pageOrdinal)-1), previous_(state.pageStart>0),
          next_(state.pageStart+state.candidates.size()<state.total), noLabels_(prediction), callback_(std::move(callback)) {
        setPageable(this);
        for (size_t i=0; i<state.candidates.size(); ++i) {
            if (prediction) labels_.emplace_back(fcitx::Text(std::string{}));
            else labels_.emplace_back(candidateKeyLabel(i,keyPolicy));
            std::string comment=state.comments[i].utf8;
            const uint32_t flags = (i<state.detailFlags.size()) ? state.detailFlags[i] : 0u;
            const bool showHomonym = homonymMarkersEnabled && (flags & 1u);
            const bool showDictionary = (flags & 2u) != 0u;
            if (showHomonym || showDictionary) {
                if (!comment.empty()) comment.push_back(' ');
                if (showHomonym) comment += "▶";
                if (showDictionary) comment += "＞";
            }
            const std::string customLabel = prediction ? std::string{} : candidateKeyLabel(i,keyPolicy) + ". ";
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
} // namespace detail_internal
} // namespace atok
#endif
