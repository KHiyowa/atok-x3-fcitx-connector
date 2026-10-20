#ifndef ATOK_FCITX_NATIVE_WORKER_H
#define ATOK_FCITX_NATIVE_WORKER_H

#include <string>
#include <sys/types.h>

namespace atok {
class NativeWorker {
public:
    NativeWorker();
    ~NativeWorker();
    NativeWorker(const NativeWorker &) = delete;
    NativeWorker &operator=(const NativeWorker &) = delete;

    bool start(std::string &error);
    bool ready() const;
    bool exited();
    int exitStatus() const { return exitStatus_; }
    pid_t pid() const { return pid_; }
    void stop();
    const std::string &socketPath() const { return socketPath_; }
    // Append --native-gui and authorize the installed GUI-local save role.
    void setInstalledGui(bool enabled) { installedGui_ = enabled; }
    // Append --native-dicut and authorize the installed native-store dictionary
    // role. Kept separate from setInstalledGui so a settings-only start never
    // grants (or advertises) the dictionary capability.
    void setInstalledDicut(bool enabled) { installedDicut_ = enabled; }
    static std::string settingsSocketPath();
    // Private per-user AUX endpoint used by the installed settings GUI.
    static bool installedGuiSocketPath(std::string &path, std::string &error);
    // True when the installed native payload (the configured or compiled default
    // worker plus its ATOK LE module) is safely present, so installed settings
    // mode can be enabled without any environment opt-in. Only lstat/access on
    // the paths is performed; nothing is spawned, executed or loaded.
    static bool installedAvailable();

private:
    std::string executable_;
    std::string lePath_;
    std::string socketPath_;
    std::string storePath_;
    bool installedGui_ = false;
    bool installedDicut_ = false;
    pid_t pid_ = -1;
    mutable int exitStatus_ = -1;
};
} // namespace atok
#endif
