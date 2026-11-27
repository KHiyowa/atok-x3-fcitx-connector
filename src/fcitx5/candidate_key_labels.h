#ifndef ATOK_FCITX_CANDIDATE_KEY_LABELS_H
#define ATOK_FCITX_CANDIDATE_KEY_LABELS_H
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
    auto word=[&](size_t off)->uint32_t {
        return uint32_t(b[off])<<24|uint32_t(b[off+1])<<16|uint32_t(b[off+2])<<8|b[off+3];
    };
    if (b.size()<40 || word(0)!=4 || word(4)!=7 || word(8)!=3) return false;
    const uint32_t expected[]={7,3,0x04300003,token,1,0,1};
    for (size_t i=0;i<7;++i) if (word(12+4*i)!=expected[i]) return false;
    size_t off=40;
    std::vector<std::vector<uint16_t>> strings;
    for (unsigned i=0;i<3;++i) {
        if (off+4>b.size()) return false;
        const uint32_t n=word(off); off+=4;
        if (n>32768 || uint64_t(n)*2>b.size()-off) return false;
        strings.emplace_back(); strings.back().reserve(n);
        for (uint32_t j=0;j<n;++j) {
            strings.back().push_back(uint16_t(b[off])<<8|b[off+1]);
            off+=2;
        }
    }
    const std::vector<uint16_t> section={0x5165,0x529b,0x30fb,0x5909,0x63db};
    const std::vector<uint16_t> key={0x5019,0x88dc,0x9078,0x629e,0x30ad,0x30fc};
    if (off!=b.size() || strings[0]!=section || strings[1]!=key) return false;
    const std::vector<uint16_t> numeric={0x6570,0x5b57}, alphabet={0x82f1,0x5b57};
    if (strings[2]==numeric) { policy=CandidateKeyPolicy::Numeric; return true; }
    if (strings[2]==alphabet) { policy=CandidateKeyPolicy::Alphabet; return true; }
    return false;
}
} }
#endif
