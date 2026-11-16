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
    auto enriched=integers({2,1});text(enriched,"chosen");put(enriched,0);
    assert(decode(encode({DictionariesReply,1,enriched},44)).dictionaries.entries.empty());
    auto bad=integers({3,1});text(bad,"chosen");put(bad,0);assert(rejects(bad));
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
    // Narrow, explicit dictionary traversal; never an arbitrary AUX command.
    auto search=integers({1,7});text(search,"electronic:0");
    put(search,2);search.insert(search.end(),{0x7d,0x00,0x30,0x00});
    auto request=encode({SearchDictionary,1,search},45);
    assert(u32(request.data()+8)==21);
    auto rejectSearch=[&](uint32_t sid,Bytes value) {
        try { (void)encode({SearchDictionary,sid,value},46); }
        catch(const std::runtime_error &) { return true; }
        return false;
    };
    assert(rejectSearch(0,search));
    auto brokenSearch=search;brokenSearch.push_back(0);assert(rejectSearch(1,brokenSearch));
    brokenSearch=integers({1,0});text(brokenSearch,"electronic:0");text(brokenSearch,"word");assert(rejectSearch(1,brokenSearch));
    brokenSearch=integers({1,7});text(brokenSearch,"file:/bad");text(brokenSearch,"word");assert(rejectSearch(1,brokenSearch));
    brokenSearch=integers({1,7});text(brokenSearch,"span-only:0");text(brokenSearch,"word");assert(rejectSearch(1,brokenSearch));
    brokenSearch=integers({1,7});text(brokenSearch,"electronic:0");text(brokenSearch,"");assert(rejectSearch(1,brokenSearch));
    brokenSearch=integers({1,7});text(brokenSearch,"electronic:0");text(brokenSearch,std::string(257,'x').c_str());assert(rejectSearch(1,brokenSearch));
    for(auto invalid:{"file:/bad","control\n","back\\slash","tab\tword"}) {
        brokenSearch=integers({1,7});text(brokenSearch,"electronic:0");text(brokenSearch,invalid);assert(rejectSearch(1,brokenSearch));
    }
    auto phraseSearch=integers({1,7});text(phraseSearch,"electronic:0");text(phraseSearch,"synthetic phrase ");
    assert(!encode({SearchDictionary,1,phraseSearch},50).empty());
    auto phraseReply=integers({1,7});text(phraseReply,"synthetic phrase ");
    text(phraseReply,"electronic:1");text(phraseReply,"Synthetic dictionary");text(phraseReply,"body");
    assert(decode(encode({DictionarySearchReply,1,phraseReply},50)).dictionarySearch.headword.utf8=="synthetic phrase ");
    auto result=integers({1,7});put(result,2);result.insert(result.end(),{0x7d,0x00,0x30,0x00});
    text(result,"electronic:1");text(result,"Resolved dictionary");text(result,"resolved body");
    auto resolved=decode(encode({DictionarySearchReply,1,result},45));
    assert(resolved.type==109&&resolved.dictionarySearch.ordinal==7);
    assert(resolved.dictionarySearch.headword.utf8=="紀　");
    assert(resolved.dictionarySearch.entry.id.utf8=="electronic:1");
    assert(resolved.dictionarySearch.entry.body.utf8=="resolved body");
    auto miss=integers({1,7});text(miss,"absent");text(miss,"");text(miss,"");text(miss,"");
    assert(decode(encode({DictionarySearchReply,1,miss},47)).dictionarySearch.entry.body.utf8.empty());
    result.push_back(0);bool badSearchReply=false;
    try { (void)decode(encode({DictionarySearchReply,1,result},48)); }
    catch(const std::runtime_error &) { badSearchReply=true; }
    assert(badSearchReply);
    auto rejectResult=[&](Bytes value) {
        try { (void)decode(encode({DictionarySearchReply,1,value},49)); }
        catch(const std::runtime_error &) { return true; }
        return false;
    };
    auto partialMiss=integers({1,7});text(partialMiss,"target");text(partialMiss,"");text(partialMiss,"name");text(partialMiss,"");
    assert(rejectResult(partialMiss));
    partialMiss=integers({1,7});text(partialMiss,"target");text(partialMiss,"electronic:0");text(partialMiss,"name");text(partialMiss,"");
    assert(rejectResult(partialMiss));
    auto excessiveHeadword=integers({1,7});text(excessiveHeadword,std::string(257,'x').c_str());
    text(excessiveHeadword,"");text(excessiveHeadword,"");text(excessiveHeadword,"");
    assert(rejectResult(excessiveHeadword));
    return 0;
}
