#pragma once

#include <QDBusConnection>
#include <QObject>
#include <QString>

class QDBusPendingCallWatcher;
class QDBusServiceWatcher;
class QTemporaryFile;
class QTimer;

namespace atok::detail {

// Owns only its nonce-named KWin script. All D-Bus work is asynchronous.
class PlacementScript final : public QObject {
    Q_OBJECT
public:
    explicit PlacementScript(QObject *parent=nullptr);
    explicit PlacementScript(QString pane, QObject *parent=nullptr);
    explicit PlacementScript(const QDBusConnection &bus, QObject *parent=nullptr);
    PlacementScript(const QDBusConnection &bus, QString pane, QObject *parent=nullptr);
    ~PlacementScript() override;
    bool start();
    void stop();
    bool running() const { return running_; }
private:
    enum class State { Stopped, Waiting, Loading, Starting, Active, Unloading };
    void retry();
    void ownerChanged(const QString &owner);
    void load();
    void loadVerified();
    void issue(const QString &method, const QVariantList &args, int timeout,
               quint64 epoch, const QString &owner);
    void finished(QDBusPendingCallWatcher *watcher, QString method,
                  quint64 epoch, QString owner);
    void unload();
    QString scriptObject(int id) const;
    QDBusConnection bus_;
    QString pane_;
    QDBusServiceWatcher *serviceWatcher_=nullptr;
    QTimer *retryTimer_=nullptr, *renewTimer_=nullptr;
    QTemporaryFile *scriptFile_=nullptr;
    QString owner_, plugin_;
    State state_=State::Stopped;
    quint64 epoch_=0;
    int scriptId_=-1, retryCount_=0, unloadAttempts_=0;
    bool enabled_=false, stopping_=false, running_=false;
};
}
