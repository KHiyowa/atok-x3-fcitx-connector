#include "native_worker.h"
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <spawn.h>
#include <signal.h>
#include <string_view>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <thread>
#include <unistd.h>
#include <vector>
#include <fcntl.h>
#include <pwd.h>

#ifndef ATOK_DEFAULT_WORKER_PATH
#define ATOK_DEFAULT_WORKER_PATH "/usr/lib/atokx3/atok-worker"
#endif
#ifndef ATOK_DEFAULT_LE_PATH
#define ATOK_DEFAULT_LE_PATH "/usr/lib/iiim/le/atokx3/atokx3.so"
#endif

extern char **environ;

namespace atok {
namespace {
constexpr mode_t PrivateMode = 0700;

bool privateStore(std::string &directory, std::string &error) {
    auto *user=getpwuid(geteuid());
    if (!user || !user->pw_name || !*user->pw_name) {
        error="current UID has no passwd entry"; return false;
    }
    const char *data=std::getenv("XDG_DATA_HOME");
    const char *home=std::getenv("HOME");
    if (data && data[0]=='/') directory=data;
    else if (home && home[0]=='/') directory=std::string(home)+"/.local/share";
    else { error="HOME or XDG_DATA_HOME must be absolute"; return false; }
    directory+="/atokx3/le-store";
    const auto privateBegin=directory.size()-std::strlen("atokx3/le-store");
    int fd=open("/",O_RDONLY|O_DIRECTORY|O_CLOEXEC);
    size_t begin=1;
    while (fd>=0 && begin<directory.size()) {
        const auto partBegin=begin;
        auto end=directory.find('/',begin);
        auto part=directory.substr(begin,end==std::string::npos ? end : end-begin);
        begin=end==std::string::npos ? directory.size() : end+1;
        if (part.empty()) continue;
        if (part=="." || part=="..") { close(fd); fd=-1; break; }
        if (mkdirat(fd,part.c_str(),PrivateMode)<0 && errno!=EEXIST) { close(fd); fd=-1; break; }
        int next=openat(fd,part.c_str(),O_RDONLY|O_DIRECTORY|O_NOFOLLOW|O_CLOEXEC);
        close(fd); fd=next;
        if (fd>=0 && partBegin>=privateBegin) {
            struct stat st{};
            if (fstat(fd,&st)<0 || st.st_uid!=geteuid() || (st.st_mode&0077)) { close(fd); fd=-1; }
        }
    }
    if (fd<0) { error="cannot prepare private user store (symlinks and public ATOK directories are rejected)"; return false; }
    close(fd); return true;
}

std::string configuredPath(const char *variable, const char *fallback) {
    const char *value = std::getenv(variable);
    return value && value[0] == '/' ? value : fallback;
}

// A safe installed asset is an absolute, real (lstat, so a final symlink is
// rejected while merged-/usr intermediate symlinks still resolve), regular file
// owned by root or this user and never group/other writable. The worker must be
// executable, the LE module only readable. This never spawns, executes or loads
// the asset; it only inspects it.
bool safeInstalledAsset(const std::string &path, bool executable) {
    struct stat st{};
    if (path.empty() || path[0] != '/' || lstat(path.c_str(), &st) < 0 || !S_ISREG(st.st_mode))
        return false;
    if (st.st_uid != 0 && st.st_uid != geteuid()) return false;
    if (st.st_mode & 0022) return false;
    if (executable) return (st.st_mode & 0111) && access(path.c_str(), X_OK) == 0;
    return access(path.c_str(), R_OK) == 0;
}

bool privateRuntime(std::string &directory, std::string &error) {
    const char *runtime = std::getenv("XDG_RUNTIME_DIR");
    if (!runtime || runtime[0] != '/') {
        error = "XDG_RUNTIME_DIR must be an absolute per-user runtime path";
        return false;
    }
    struct stat st{};
    if (lstat(runtime, &st) < 0 || !S_ISDIR(st.st_mode) || st.st_uid != geteuid() ||
        (st.st_mode & 0077)) {
        error = "XDG_RUNTIME_DIR is not a private directory owned by this user";
        return false;
    }
    directory = std::string(runtime) + "/atokx3";
    if (mkdir(directory.c_str(), PrivateMode) < 0 && errno != EEXIST) {
        error = "cannot create private ATOK runtime directory";
        return false;
    }
    if (lstat(directory.c_str(), &st) < 0 || !S_ISDIR(st.st_mode) ||
        st.st_uid != geteuid() || (st.st_mode & 0077)) {
        error = "ATOK runtime directory is unsafe";
        return false;
    }
    return true;
}

std::vector<std::string> childEnvironment() {
    constexpr std::string_view paths =
        "/opt/atokx3/lib/server:/lib32:/usr/lib32:/lib/i386-linux-gnu:/usr/lib/i386-linux-gnu";
    std::vector<std::string> env;
    bool replaced = false;
    for (char **p = environ; p && *p; ++p) {
        std::string_view item(*p);
        if (item.starts_with("LD_PRELOAD=") || item.starts_with("LD_AUDIT=")) {
            continue;
        } else if (item.starts_with("LD_LIBRARY_PATH=")) {
            env.emplace_back("LD_LIBRARY_PATH=" + std::string(paths) + ":" +
                             std::string(item.substr(sizeof("LD_LIBRARY_PATH=") - 1)));
            replaced = true;
        } else {
            env.emplace_back(item);
        }
    }
    if (!replaced) env.emplace_back("LD_LIBRARY_PATH=" + std::string(paths));
    return env;
}
} // namespace

NativeWorker::NativeWorker()
    : executable_(configuredPath("ATOKX3_NATIVE_WORKER", ATOK_DEFAULT_WORKER_PATH)),
      lePath_(configuredPath("ATOKX3_LE_MODULE", ATOK_DEFAULT_LE_PATH)) {}
NativeWorker::~NativeWorker() { stop(); }

bool NativeWorker::installedAvailable() {
    // Detect a complete installed payload from the configured overrides or the
    // compiled-in default paths only. The installer drops the worker and LE into
    // the system library directory, so their presence is what lets installed
    // settings mode turn on without the user editing the desktop environment.
    return safeInstalledAsset(configuredPath("ATOKX3_NATIVE_WORKER", ATOK_DEFAULT_WORKER_PATH), true) &&
           safeInstalledAsset(configuredPath("ATOKX3_LE_MODULE", ATOK_DEFAULT_LE_PATH), false);
}

std::string NativeWorker::settingsSocketPath() {
    std::string directory, error;
    if (!privateRuntime(directory, error)) return {};
    return directory + "/settings.sock";
}

bool NativeWorker::installedGuiSocketPath(std::string &path, std::string &error) {
    std::string directory;
    if (!privateRuntime(directory, error)) return false;
    path = directory + "/aux.sock";
    return true;
}

bool NativeWorker::start(std::string &error) {
    if (pid_ > 0) return true;
    std::string directory;
    if (!privateRuntime(directory, error)) return false;
    socketPath_ = directory + "/worker.sock";
    if (socketPath_.size() >= sizeof(((sockaddr_un *)nullptr)->sun_path)) {
        error = "ATOK worker socket path exceeds Unix socket limit";
        return false;
    }
    struct stat st{};
    if (lstat(socketPath_.c_str(), &st) == 0 || errno != ENOENT) {
        error = "worker socket path already exists; refusing to remove or reuse it";
        return false;
    }
    if (access(executable_.c_str(), X_OK) < 0 || access(lePath_.c_str(), R_OK) < 0) {
        error = "installed worker or ATOK LE is unavailable";
        return false;
    }
    if (!privateStore(storePath_,error)) return false;

    std::vector<std::string> environment = childEnvironment();
    if (installedGui_) {
        // The installed settings GUI may save through this worker only.
        bool replaced = false;
        constexpr std::string_view save = "ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=";
        for (auto &entry : environment) {
            if (entry.starts_with(save)) { entry = "ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1"; replaced = true; }
        }
        if (!replaced) environment.emplace_back("ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE=1");
    }
    std::vector<char *> envp;
    envp.reserve(environment.size() + 1);
    for (auto &entry : environment) envp.push_back(entry.data());
    envp.push_back(nullptr);
    char nativeStore[]="--native-store";
    char nativeGui[]="--native-gui";
    char nativeDicut[]="--native-dicut";
    std::vector<char *> argv{executable_.data(), lePath_.data(), socketPath_.data(), nativeStore, storePath_.data()};
    // The plain native startup contract (LE socket --native-store store) stays
    // five arguments. Each installed capability appends only its own flag, so a
    // settings-only start never advertises the dictionary role and vice versa.
    if (installedGui_) argv.push_back(nativeGui);
    if (installedDicut_) argv.push_back(nativeDicut);
    argv.push_back(nullptr);
    pid_t child = -1;
    int rc = posix_spawn(&child, executable_.c_str(), nullptr, nullptr, argv.data(), envp.data());
    if (rc != 0) {
        error = std::string("cannot start native ATOK worker: ") + std::strerror(rc);
        return false;
    }
    pid_ = child;
    exitStatus_ = -1; /* Never carry a previous worker's status into a new one. */
    return true;
}

bool NativeWorker::ready() const {
    if (socketPath_.empty()) return false;
    struct stat st{};
    return lstat(socketPath_.c_str(), &st) == 0 && S_ISSOCK(st.st_mode) &&
           st.st_uid == geteuid() && !(st.st_mode & 0077);
}

bool NativeWorker::exited() {
    if (pid_ <= 0) return true;
    int status = 0;
    pid_t result = waitpid(pid_, &status, WNOHANG);
    if (result == pid_) {
        exitStatus_=status;
        pid_=-1;
        return true;
    }
    if (result < 0 && errno == ECHILD) {
        pid_=-1;
        exitStatus_=-1; /* Reaped elsewhere: do not present a stale status. */
        return true;
    }
    return false;
}

void NativeWorker::stop() {
    if (pid_ <= 0) return;
    for (int attempt = 0; attempt < 50; ++attempt) {
        int status = 0;
        pid_t result = waitpid(pid_, &status, WNOHANG);
        if (result == pid_) {
            exitStatus_ = status;
            pid_ = -1;
            return;
        }
        if (result < 0 && errno == ECHILD) { pid_ = -1; exitStatus_ = -1; return; }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    kill(pid_, SIGTERM);
    for (int attempt = 0; attempt < 25; ++attempt) {
        int status = 0;
        pid_t result = waitpid(pid_, &status, WNOHANG);
        if (result == pid_) {
            exitStatus_ = status;
            pid_ = -1;
            return;
        }
        if (result < 0 && errno == ECHILD) { pid_ = -1; exitStatus_ = -1; return; }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    kill(pid_, SIGKILL);
    int status = 0;
    pid_t result;
    do { result = waitpid(pid_, &status, 0); } while (result < 0 && errno == EINTR);
    /* A failed final reap must not fabricate status 0 (a successful exit). */
    exitStatus_ = result == pid_ ? status : -1;
    pid_ = -1;
}
} // namespace atok
