#include "audio_player.h"

#include <QByteArray>
#include <QDebug>

namespace atok::detail {

AudioPlayer::AudioPlayer(QString executable) : executable_(std::move(executable))
{
    process_.setStandardOutputFile(QProcess::nullDevice());
    process_.setStandardErrorFile(QProcess::nullDevice());
}

void AudioPlayer::reportFailure(const char *message)
{
    if (failureReported_ || intentionalStop_) return;
    failureReported_ = true;
    qWarning().noquote() << message;
}

AudioPlayer::~AudioPlayer()
{
    stop();
}

bool AudioPlayer::play(const Sound &sound)
{
    if (!validSound(sound.format, sound.data)) return false;

    stop();
    failureReported_ = false;
    intentionalStop_ = false;
    const bool mp3 = sound.format == "MP3";
    const QStringList arguments{
        QStringLiteral("-nodisp"), QStringLiteral("-autoexit"),
        QStringLiteral("-loglevel"), QStringLiteral("error"),
        QStringLiteral("-f"), mp3 ? QStringLiteral("mp3") : QStringLiteral("wav"),
        QStringLiteral("-protocol_whitelist"), QStringLiteral("pipe"),
        QStringLiteral("-i"), QStringLiteral("pipe:0")
    };
    process_.setProcessChannelMode(QProcess::SeparateChannels);
    QObject::disconnect(errorConnection_);
    QObject::disconnect(finishedConnection_);
    errorConnection_ = QObject::connect(&process_, &QProcess::errorOccurred, &process_,
        [this](QProcess::ProcessError error) {
            if (error == QProcess::FailedToStart || error == QProcess::Crashed) return;
            if (error == QProcess::WriteError)
                reportFailure("audio playback: send failed");
        });
    finishedConnection_ = QObject::connect(&process_,
        qOverload<int, QProcess::ExitStatus>(&QProcess::finished), &process_,
        [this](int code, QProcess::ExitStatus status) {
            if (status == QProcess::CrashExit || code != 0)
                reportFailure("audio playback: player exited abnormally");
        });
    process_.start(executable_, arguments, QIODevice::WriteOnly);
    if (!process_.waitForStarted(1000)) {
        reportFailure("audio playback: start failed");
        stop();
        return false;
    }

    const QByteArray bytes(reinterpret_cast<const char *>(sound.data.data()),
                           static_cast<qsizetype>(sound.data.size()));
    if (process_.write(bytes) != bytes.size()) {
        reportFailure("audio playback: send failed");
        stop();
        return false;
    }
    process_.closeWriteChannel();
    return true;
}

void AudioPlayer::stop()
{
    intentionalStop_ = true;
    if (process_.state() == QProcess::NotRunning) {
        // Collect the finished notification/status before a later start.
        process_.waitForFinished(0);
        intentionalStop_ = false;
        return;
    }
    process_.terminate();
    if (!process_.waitForFinished(150)) {
        process_.kill();
        process_.waitForFinished(300);
    }
    intentionalStop_ = false;
}

bool AudioPlayer::isPlaying() const
{
    return process_.state() != QProcess::NotRunning;
}

}
