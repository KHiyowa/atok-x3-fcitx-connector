// Parent contract: a notification `select` targets only an already displayed
// detail snapshot. An unknown/empty electronic id keeps a non-homonym tab when
// one is selected, otherwise the first dictionary is chosen; stale identities
// and a missing scope are harmless no-ops.
#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <QTabBar>
#include <cassert>

static QJsonObject detailDisplay() {
    return QJsonObject{{"version",1},{"action","display"},{"scope","detail"},
        {"token","detail-select"},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",1},{"ordinal",1},
            {"dictionaryId","homonym"},{"targetKind","candidate"}}},
        {"format","plain"},{"kind","詳細"},{"heading","詳細"},
        {"dictionaries",QJsonArray{
            QJsonObject{{"id","homonym"},{"name","同音語情報"},{"body","用例本文"}},
            QJsonObject{{"id","electronic:0"},{"name","辞典0"},{"body","本文0"}},
            QJsonObject{{"id","electronic:1"},{"name","辞典1"},{"body","本文1"}}}}};
}

static QJsonObject selectAction(int family,const QString &target={}) {
    QJsonObject action{{"version",1},{"action","select"},{"scope","detail"},
        {"identity",QJsonObject{{"session",1},{"contextGeneration",1},
            {"compositionGeneration",1},{"ordinal",1},
            {"dictionaryId","homonym"},{"targetKind","candidate"}}}};
    if(family) action["family"]=family;
    if(!target.isEmpty()) action["targetDictionaryId"]=target;
    return action;
}

int main(int argc,char **argv) {
    QApplication app(argc,argv);
    Viewer viewer;
    assert(viewer.message(detailDisplay()));
    auto *tabs=viewer.findChild<QTabBar*>();
    assert(tabs && tabs->count()==3 && tabs->currentIndex()==0);

    // The ordinary detail-page path starts from the snapshot identity.
    auto next=QJsonObject{{"version",1},{"action","next"},
        {"identity",detailDisplay()["identity"]}};
    assert(viewer.message(next) && tabs->currentIndex()==1);

    // Explicit electronic id selects that tab.
    assert(viewer.message(selectAction(2,QStringLiteral("electronic:1"))) && tabs->currentIndex()==2);
    // An empty id keeps an already selected non-homonym tab.
    assert(viewer.message(selectAction(2)) && tabs->currentIndex()==2);
    // An unknown id is treated the same way.
    assert(viewer.message(selectAction(2,QStringLiteral("electronic:unknown"))) && tabs->currentIndex()==2);
    // Family 1 always selects the homonym tab.
    assert(viewer.message(selectAction(1)) && tabs->currentIndex()==0);
    // With homonym selected, an empty electronic id falls back to the first
    // real dictionary, not the homonym tab.
    assert(viewer.message(selectAction(2)) && tabs->currentIndex()==1);

    // A stale identity never moves the selection.
    auto stale=selectAction(1);
    auto identity=stale["identity"].toObject();
    identity["compositionGeneration"]=2;
    stale["identity"]=identity;
    assert(viewer.message(stale) && tabs->currentIndex()==1);
    // A select without a scope is rejected as malformed schema.
    auto missingScope=selectAction(1);
    missingScope.remove("scope");
    assert(!viewer.message(missingScope));
    // Explain selection without an explanation group is a no-op.
    auto noExplain=selectAction(0);
    noExplain["scope"]="explain";
    noExplain["identity"]=QJsonObject{{"session",1},{"contextGeneration",1},
        {"compositionGeneration",1},{"ordinal",0},
        {"dictionaryId","explain"},{"targetKind","explain"}};
    assert(viewer.message(noExplain) && tabs->currentIndex()==1);

    // The selection itself does not change the displayed identity: the same
    // detail identity still advances the detail-only traversal.
    return 0;
}
