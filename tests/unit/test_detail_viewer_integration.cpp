#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <cassert>

static QByteArray toFrame(const QJsonObject &object) {
    const auto json=QJsonDocument(object).toJson(QJsonDocument::Compact);
    const auto size=static_cast<std::uint32_t>(json.size());
    QByteArray framed; framed.append(char(size>>24));framed.append(char(size>>16));framed.append(char(size>>8));framed.append(char(size));framed+=json;
    return framed;
}
static QJsonObject identity(quint64 gen,quint32 session,quint32 ordinal) {
    return {{"session",static_cast<double>(session)},{"contextGeneration",7.0},{"compositionGeneration",static_cast<double>(gen)},
            {"ordinal",static_cast<double>(ordinal)},{"dictionaryId","homonym"}};
}
int main(int argc,char **argv) {
    QApplication app(argc,argv);
    Viewer viewer;
    FrameReader reader([&](const QJsonObject &message){return viewer.message(message);});
    QJsonObject show{{"version",1},{"action","display"},{"token","1"},{"identity",identity(1,1,1)},
        {"format","plain"},{"kind","usage"},{"heading","head"},
        {"dictionaries",QJsonArray{QJsonObject{{"id","homonym"},{"name","usage"},{"body","explanation"}}}}};
    const auto showFrame=toFrame(show);
    assert(reader.feed(showFrame.left(3)));
    assert(!viewer.isVisible());
    QJsonObject hide{{"version",1},{"action","hide"},{"identity",identity(2,0,0)}};
    const auto combined=showFrame.mid(3)+toFrame(hide);
    assert(reader.feed(combined));
    assert(!viewer.isVisible());

    QJsonObject stale=show; stale["token"]="2"; stale["identity"]=identity(2,1,1);
    FrameReader staleReader([&](const QJsonObject &message){return viewer.message(message);});
    assert(staleReader.feed(toFrame(stale)));
    assert(!staleReader.failed() && !viewer.isVisible());
    assert(reader.finish());
    return 0;
}
