#pragma once

#include "detail_model.h"

#include <QProcess>
#include <QString>
#include <QMetaObject>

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
    void reportFailure(const char *message);
    QString executable_;
    QProcess process_;
    bool intentionalStop_ = false;
    bool failureReported_ = false;
    QMetaObject::Connection errorConnection_;
    QMetaObject::Connection finishedConnection_;
};

}
