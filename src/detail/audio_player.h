#pragma once

#include "detail_model.h"

#include <QProcess>
#include <QString>

namespace atok::detail {

class AudioPlayer {
public:
    explicit AudioPlayer(QString executable = QStringLiteral("/usr/bin/ffplay"));
    ~AudioPlayer();

    AudioPlayer(const AudioPlayer &) = delete;
    AudioPlayer &operator=(const AudioPlayer &) = delete;

    bool play(const Sound &sound);
    void stop();
    bool isPlaying() const;

private:
    QString executable_;
    QProcess process_;
};

}
