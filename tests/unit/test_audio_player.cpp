#include "audio_player.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFile>
#include <QTemporaryDir>
#include <QThread>
#include <QStringList>
#include <cassert>
#include <cerrno>
#include <csignal>
#include <functional>
#include <unistd.h>

static QStringList diagnostics;
static void captureDiagnostic(QtMsgType, const QMessageLogContext &, const QString &message)
{
    diagnostics.append(message);
}

static bool waitFor(const std::function<bool()> &predicate)
{
    QElapsedTimer timer;timer.start();
    while(timer.elapsed()<2000) {
        QCoreApplication::processEvents();
        if(predicate())return true;
        QThread::msleep(5);
    }
    return false;
}
int main(int argc,char **argv)
{
    QCoreApplication app(argc,argv);
    // A fake playback executable: consumes stdin but never accesses audio.
    if(argc>1) {
        const auto mode=qEnvironmentVariable("ATOK_TEST_AUDIO_MODE");
        if(mode=="close") {
            ::close(STDIN_FILENO);
            usleep(50000);
            _exit(7);
        }
        QByteArray bytes;char buffer[65536];
        for(;;) {
            const auto n=::read(STDIN_FILENO,buffer,sizeof buffer);
            if(n<0&&errno==EINTR)continue;
            assert(n>=0);if(!n)break;
            bytes.append(buffer,n);
        }
        const auto destination=qEnvironmentVariable("ATOK_TEST_AUDIO_CAPTURE");
        QFile capture(destination+".partial");
        assert(capture.open(QIODevice::WriteOnly));
        capture.write(QByteArray::number(getpid())+'\n'+bytes);capture.close();
        assert(QFile::rename(destination+".partial",destination));
        if(mode=="normal-exit")return 0;
        if(mode=="abnormal-exit")return 9;
        for(;;)pause();
    }
    QTemporaryDir directory;assert(directory.isValid());
    const auto capturePath=directory.filePath("capture");
    qputenv("ATOK_TEST_AUDIO_CAPTURE",capturePath.toUtf8());
    atok::detail::AudioPlayer player(QCoreApplication::applicationFilePath());
    assert(!player.isPlaying()&&!QFile::exists(capturePath));
    atok::detail::Sound sound{"MP3",{0xff,0xf3,0x80,0}};
    const auto previousHandler = qInstallMessageHandler(captureDiagnostic);
    atok::detail::AudioPlayer missing(directory.filePath("missing-player"));
    assert(!missing.play(sound));
    assert(diagnostics.join('\n').contains("audio playback: start failed"));
    assert(diagnostics.filter("audio playback: start failed").size()==1);
    qInstallMessageHandler(previousHandler);
    assert(player.play(sound));
    assert(waitFor([&]{return QFile::exists(capturePath);}));
    QFile capture(capturePath);assert(capture.open(QIODevice::ReadOnly));
    auto first=capture.readAll();capture.close();
    const pid_t firstPid=first.left(first.indexOf('\n')).toInt();
    assert(firstPid>0&&first.mid(first.indexOf('\n')+1)==QByteArray::fromRawData("\xff\xf3\x80\0",4));
    assert(player.isPlaying());
    assert(QFile::remove(capturePath));
    assert(player.play(sound));
    assert(waitFor([&]{return QFile::exists(capturePath);}));
    assert(kill(firstPid,0)==-1&&errno==ESRCH); // no concurrent playback
    capture.setFileName(capturePath);assert(capture.open(QIODevice::ReadOnly));
    auto second=capture.readAll();capture.close();
    const pid_t secondPid=second.left(second.indexOf('\n')).toInt();
    assert(secondPid!=firstPid);
    player.stop();
    assert(waitFor([&]{return !player.isPlaying();}));
    assert(kill(secondPid,0)==-1&&errno==ESRCH);
    assert(QFile::remove(capturePath));
    atok::detail::Sound wav{"WAV",{
        'R','I','F','F',38,0,0,0,'W','A','V','E',
        'f','m','t',' ',16,0,0,0,1,0,1,0,0x40,0x1f,0,0,
        0x40,0x1f,0,0,1,0,8,0,'d','a','t','a',2,0,0,0,0x80,0x80}};
    assert(player.play(wav));assert(waitFor([&]{return QFile::exists(capturePath);}));
    assert(capture.open(QIODevice::ReadOnly));auto waveCapture=capture.readAll();capture.close();
    assert(waveCapture.mid(waveCapture.indexOf('\n')+1)==QByteArray(
        reinterpret_cast<const char*>(wav.data.data()),static_cast<qsizetype>(wav.data.size())));
    player.stop();assert(!player.isPlaying());
    assert(QFile::remove(capturePath));
    diagnostics.clear();
    qInstallMessageHandler(captureDiagnostic);
    qputenv("ATOK_TEST_AUDIO_MODE","normal-exit");
    assert(player.play(sound));
    assert(waitFor([&]{return !player.isPlaying();}));
    assert(diagnostics.isEmpty());
    QFile::remove(capturePath);
    qputenv("ATOK_TEST_AUDIO_MODE","abnormal-exit");
    assert(player.play(sound));
    assert(waitFor([&]{return !player.isPlaying();}));
    assert(diagnostics.filter("audio playback: player exited abnormally").size()==1);
    QFile::remove(capturePath);
    qputenv("ATOK_TEST_AUDIO_MODE","normal-exit");
    assert(player.play(sound));
    assert(waitFor([&]{return !player.isPlaying();}));
    assert(diagnostics.filter("audio playback: player exited abnormally").size()==1);
    QFile::remove(capturePath);
    qputenv("ATOK_TEST_AUDIO_MODE","abnormal-exit");
    assert(player.play(sound));
    assert(waitFor([&]{return !player.isPlaying();}));
    assert(diagnostics.filter("audio playback: player exited abnormally").size()==2);
    QFile::remove(capturePath);
    qputenv("ATOK_TEST_AUDIO_MODE","close");
    sound.data.resize(4u*1024u*1024u);
    assert(player.play(sound));
    assert(waitFor([&]{return !player.isPlaying();}));
    assert(diagnostics.filter("audio playback: send failed").size()==1);
    assert(diagnostics.filter("audio playback: player exited abnormally").size()==2);
    qputenv("ATOK_TEST_AUDIO_MODE","hold");
    sound.data.resize(4);
    player.stop();
    diagnostics.clear();
    assert(player.play(sound));
    assert(waitFor([&]{return QFile::exists(capturePath);}));
    QFile::remove(capturePath);
    player.stop();
    assert(diagnostics.isEmpty());
    qInstallMessageHandler(previousHandler);
    assert(!player.play({"MP3",{'I','D','3'}}));
    assert(!player.play({"GIF",sound.data}));
    sound.data.resize(4u*1024u*1024u+1);
    assert(!player.play(sound));
    assert(!player.isPlaying());
}
