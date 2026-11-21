#define main viewer_program_main
#include "../../src/detail/viewer.cpp"
#undef main
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <cassert>
#include <csignal>
#include <unistd.h>

static bool waitCapture(const QString &path)
{
    QElapsedTimer timer;timer.start();
    while(timer.elapsed()<2000) {
        QApplication::processEvents();
        if(QFile::exists(path))return true;
        QThread::msleep(5);
    }
    return false;
}
int main(int argc,char **argv)
{
    QApplication app(argc,argv);
    if(argc>1) {
        // A pipe may temporarily have no data before the parent event loop
        // flushes QProcess's write queue. Read until real EOF, not readAll's
        // current availability, and publish only a complete capture.
        QByteArray bytes;char buffer[65536];
        for(;;) {
            const auto n=::read(STDIN_FILENO,buffer,sizeof buffer);
            if(n<0&&errno==EINTR)continue;
            assert(n>=0);if(!n)break;
            bytes.append(buffer,n);
        }
        const auto destination=qEnvironmentVariable("ATOK_TEST_AUDIO_CAPTURE");
        QFile out(destination+".partial");
        assert(out.open(QIODevice::WriteOnly));out.write(QByteArray::number(getpid())+'\n'+bytes);out.close();
        assert(QFile::rename(destination+".partial",destination));
        for(;;)pause();
    }
    QTemporaryDir directory;assert(directory.isValid());
    const auto path=directory.filePath("audio");qputenv("ATOK_TEST_AUDIO_CAPTURE",path.toUtf8());
    Viewer viewer(QCoreApplication::applicationFilePath());
    auto *browser=viewer.findChild<QTextBrowser*>();assert(browser);
    QJsonObject identity{{"session",1},{"contextGeneration",1},{"compositionGeneration",1},
        {"ordinal",1},{"dictionaryId","electronic:0"}};
    QByteArray audio(4*1024*1024,'\0');audio[0]=char(0xff);audio[1]=char(0xf3);audio[2]=char(0x80);
    for(int offset=0;offset<audio.size();offset+=65536) {
        QJsonObject chunk{{"version",1},{"action","audio-chunk"},{"identity",identity},{"token","1"},
            {"dictionaryId","electronic:0"},{"key",17},{"format",17},{"total",audio.size()},
            {"offset",offset},{"data",QString::fromLatin1(audio.mid(offset,65536).toBase64())}};
        assert(viewer.message(chunk));
        assert(!viewer.isVisible()&&!QFile::exists(path));
    }
    QJsonObject display{{"version",1},{"action","display"},{"token","1"},{"identity",identity},
        {"format","atok"},{"kind","Dictionary"},{"heading","word"},
        {"dictionaries",QJsonArray{QJsonObject{{"id","electronic:0"},{"name","Dictionary"},
            {"body","<SOUND source=17 type=MP3 />"},{"resources",QJsonArray{QJsonObject{
                {"type",3},{"key",17},{"format",17},{"text",""},{"data",""}}}}}}}};
    assert(viewer.message(display)&&viewer.isVisible());
    assert(browser->toHtml().contains("atok-sound:1"));
    QApplication::processEvents();assert(!QFile::exists(path));
    assert(QMetaObject::invokeMethod(browser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,QUrl("atok-sound:1"))));
    assert(waitCapture(path));
    QFile capture(path);assert(capture.open(QIODevice::ReadOnly));auto data=capture.readAll();capture.close();
    const int newline=data.indexOf('\n');const pid_t pid=data.left(newline).toInt();
    assert(pid>0&&data.mid(newline+1)==audio);
    assert(viewer.message(display)); // duplicate/stale display is a no-op
    assert(kill(pid,0)==0);
    auto wrongIdentity=identity;wrongIdentity["compositionGeneration"]=0;
    assert(viewer.message({{"version",1},{"action","stop-audio"},{"identity",wrongIdentity}}));
    assert(kill(pid,0)==0);
    QJsonObject stop{{"version",1},{"action","stop-audio"},{"identity",identity}};
    assert(viewer.message(stop)&&viewer.isVisible());
    assert(kill(pid,0)<0);
    assert(QFile::remove(path));
    QMetaObject::invokeMethod(browser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,QUrl("atok-sound:1")));
    assert(waitCapture(path));
    capture.setFileName(path);assert(capture.open(QIODevice::ReadOnly));data=capture.readAll();capture.close();
    const pid_t second=data.left(data.indexOf('\n')).toInt();assert(second>0);
    identity["compositionGeneration"]=2;identity["ordinal"]=0;
    assert(viewer.message({{"version",1},{"action","hide"},{"identity",identity}}));
    assert(!viewer.isVisible()&&kill(second,0)<0);
    identity={{"session",2},{"contextGeneration",4},{"compositionGeneration",3},{"ordinal",2},
        {"dictionaryId","homonym"},{"targetKind","candidate"}};
    auto chunkFor=[&](int offset) {
        QJsonObject chunk{{"version",1},{"action","audio-chunk"},{"identity",identity},{"token","combined"},
            {"dictionaryId","electronic:0"},{"key",17},{"format",17},{"total",audio.size()},
            {"offset",offset},{"data",QString::fromLatin1(audio.mid(offset,65536).toBase64())}};
        return chunk;
    };
    // Preserve an in-flight dictionary audio resource across independent
    // explanation display, update, and hide events in the same context.
    assert(viewer.message(chunkFor(0)));
    QJsonObject explanationIdentity{{"session",2},{"contextGeneration",4},
        {"compositionGeneration",1},{"ordinal",0},{"dictionaryId","explain"},{"targetKind","explain"}};
    QJsonArray explanationLines{QJsonObject{{"type",2},{"text","解説"},{"spans","00"}},
        QJsonObject{{"type",0},{"text","説明本文"},{"spans","0000"}}};
    auto explanationDisplay=[&](int generation) {
        return QJsonObject{{"version",1},{"action","display"},{"scope","explain"},
            {"token",QString::number(generation)},{"identity",explanationIdentity},
            {"format","explain"},{"kind","校正解説"},{"heading","校正解説"},
            {"dictionaries",QJsonArray{QJsonObject{{"id","explain"},{"name","校正解説"},
                {"format","explain"},{"body","解説"},{"lines",explanationLines}}}}};
    };
    assert(viewer.message(explanationDisplay(1)));
    assert(viewer.message(explanationDisplay(2)));
    for(int offset=65536;offset<audio.size();offset+=65536) assert(viewer.message(chunkFor(offset)));
    QJsonObject combined{{"version",1},{"action","display"},{"token","combined"},{"identity",identity},
        {"scope","detail"},
        {"format","plain"},{"kind","Homonym"},{"heading","word"},
        {"dictionaries",QJsonArray{QJsonObject{{"id","homonym"},{"name","Homonym"},{"body","text"}},
            QJsonObject{{"id","electronic:0"},{"name","Dictionary"},{"format","atok"},
                {"body","<SOUND source=17 type=MP3 />"},{"resources",QJsonArray{QJsonObject{{"type",3},{"key",17},{"format",17},{"text",""},{"data",""}}}}}}}};
    assert(viewer.message(combined)&&viewer.isVisible());
    auto *tabBar=viewer.findChild<QTabBar*>();assert(tabBar&&tabBar->count()==3);
    assert(tabBar->tabText(0)==QStringLiteral("校正解説"));
    tabBar->setCurrentIndex(2);
    assert(browser->toHtml().contains("atok-sound:1"));
    assert(QFile::remove(path));
    QMetaObject::invokeMethod(browser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,QUrl("atok-sound:1")));
    assert(waitCapture(path));
    capture.setFileName(path);assert(capture.open(QIODevice::ReadOnly));data=capture.readAll();capture.close();
    const pid_t third=data.left(data.indexOf('\n')).toInt();assert(third>0);
    assert(viewer.message({{"version",1},{"action","hide"},{"scope","explain"},
        {"identity",QJsonObject{{"session",2},{"contextGeneration",4},
            {"compositionGeneration",2},{"ordinal",0},{"dictionaryId","explain"},{"targetKind","explain"}}}}));
    assert(tabBar->count()==2&&tabBar->currentIndex()==1);
    viewer.close();assert(!viewer.isVisible()&&kill(third,0)<0);
    QJsonObject incomplete=combined; auto incompleteIdentity=identity; incompleteIdentity["compositionGeneration"]=4;
    incomplete.insert("identity",incompleteIdentity); incomplete.insert("token","partial");
    QJsonObject partial{{"version",1},{"action","audio-chunk"},{"identity",incompleteIdentity},{"token","partial"},
        {"dictionaryId","electronic:0"},{"key",17},{"format",17},{"total",audio.size()},
        {"offset",0},{"data",QString::fromLatin1(audio.left(65536).toBase64())}};
    assert(viewer.message(partial));
    assert(!viewer.message(incomplete));
    assert(!viewer.isVisible());
    Viewer undeclared(QCoreApplication::applicationFilePath());
    auto chunk=partial;chunk["total"]=65536;
    assert(undeclared.message(chunk));
    auto unrelated=incomplete;
    unrelated["dictionaries"]=QJsonArray{QJsonObject{{"id","homonym"},{"name","Homonym"},{"body","text"}}};
    assert(!undeclared.message(unrelated));
    Viewer badOrdinal(QCoreApplication::applicationFilePath());
    auto invalidIdentity=incompleteIdentity;invalidIdentity["ordinal"]=0;
    chunk["identity"]=invalidIdentity;
    assert(!badOrdinal.message(chunk));
    Viewer badSpan(QCoreApplication::applicationFilePath());
    invalidIdentity["ordinal"]=1;invalidIdentity["targetKind"]="span";
    chunk["identity"]=invalidIdentity;
    assert(!badSpan.message(chunk));
    // A navigation result has the current display generation, but a unique
    // request token; its audio must replace (not reuse) the old tab's assets.
    std::vector<QJsonObject> actions;
    Viewer navigation({},[&](const QJsonObject &a){actions.push_back(a);return true;},
        QCoreApplication::applicationFilePath());
    auto initial=display;
    initial["dictionaries"]=QJsonArray{QJsonObject{{"id","electronic:0"},{"name","Source"},
        {"body","<A href=\"next\">Next</A>"}}};
    assert(navigation.message(initial));
    auto *navBrowser=navigation.findChild<QTextBrowser*>();assert(navBrowser);
    auto cursor=navBrowser->document()->find("Next");assert(!cursor.isNull());
    cursor.setPosition(cursor.selectionStart()+1);
    const auto handle=QUrl(cursor.charFormat().anchorHref());
    assert(QMetaObject::invokeMethod(navBrowser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,handle)));
    assert(actions.size()==1);
    const auto action=actions.back();
    const QByteArray small("\xff\xf3\x80\0",4);
    QJsonObject navChunk{{"version",1},{"action","audio-chunk"},{"identity",action["identity"]},
        {"token",action["token"]},{"requestToken",action["requestToken"]},
        {"dictionaryId","electronic:1"},{"key",17},{"format",17},{"total",4},{"offset",0},
        {"data",QString::fromLatin1(small.toBase64())}};
    assert(navigation.message(navChunk));
    QJsonObject result{{"version",1},{"action","navigation"},{"identity",action["identity"]},
        {"token",action["token"]},{"requestToken",action["requestToken"]},{"word",action["word"]},{"miss",false},
        {"dictionary",QJsonObject{{"id","electronic:1"},{"name","Resolved"},{"format","atok"},
            {"body","<SOUND source=17 />"},{"resources",QJsonArray{QJsonObject{
                {"type",3},{"key",17},{"format",17},{"text",""},{"data",""}}}}}}};
    assert(navigation.message(result));
    assert(navBrowser->toHtml().contains("atok-sound:1"));
    assert(QFile::remove(path));
    QMetaObject::invokeMethod(navBrowser,"anchorClicked",Qt::DirectConnection,Q_ARG(QUrl,QUrl("atok-sound:1")));
    assert(waitCapture(path));
    capture.setFileName(path);assert(capture.open(QIODevice::ReadOnly));data=capture.readAll();capture.close();
    assert(data.mid(data.indexOf('\n')+1)==small);
    navigation.close();
}
