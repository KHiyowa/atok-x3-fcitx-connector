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
static bool acceptsApplied(const std::string &json,atok::DetailNavigationApplied *capture=nullptr)
{
    atok::JsonValue root;atok::JsonParser parser(json);atok::DetailNavigationApplied value;
    if(!atok::validUtf8(json)||!parser.parse(root)||!atok::decodeNavigationApplied(root,value))return false;
    if(capture)*capture=value;
    return true;
}
static std::string insertAction(const std::string &text="\"safe text\"",
    const std::string &identity="\"session\":1,\"contextGeneration\":3,\"compositionGeneration\":8,\"ordinal\":2,\"dictionaryId\":\"electronic:0\",\"targetKind\":\"candidate\"")
{
    return "{\"version\":1,\"action\":\"insert\",\"token\":\"8\",\"requestToken\":\"8-insert-1\","
        "\"identity\":{\"activeTab\":0,"+identity+"},\"text\":"+text+"}";
}
static bool acceptsInsert(const std::string &json,atok::DetailInsertAction *capture=nullptr)
{
    atok::JsonValue root;atok::JsonParser parser(json);atok::DetailInsertAction value;
    if(!atok::validUtf8(json)||!parser.parse(root)||!atok::decodeInsert(root,value))return false;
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
    assert(accepts(action("1","\"分類:地名\""),&decoded));
    assert(decoded.word=="分類:地名");
    assert(accepts(action("1","\"分類:a\""),&decoded)&&decoded.word=="分類:a");
    assert(accepts(action("1","\"分類:地\""),&decoded)&&decoded.word=="分類:地");
    assert(!accepts(action("1","\"分類:\"")));
    assert(!accepts(action("1","\"分類:地名:別\"")));
    assert(!accepts(action("1","\"a:b\"")));
    assert(!accepts(action("1","\"分類:a/b\"")));
    auto withPage=action();
    withPage.pop_back();withPage+=",\"pageToken\":\"page-1\",\"revision\":7}";
    assert(accepts(withPage,&decoded)&&decoded.pageToken=="page-1"&&decoded.revision==7);
    const std::string rootAck="{\"version\":1,\"action\":\"navigation-applied\",\"token\":\"8\","
        "\"requestToken\":\"root\",\"pageToken\":\"span-page-1\",\"revision\":8,"
        "\"identity\":{\"session\":1,\"contextGeneration\":3,\"compositionGeneration\":8,"
        "\"ordinal\":0,\"dictionaryId\":\"span-only:1\"},\"word\":\"\"}";
    atok::DetailNavigationApplied applied;
    assert(acceptsApplied(rootAck,&applied)&&applied.ordinal==0&&applied.word.empty());
    auto badAck=rootAck;auto revisionAt=badAck.find("\"revision\":8");
    badAck.replace(revisionAt,12,"\"revision\":0");assert(!acceptsApplied(badAck));
    badAck=rootAck;auto idAt=badAck.find("span-only:1");
    badAck.replace(idAt,11,"span-only:10");assert(!acceptsApplied(badAck));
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
    atok::DetailInsertAction inserted;
    assert(acceptsInsert(insertAction(),&inserted)&&inserted.text=="safe text"&&
           inserted.session==1&&inserted.ordinal==2&&inserted.targetKind=="candidate");
    auto secondTabInsert=insertAction();
    secondTabInsert.replace(secondTabInsert.find("\"activeTab\":0"),13,"\"activeTab\":1");
    assert(acceptsInsert(secondTabInsert,&inserted)&&inserted.activeTab==1);
    auto missingActiveTab=insertAction();
    missingActiveTab.erase(missingActiveTab.find("\"activeTab\":0,"),14);
    assert(!acceptsInsert(missingActiveTab));
    assert(acceptsInsert(insertAction("\"span text\"",
        "\"session\":1,\"contextGeneration\":3,\"compositionGeneration\":8,\"ordinal\":0,\"dictionaryId\":\"span-only:0\",\"targetKind\":\"span\""),
        &inserted)&&inserted.ordinal==0&&inserted.dictionaryId=="span-only:0");
    assert(acceptsInsert(insertAction("\"span text\"",
        "\"session\":1,\"contextGeneration\":3,\"compositionGeneration\":8,\"ordinal\":0,\"dictionaryId\":\"electronic:0\",\"targetKind\":\"span\""),
        &inserted)&&inserted.ordinal==0&&inserted.dictionaryId=="electronic:0");
    assert(acceptsInsert(insertAction("\"legacy candidate\"",
        "\"session\":1,\"contextGeneration\":3,\"compositionGeneration\":8,\"ordinal\":2,\"dictionaryId\":\"electronic:0\""),
        &inserted)&&inserted.targetKind.empty());
    assert(!acceptsInsert(insertAction("\"\"")));
    for (const auto *bad : {"\"bad\\ntext\"","\"bad\\ttext\"","\"bad\\u0001text\"",
                            "\"bad\\u007ftext\"","\"bad\\u0085text\"","\"bad\\u2028text\"",
                            "\"bad\\u2029text\"","\"bad\\ue000text\"","\"bad\\ufff9text\"",
                            "\"\\ud840\"","\"atok-image:1\"","\"atok-copy:1\""}) assert(!acceptsInsert(insertAction(bad)));
    assert(!acceptsInsert(insertAction("\""+std::string(4097,'x')+"\"")));
    assert(!acceptsInsert(insertAction("\"safe\"","\"session\":0,\"contextGeneration\":3,\"compositionGeneration\":8,\"ordinal\":2,\"dictionaryId\":\"electronic:0\",\"targetKind\":\"candidate\"")));
    assert(!acceptsInsert(insertAction("\"safe\"","\"session\":1,\"contextGeneration\":3,\"compositionGeneration\":0,\"ordinal\":2,\"dictionaryId\":\"electronic:0\",\"targetKind\":\"candidate\"")));
    assert(!acceptsInsert(insertAction("\"safe\"","\"session\":1,\"contextGeneration\":3,\"compositionGeneration\":8,\"ordinal\":65536,\"dictionaryId\":\"electronic:0\",\"targetKind\":\"candidate\"")));
    assert(!acceptsInsert(insertAction("\"safe\"","\"session\":1,\"contextGeneration\":3,\"compositionGeneration\":8,\"ordinal\":1,\"dictionaryId\":\"electronic:10\",\"targetKind\":\"candidate\"")));
    assert(!acceptsInsert(insertAction("\"safe\"","\"session\":1,\"contextGeneration\":3,\"compositionGeneration\":8,\"ordinal\":1,\"dictionaryId\":\"homonym\",\"targetKind\":\"candidate\"")));
    assert(!acceptsInsert(insertAction("\"safe\"","\"session\":1,\"contextGeneration\":3,\"compositionGeneration\":8,\"ordinal\":1,\"dictionaryId\":\"electronic:0\",\"targetKind\":\"explain\"")));
    auto duplicateInsert=insertAction();duplicateInsert.insert(1,"\"version\":1,");assert(!acceptsInsert(duplicateInsert));
    return 0;
}
