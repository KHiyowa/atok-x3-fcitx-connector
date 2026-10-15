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
    void stop();
    const std::string &socketPath() const { return socketPath_; }
    static std::string settingsSocketPath();

private:
    std::string executable_;
    std::string lePath_;
    std::string socketPath_;
    std::string storePath_;
    pid_t pid_ = -1;
    mutable int exitStatus_ = -1;
};
} // namespace atok
#endif
