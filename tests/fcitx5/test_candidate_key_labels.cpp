#include "../../src/fcitx5/candidate_key_labels.h"
#include <array>
#include <cassert>
#include <string>
#include <vector>

int main() {
    const std::array<std::string,9> alphabet={"A","S","D","F","G","H","J","K","L"};
    for (std::size_t i=0;i<alphabet.size();++i) {
        assert(atok::detail_internal::candidateKeyLabel(i,atok::detail_internal::CandidateKeyPolicy::Alphabet)==alphabet[i]);
        assert(atok::detail_internal::candidateKeyLabel(i,atok::detail_internal::CandidateKeyPolicy::Numeric)==std::to_string(i+1));
    }
    assert(atok::detail_internal::candidateKeyLabel(9,atok::detail_internal::CandidateKeyPolicy::Alphabet)=="10");
    auto makeReply=[](uint32_t token,const std::vector<uint16_t> &value) {
        std::vector<uint8_t> b;
        auto put=[&](uint32_t v) { for (int s=24;s>=0;s-=8) b.push_back(v>>s); };
        for (uint32_t v:{4u,7u,3u,7u,3u,0x04300003u,token,1u,0u,1u}) put(v);
        auto append=[&](const std::vector<uint16_t> &s) {
            put(s.size());
            for (auto c:s) { b.push_back(c>>8); b.push_back(c); }
        };
        append({0x5165,0x529b,0x30fb,0x5909,0x63db});
        append({0x5019,0x88dc,0x9078,0x629e,0x30ad,0x30fc});
        append(value);
        return b;
    };
    using atok::detail_internal::CandidateKeyPolicy;
    CandidateKeyPolicy policy=CandidateKeyPolicy::Numeric;
    assert(atok::detail_internal::decodeCandidateKeyPolicy(makeReply(30,{0x82f1,0x5b57}),30,policy));
    assert(policy==CandidateKeyPolicy::Alphabet);
    assert(atok::detail_internal::decodeCandidateKeyPolicy(makeReply(30,{0x6570,0x5b57}),30,policy));
    assert(policy==CandidateKeyPolicy::Numeric);
    assert(!atok::detail_internal::decodeCandidateKeyPolicy(makeReply(31,{0x82f1,0x5b57}),30,policy));
    auto trailing=makeReply(30,{0x82f1,0x5b57}); trailing.push_back(0);
    assert(!atok::detail_internal::decodeCandidateKeyPolicy(trailing,30,policy));
    auto malformed=makeReply(30,{0x82f1,0x5b57});
    malformed[15]=0xff;
    assert(!atok::detail_internal::decodeCandidateKeyPolicy(malformed,30,policy));
    using atok::detail_internal::candidateKeyRequestCurrent;
    using atok::detail_internal::candidateKeySnapshotMayRefresh;
    assert(candidateKeyRequestCurrent(true,4,4,7,7,9,9,12,12,true,false,false));
    assert(!candidateKeyRequestCurrent(true,3,4,7,7,9,9,12,12,true,false,false));
    assert(!candidateKeyRequestCurrent(true,4,4,6,7,9,9,12,12,true,false,false));
    assert(!candidateKeyRequestCurrent(true,4,4,7,7,8,9,12,12,true,false,false));
    assert(!candidateKeyRequestCurrent(true,4,4,7,7,9,9,11,12,true,false,false));
    assert(!candidateKeyRequestCurrent(false,4,4,7,7,9,9,12,12,true,false,false));
    assert(!candidateKeyRequestCurrent(true,4,4,7,7,9,9,12,12,false,false,false));
    assert(!candidateKeyRequestCurrent(true,4,4,7,7,9,9,12,12,true,true,false));
    assert(!candidateKeyRequestCurrent(true,4,4,7,7,9,9,12,12,true,false,true));
    assert(candidateKeySnapshotMayRefresh(true,true,true,true,true,true,true));
    assert(!candidateKeySnapshotMayRefresh(true,true,false,true,true,true,true));
    assert(!candidateKeySnapshotMayRefresh(false,true,true,true,true,true,true));
    assert(!candidateKeySnapshotMayRefresh(true,false,true,true,true,true,true));
    assert(!candidateKeySnapshotMayRefresh(true,true,true,false,true,true,true));
    assert(!candidateKeySnapshotMayRefresh(true,true,true,true,false,true,true));
    assert(!candidateKeySnapshotMayRefresh(true,true,true,true,true,false,true));
    assert(!candidateKeySnapshotMayRefresh(true,true,true,true,true,true,false));
}
