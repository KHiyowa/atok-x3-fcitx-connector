#include "audio_player.h"

#include <QByteArray>

namespace atok::detail {

AudioPlayer::AudioPlayer(QString executable) : executable_(std::move(executable))
{
    process_.setStandardOutputFile(QProcess::nullDevice());
    process_.setStandardErrorFile(QProcess::nullDevice());
}

AudioPlayer::~AudioPlayer()
{
    stop();
}

bool AudioPlayer::play(const Sound &sound)
{
    if (!validSound(sound.format, sound.data)) return false;

    stop();
    const bool mp3 = sound.format == "MP3";
    const QStringList arguments{
        QStringLiteral("-nodisp"), QStringLiteral("-autoexit"),
        QStringLiteral("-loglevel"), QStringLiteral("error"),
        QStringLiteral("-f"), mp3 ? QStringLiteral("mp3") : QStringLiteral("wav"),
        QStringLiteral("-protocol_whitelist"), QStringLiteral("pipe"),
        QStringLiteral("-i"), QStringLiteral("pipe:0")
    };
    process_.setProcessChannelMode(QProcess::SeparateChannels);
    process_.start(executable_, arguments, QIODevice::WriteOnly);
    if (!process_.waitForStarted(1000)) {
        stop();
        return false;
    }

    const QByteArray bytes(reinterpret_cast<const char *>(sound.data.data()),
                           static_cast<qsizetype>(sound.data.size()));
    if (process_.write(bytes) != bytes.size()) {
        stop();
        return false;
    }
    process_.closeWriteChannel();
    return true;
}

void AudioPlayer::stop()
{
    if (process_.state() == QProcess::NotRunning) {
        // Collect the finished notification/status before a later start.
        process_.waitForFinished(0);
        return;
    }
    process_.terminate();
    if (!process_.waitForFinished(150)) {
        process_.kill();
        process_.waitForFinished(300);
    }
}

bool AudioPlayer::isPlaying() const
{
    return process_.state() != QProcess::NotRunning;
}

}
