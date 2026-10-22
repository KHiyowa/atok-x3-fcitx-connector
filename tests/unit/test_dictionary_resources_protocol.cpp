#include "protocol.h"
#include <cassert>
#include <stdexcept>
using namespace atok;
static void text(Bytes &b,const char *s){std::string value=s;put(b,value.size());for(unsigned char c:value){b.push_back(0);b.push_back(c);}}
static Bytes frame(bool search=false,bool wrongNamespace=false){
    Bytes b;put(b,0);put(b,3);put(b,search?109:108);put(b,1);put(b,7);
    put(b,2);put(b,1);text(b,"synthetic");if(!search)put(b,1);
    text(b,"electronic:0");text(b,"Arbitrary dictionary");text(b,"<EXT0A>body</EXT0A>");
    put(b,2);
    put(b,1);put(b,10);put(b,0);text(b,"<EXT0A color=blue />");put(b,0);
    put(b,wrongNamespace?1:3);put(b,99);put(b,1);text(b,"");put(b,6);
    for(unsigned char c:std::string("GIF89a"))b.push_back(c);
    const auto n=b.size()-4;b[0]=n>>24;b[1]=n>>16;b[2]=n>>8;b[3]=n;
    return b;
}
int main(){
    for(bool search:{false,true}){
        auto f=frame(search);auto r=decode(f);
        const auto &entry=search?r.dictionarySearch.entry:r.dictionaries.entries[0];
        assert(entry.resources.size()==2);
        assert(entry.resources[0].type==1&&entry.resources[0].key==10);
        assert(entry.resources[0].text.utf8=="<EXT0A color=blue />");
        assert(entry.resources[1].format==1&&entry.resources[1].data==Bytes({'G','I','F','8','9','a'}));
        f.pop_back();bool bad=false;try{(void)decode(f);}catch(const std::exception&){bad=true;}assert(bad);
    }
    assert(!encode({QueryDictionaries,7,integers({2,1})},1).empty());
    Bytes search=integers({2,1});text(search,"electronic:0");text(search,"word");
    assert(!encode({SearchDictionary,7,search},1).empty());
    bool wrong=false;try{(void)decode(frame(false,true));}catch(const std::exception&){wrong=true;}
    assert(wrong); // Image bytes cannot masquerade as style metadata.
    return 0;
}
