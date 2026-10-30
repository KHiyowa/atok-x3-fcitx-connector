// Replay an external real-LE/Engine capture through the actual safe Qt viewer.
// No product body is embedded in this test or copied into the repository.
#define main detail_viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <QFile>
#include <QTabBar>
#include <cassert>

int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    assert(argc==2);
    QFile file(QString::fromLocal8Bit(argv[1]));
    assert(file.open(QIODevice::ReadOnly)&&file.size()<1048576);
    const auto bytes=file.readAll();
    Viewer viewer;
    int displays=0,cycles=0,hides=0;
    FrameReader reader([&](const QJsonObject &message) {
        assert(viewer.message(message));
        app.processEvents();
        const auto action=message["action"].toString();
        if(action=="display") {
            ++displays;
            auto *tabs=viewer.findChild<QTabBar*>();
            auto *browser=viewer.findChild<QTextBrowser*>();
            assert(viewer.isVisible()&&tabs&&browser&&tabs->count()>=2);
            bool station=false,kanji=false;
            for(int i=0;i<tabs->count();++i) {
                tabs->setCurrentIndex(i);
                const auto text=browser->toPlainText();
                assert(!text.isEmpty());
                const auto name=tabs->tabToolTip(i).isEmpty()?tabs->tabText(i):tabs->tabToolTip(i);
                station|=name.contains(QStringLiteral("駅名"));
                kanji|=name.contains(QStringLiteral("単漢字"));
                assert(!browser->openLinks()&&!browser->openExternalLinks());
            }
            assert(station&&kanji);
            tabs->setCurrentIndex(0);
            assert(viewer.width()==400&&viewer.height()==440);
        } else if(action=="next") {
            ++cycles;
        } else if(action=="hide") {
            ++hides;assert(!viewer.isVisible());
        }
        return true;
    });
    for(qsizetype offset=0;offset<bytes.size();offset+=4096)
        assert(reader.feed(bytes.mid(offset,4096)));
    assert(reader.finish());
    assert(displays>=1&&cycles>=3&&hides>=1&&!viewer.isVisible());
    return 0;
}
