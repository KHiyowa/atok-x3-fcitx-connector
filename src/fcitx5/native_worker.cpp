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
    if (terminating_) {
        error = "previous native ATOK worker is still awaiting reaping";
        return false;
    }
    if (pid_ > 0) return true;
    // A previous generation may have been reaped by exited() without stop().
    // Release only its pinned socket/directory before creating the next one.
    cleanupGeneration();
    std::string directory;
    if (!privateRuntime(directory, error)) return false;
    // Every spawn gets a fresh, unpredictable 0700 generation directory below
    // the validated private runtime root. The socket lives inside it, so a
    // stale or live legacy worker.sock (or any unrelated file) in the runtime
    // root is never reused, blocked on, or removed, and a previous worker that
    // exited on a signal and left its socket behind cannot poison the next
    // login: the next generation simply creates a different directory.
    std::string tmpl = directory + "/generation-XXXXXX";
    std::vector<char> buffer(tmpl.begin(), tmpl.end());
    buffer.push_back('\0');
    if (!mkdtemp(buffer.data())) {
        error = "cannot create private ATOK worker generation directory";
        return false;
    }
    generationDirectory_.assign(buffer.data());
    // Pin this generation's own directory immediately, before anything can be
    // renamed over it: the descriptor anchors later openat/unlinkat calls and
    // the dev/ino is what lets cleanup prove the name still means our directory.
    generationFd_ = open(generationDirectory_.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    struct stat generation{};
    if (generationFd_ < 0 || fstat(generationFd_, &generation) < 0 ||
        !S_ISDIR(generation.st_mode) || generation.st_uid != geteuid() ||
        (generation.st_mode & 0077)) {
        error = "ATOK worker generation directory is unsafe";
        abortGeneration();
        return false;
    }
    generationDevice_ = generation.st_dev;
    generationInode_ = generation.st_ino;
    // Anchor the private runtime root too, so a replaced parent cannot redirect
    // the directory removal below into an unknown tree.
    runtimeFd_ = open(directory.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    socketPinned_ = false;
    socketDevice_ = 0;
    socketInode_ = 0;
    socketPath_ = generationDirectory_ + "/worker.sock";
    if (socketPath_.size() >= sizeof(((sockaddr_un *)nullptr)->sun_path)) {
        // Only remove the directory mkdtemp just gave us, and only while it is
        // still empty; rmdir fails closed if anything unexpected is inside.
        error = "ATOK worker socket path exceeds Unix socket limit";
        abortGeneration();
        return false;
    }
    if (access(executable_.c_str(), X_OK) < 0 || access(lePath_.c_str(), R_OK) < 0) {
        abortGeneration();
        error = "installed worker or ATOK LE is unavailable";
        return false;
    }
    if (!privateStore(storePath_, error)) {
        abortGeneration();
        return false;
    }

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
        abortGeneration();
        error = std::string("cannot start native ATOK worker: ") + std::strerror(rc);
        return false;
    }
    pid_ = child;
    exitStatus_ = -1; /* Never carry a previous worker's status into a new one. */
    return true;
}

bool NativeWorker::ready() const {
    if (socketPath_.empty()) return false;
    // The socket only belongs to this generation while it still lives in the
    // directory created for it. A renamed-and-replaced directory (different
    // inode, or a symlink) is rejected before anything is pinned, so neither a
    // replacement socket nor a replacement directory can ever be adopted.
    struct stat dir{};
    if (lstat(generationDirectory_.c_str(), &dir) != 0 || !S_ISDIR(dir.st_mode) ||
        dir.st_dev != generationDevice_ || dir.st_ino != generationInode_) return false;
    struct stat st{};
    if (lstat(socketPath_.c_str(), &st) != 0 || !S_ISSOCK(st.st_mode) ||
        st.st_uid != geteuid() || (st.st_mode & 0077)) return false;
    // The first identity observed for this generation is immutable. Later
    // calls may only confirm it: a different inode (or device) at the same path
    // is a replacement and is rejected here, never adopted, so the inode
    // cleanup may remove remains exactly the one this supervisor spawned.
    if (socketPinned_)
        return st.st_dev == socketDevice_ && st.st_ino == socketInode_;
    // First observation, made while the child is known to be starting. Pin it
    // so a later replacement can no longer be mistaken for our own socket.
    socketPinned_ = true;
    socketDevice_ = st.st_dev;
    socketInode_ = st.st_ino;
    return true;
}

void NativeWorker::closeGenerationDescriptors() {
    if (generationFd_ >= 0) { close(generationFd_); generationFd_ = -1; }
    if (runtimeFd_ >= 0) { close(runtimeFd_); runtimeFd_ = -1; }
}

void NativeWorker::abortGeneration() {
    // start() failed before a child owned anything. Drop the anchors and remove
    // only the fresh, still-empty directory mkdtemp just created for us -- and
    // only while the path still names the pinned inode. rmdir fails closed if
    // anything unexpected already appeared inside it.
    closeGenerationDescriptors();
    if (!generationDirectory_.empty()) {
        struct stat current{};
        if (generationInode_ != 0 && lstat(generationDirectory_.c_str(), &current) == 0 &&
            S_ISDIR(current.st_mode) && current.st_dev == generationDevice_ &&
            current.st_ino == generationInode_)
            rmdir(generationDirectory_.c_str());
        generationDirectory_.clear();
    }
    socketPinned_ = false;
    socketDevice_ = 0;
    socketInode_ = 0;
    generationDevice_ = 0;
    generationInode_ = 0;
}

void NativeWorker::cleanupGeneration() {
    if (generationDirectory_.empty()) { closeGenerationDescriptors(); return; }
    // Prove the path still names the very directory this generation created:
    // lstat never follows a final symlink, and a rename-and-replace leaves a
    // different inode, so a replaced generation directory is left untouched --
    // neither its contents nor the directory itself are ever removed.
    struct stat directory{};
    const bool ownedDirectory =
        lstat(generationDirectory_.c_str(), &directory) == 0 && S_ISDIR(directory.st_mode) &&
        directory.st_uid == geteuid() && directory.st_dev == generationDevice_ &&
        directory.st_ino == generationInode_;
    if (ownedDirectory && socketPinned_) {
        struct stat st{};
        // Anchored at the opened generation directory: fstatat/unlinkat never
        // follow a symlink and cannot be redirected if the name was moved.
        const bool observed = generationFd_ >= 0
            ? fstatat(generationFd_, "worker.sock", &st, AT_SYMLINK_NOFOLLOW) == 0
            : lstat(socketPath_.c_str(), &st) == 0;
        // Remove only the socket inode this supervisor pinned, while it is
        // still an owned socket. Any replacement (different inode, another
        // type, foreign owner) is left untouched and the rmdir below fails
        // closed on the non-empty directory. Nothing is removed at all when no
        // socket was ever observed: an unproven path is preserved.
        if (observed && S_ISSOCK(st.st_mode) && st.st_uid == geteuid() &&
            st.st_dev == socketDevice_ && st.st_ino == socketInode_) {
            if (generationFd_ >= 0) unlinkat(generationFd_, "worker.sock", 0);
            else unlink(socketPath_.c_str());
        }
    }
    if (ownedDirectory) {
        // Only ever removes this generation's own directory, and only when
        // empty; unrelated user files keep the directory in place for a later
        // generation. unlinkat(AT_REMOVEDIR) is anchored at the private runtime
        // root so a replaced parent cannot redirect it.
        if (runtimeFd_ >= 0) {
            const auto slash = generationDirectory_.rfind('/');
            const std::string name = slash == std::string::npos
                ? generationDirectory_ : generationDirectory_.substr(slash + 1);
            unlinkat(runtimeFd_, name.c_str(), AT_REMOVEDIR);
        } else {
            rmdir(generationDirectory_.c_str());
        }
    }
    closeGenerationDescriptors();
    generationDirectory_.clear();
    socketPinned_ = false;
    socketDevice_ = 0;
    socketInode_ = 0;
    generationDevice_ = 0;
    generationInode_ = 0;
}

bool NativeWorker::exited() {
    if (pid_ <= 0) { terminating_ = false; return true; }
    int status = 0;
    pid_t result = waitpid(pid_, &status, WNOHANG);
    if (result == pid_) {
        exitStatus_=status;
        pid_=-1;
        cleanupGeneration();
        terminating_ = false;
        return true;
    }
    if (result < 0 && errno == ECHILD) {
        pid_=-1;
        exitStatus_=-1; /* Reaped elsewhere: do not present a stale status. */
        cleanupGeneration();
        terminating_ = false;
        return true;
    }
    return false;
}

void NativeWorker::terminate() {
    if (pid_ > 0 && !terminating_) {
        kill(pid_, SIGTERM);
        terminating_ = true;
    }
}

void NativeWorker::escalate() {
    if (pid_ > 0 && terminating_) kill(pid_, SIGKILL);
}

void NativeWorker::stop() {
    // The child may already have been reaped by exited(); the private
    // generation directory and (when an inode was pinned) our own socket are
    // still cleaned up in that case, while unknown paths are preserved.
    if (pid_ <= 0) { cleanupGeneration(); terminating_ = false; return; }
    // No socket inode is captured here. The only trustworthy observation is the
    // one ready() made while the child was starting, so a path that was never
    // observed -- or was replaced after ready() pinned it -- is preserved
    // rather than adopted and deleted.
    bool reaped = false;
    for (int attempt = 0; attempt < 50; ++attempt) {
        int status = 0;
        pid_t result = waitpid(pid_, &status, WNOHANG);
        if (result == pid_) {
            exitStatus_ = status;
            reaped = true;
            break;
        }
        if (result < 0 && errno == ECHILD) { exitStatus_ = -1; reaped = true; break; }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    if (!reaped) {
        kill(pid_, SIGTERM);
        for (int attempt = 0; attempt < 25; ++attempt) {
            int status = 0;
            pid_t result = waitpid(pid_, &status, WNOHANG);
            if (result == pid_) {
                exitStatus_ = status;
                reaped = true;
                break;
            }
            if (result < 0 && errno == ECHILD) { exitStatus_ = -1; reaped = true; break; }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
    }
    if (!reaped) {
        kill(pid_, SIGKILL);
        int status = 0;
        pid_t result;
        do { result = waitpid(pid_, &status, 0); } while (result < 0 && errno == EINTR);
        /* A failed final reap must not fabricate status 0 (a successful exit). */
        exitStatus_ = result == pid_ ? status : -1;
    }
    pid_ = -1;
    cleanupGeneration();
    terminating_ = false;
}
} // namespace atok
