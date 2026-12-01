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
    void terminate();
    void escalate();
    bool terminating() const { return terminating_; }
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
    // Release the anchored generation/runtime directory descriptors. Held only
    // for the life of one generation so cleanup can act on the exact inodes the
    // supervisor created, never on a path an attacker may have re-pointed.
    void closeGenerationDescriptors();
    // start() failed before a child owned anything: drop the anchors and remove
    // only the fresh, still-empty directory mkdtemp just created for us.
    void abortGeneration();
    // After the child is reaped: remove only this generation's own socket
    // (when its pinned inode still matches) and then the now-empty private
    // generation directory. Unknown replacements and unrelated files stay.
    void cleanupGeneration();

    std::string executable_;
    std::string lePath_;
    std::string socketPath_;
    std::string storePath_;
    // Unpredictable per-spawn 0700 directory under the validated private
    // runtime root. Each generation gets its own directory, so a stale or live
    // legacy socket can never block or be reused by a new worker.
    std::string generationDirectory_;
    // Anchored descriptors and the pinned dev/ino of the generation directory
    // created for this spawn. Both are taken at creation time and stay
    // immutable, so cleanup can prove the path still names our own directory
    // before it ever unlinks or rmdirs anything.
    int generationFd_ = -1;
    int runtimeFd_ = -1;
    dev_t generationDevice_ = 0;
    ino_t generationInode_ = 0;
    bool installedGui_ = false;
    bool installedDicut_ = false;
    pid_t pid_ = -1;
    bool terminating_ = false;
    mutable int exitStatus_ = -1;
    // First socket identity observed while the child was starting. Immutable
    // for the generation: ready() never re-pins and stop() never captures a
    // replacement, so cleanup can only ever remove the inode actually seen.
    mutable bool socketPinned_ = false;
    mutable dev_t socketDevice_ = 0;
    mutable ino_t socketInode_ = 0;
};
} // namespace atok
#endif
