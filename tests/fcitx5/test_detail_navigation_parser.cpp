// Exercise the private helper parser without starting a process or a desktop.
#include "../../src/fcitx5/detail_bridge.cpp"
#include <cassert>

static std::string action(const std::string &ordinal="1",const std::string &word="\"紀　\"")
{
    return "{\"version\":1,\"action\":\"navigate\",\"token\":\"8\",\"requestToken\":\"click-1\","
        "\"identity\":{\"session\":1,\"contextGeneration\":3,\"compositionGeneration\":8,"
        "\"ordinal\":"+ordinal+",\"dictionaryId\":\"electronic:0\"},\"word\":"+word+"}";
}
static bool accepts(const std::string &json,atok::DetailNavigationAction *capture=nullptr)
{
    atok::JsonValue root;atok::JsonParser parser(json);atok::DetailNavigationAction value;
    if(!atok::validUtf8(json)||!parser.parse(root)||!atok::decodeNavigation(root,value))return false;
    if(capture)*capture=value;
    return true;
}
int main()
{
    atok::DetailNavigationAction decoded;
    assert(accepts(action(),&decoded)&&decoded.word=="紀　"&&decoded.ordinal==1);
    assert(accepts(action("1","\"\\ud840\\udc00\\u3000\""),&decoded));
    assert(decoded.word=="𠀀　");
    assert(accepts(action("1","\"synthetic phrase \""),&decoded));
    assert(decoded.word=="synthetic phrase ");
    assert(!accepts(action("1","\"\\ud840\"")));
    assert(!accepts(action("1","\"\\udc00\"")));
    assert(!accepts(action("1","\"bad\\u0000word\"")));
    assert(!accepts(action("1","\"bad\\nword\"")));
    assert(!accepts(action("1","\"file:/bad\"")));
    auto duplicate=action();duplicate.insert(1,"\"version\":1,");assert(!accepts(duplicate));
    assert(!accepts(action()+" trailing"));
    assert(!accepts(action("1.00000000000000000001"))); // double rounding must not invent an integer
    // Ordinal 0 is the legitimate current-span identity; the dispatcher turns
    // it into a cancel instead of a candidate traversal. Ordinal-based bounds
    // and the canonical dictionary id remain strict.
    assert(accepts(action("0"),&decoded)&&decoded.ordinal==0);
    assert(!accepts(action("0","\"bad\\nword\"")));
    auto badSpanId=action("0");auto spanAt=badSpanId.find("electronic:0");
    badSpanId.replace(spanAt,12,"electronic:10");assert(!accepts(badSpanId));
    assert(!accepts(action("65536")));
    auto badSession=action();auto at=badSession.find("\"session\":1");
    badSession.replace(at,11,"\"session\":0");assert(!accepts(badSession));
    auto badId=action();at=badId.find("electronic:0");
    badId.replace(at,12,"electronic:10");assert(!accepts(badId));
    // Bound parser work before schema checking: unknown fields must not allow
    // an unbounded object-member duplicate scan or a large value tree.
    std::string members="{";
    for(int i=0;i<100;++i) {
        if(i)members+=",";
        members+="\"key"+std::to_string(i)+"\":0";
    }
    members+="}";
    atok::JsonValue root;atok::JsonParser parser(members);assert(!parser.parse(root));
    auto array=action();array.pop_back();array+=",\"unused\":[";
    for(int i=0;i<1024;++i){if(i)array+=",";array+="0";}
    array+="]}";assert(!accepts(array));
    return 0;
}
