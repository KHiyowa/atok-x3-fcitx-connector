#include "protocol.h"
#include <cassert>
#include <stdexcept>
using namespace atok;
static void text(Bytes &b,const char *s) {
    std::string value(s);put(b,value.size());
    for(unsigned char c:value) {b.push_back(0);b.push_back(c);}
}
static bool rejects(Bytes payload) {
    try { (void)decode(encode({DictionariesReply,1,payload},43)); }
    catch(const std::runtime_error &) { return true; }
    return false;
}
int main() {
    auto state=integers({1,1,1,1,1,1,0,1});
    text(state,"w");text(state,"w");put(state,1);put(state,0);text(state,"ordinary comment");
    put(state,2);put(state,1);put(state,2);
    assert(decode(encode({101,1,state},40)).state.detailFlags[0]==2);
    state.back()=1;
    assert(decode(encode({101,1,state},40)).state.detailFlags[0]==1);
    state.back()=3;
    assert(decode(encode({101,1,state},40)).state.detailFlags[0]==3);
    state.back()=4;
    bool invalidFlags=false;
    try { (void)decode(encode({101,1,state},40)); } catch(const std::runtime_error &) { invalidFlags=true; }
    assert(invalidFlags);
    auto payload=integers({1,7});text(payload,"word");put(payload,2);
    for(int i=0;i<2;++i) {
        text(payload,i?"electronic:1":"electronic:0");
        text(payload,i?"Dictionary B":"Dictionary A");
        text(payload,i?"<b>B</b>":"<b>A</b>");
    }
    const auto reply=decode(encode({108,1,payload},42));
    assert(reply.type==108 && reply.request==42 && reply.session==1);
    assert(reply.dictionaries.ordinal==7 && reply.dictionaries.title.utf8=="word");
    assert(reply.dictionaries.entries.size()==2);
    assert(reply.dictionaries.entries[1].id.utf8=="electronic:1");
    auto excessive=integers({1,7});text(excessive,"word");put(excessive,11);
    bool rejected=false;
    try {decode(encode({108,1,excessive},43));} catch(const std::runtime_error &) {rejected=true;}
    assert(rejected);
    auto valid=integers({1,1});text(valid,"chosen");put(valid,0);
    assert(decode(encode({DictionariesReply,1,valid},44)).dictionaries.entries.empty());
    auto bad=integers({2,1});text(bad,"chosen");put(bad,0);assert(rejects(bad));
    bad=integers({1,0});text(bad,"chosen");put(bad,0);assert(rejects(bad));
    bad=integers({1,1});text(bad,"");put(bad,0);assert(rejects(bad));
    bad=integers({1,1});text(bad,"chosen");put(bad,11);assert(rejects(bad));
    bad=integers({1,1});text(bad,"chosen");put(bad,1);text(bad,"id");text(bad,"name");text(bad,"body");bad.push_back(0);assert(rejects(bad));
    bad=integers({1,1});text(bad,"chosen");put(bad,1);text(bad,"");text(bad,"name");text(bad,"body");assert(rejects(bad));
    bad=integers({1,1});text(bad,"chosen");put(bad,1);text(bad,"id");text(bad,"");text(bad,"body");assert(rejects(bad));
    bad=integers({1,1});text(bad,"chosen");put(bad,1);text(bad,"id");text(bad,"name");text(bad,"");assert(rejects(bad));
    bad=integers({1,1});text(bad,"chosen");put(bad,2);
    for(int i=0;i<2;++i){text(bad,"same");text(bad,"name");text(bad,"body");}assert(rejects(bad));
    bad=integers({1,1});text(bad,"chosen");put(bad,1);put(bad,1);bad.push_back(0xd8);bad.push_back(0x00);assert(rejects(bad));
    return 0;
}
