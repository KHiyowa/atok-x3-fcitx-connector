#ifndef ATOK_FCITX_CANDIDATE_KEY_LABELS_H
#define ATOK_FCITX_CANDIDATE_KEY_LABELS_H
#include "aux_reply_envelope.h"
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace atok { namespace detail_internal {
enum class CandidateKeyPolicy { Numeric, Alphabet };
inline bool candidateKeyRequestCurrent(bool pending, uint64_t requestGeneration,
                                       uint64_t currentGeneration, uint32_t requestSession,
                                       uint32_t currentSession, uint64_t requestEpoch,
                                       uint64_t currentEpoch, uint64_t requestInputGeneration,
                                       uint64_t currentInputGeneration, bool active,
                                       bool resetting, bool savePending) {
    return pending && requestGeneration==currentGeneration && requestSession==currentSession &&
        requestEpoch==currentEpoch && requestInputGeneration==currentInputGeneration &&
        active && !resetting && !savePending;
}
inline bool candidateKeySnapshotMayRefresh(bool replyValid, bool policyChanged,
                                           bool requestSnapshotSeen, bool focused,
                                           bool visible, bool hasCandidates, bool contextFocused) {
    return replyValid && policyChanged && requestSnapshotSeen && focused && visible &&
        hasCandidates && contextFocused;
}
inline std::string candidateKeyLabel(std::size_t index, CandidateKeyPolicy policy) {
    static const char *alphabet[]={"A","S","D","F","G","H","J","K","L"};
    if (policy==CandidateKeyPolicy::Alphabet && index<9) return alphabet[index];
    return std::to_string(index+1);
}
inline bool decodeCandidateKeyPolicy(const std::vector<uint8_t> &b, uint32_t token,
                                     CandidateKeyPolicy &policy) {
    AuxReplyEnvelope envelope(b.data(),b.size(),4);
    uint32_t ni=0,ns=0;
    if (!envelope.header(ni,ns) || ni!=7 || ns!=3) return false;
    const uint32_t expected[]={7,3,0x04300003,token,1,0,1};
    for (size_t i=0;i<ni;++i) {
        uint32_t value=0;
        if (!envelope.integer(i,value) || value!=expected[i]) return false;
    }
    std::u16string section,key,value;
    if (!envelope.nextText(section,32768) || !envelope.nextText(key,32768) ||
        !envelope.nextText(value,32768) || !envelope.atEnd() ||
        section!=u"入力・変換" || key!=u"候補選択キー") return false;
    if (value==u"数字") { policy=CandidateKeyPolicy::Numeric; return true; }
    if (value==u"英字") { policy=CandidateKeyPolicy::Alphabet; return true; }
    return false;
}
} }
#endif
