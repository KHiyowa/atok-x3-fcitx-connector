// Installed settings GUI: dedicated RED/GREEN coverage for the Engine-side
// pieces that the standalone launcher test cannot reach.
//
//  * AuxService must translate a GUI-local CREATE into the explicit installed
//    native-store GUI role (wire 15) only when constructed as installed; old
//    kana/native opt-ins alone must keep the legacy CreateGui/Create behaviour.
//  * NativeWorker must append --native-gui and grant the GUI-local save role
//    only for the installed settings role, leaving the plain native startup
//    contract (LE socket --native-store store) untouched.
#include "aux_service.h"
#include "native_worker.h"
#include <fcitx-utils/event.h>
#include <cerrno>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>

using namespace atok;
namespace {
constexpr uint32_t WireCreateNativeGui = 15;

void check(bool ok, const char *why) { if (!ok) throw std::runtime_error(why); }

int connectGui(const std::string &path) {
    int fd = socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    check(fd >= 0, "GUI socket");
    sockaddr_un a{};
    a.sun_family = AF_UNIX;
    check(path.size() < sizeof(a.sun_path), "GUI path length");
    std::strcpy(a.sun_path, path.c_str());
    int rc = connect(fd, reinterpret_cast<sockaddr *>(&a), sizeof(a));
    check(rc == 0 || errno == EINPROGRESS, "GUI connect");
    return fd;
}

void writeAll(int fd, const Bytes &b) {
    size_t off = 0;
    while (off < b.size()) {
        auto n = send(fd, b.data() + off, b.size() - off, MSG_NOSIGNAL);
        if (n < 0 && errno == EINTR) continue;
        check(n > 0, "GUI send");
        off += static_cast<size_t>(n);
    }
}

Bytes frame(uint32_t type, uint32_t id, uint32_t sid, const Bytes &payload = {}) {
    return encode({type, sid, payload}, id);
}

struct TempDir {
    char name[64] = "/tmp/opencode/installed-gui-XXXXXX";
    std::string path;
    TempDir() {
        auto *p = mkdtemp(name);
        check(p, "mkdtemp");
        path = p;
        check(chmod(path.c_str(), 0700) == 0, "chmod temp");
    }
    ~TempDir() { std::error_code ignored; std::filesystem::remove_all(path, ignored); }
};
} // namespace

namespace {
// The installed AuxService alone decides the worker CREATE type.
void installedRoleMappingTest() {
    TempDir dir;
    struct Case { bool installed; uint32_t expected; const char *why; };
    const Case cases[] = {
        {true, WireCreateNativeGui, "installed endpoint must request the native-gui role"},
        {false, CreateGui, "fresh native save opt-in must keep CreateGui"},
    };
    for (const auto &item : cases) {
        fcitx::EventLoop loop;
        std::vector<Request> worker;
        AuxService service(loop,
            [&](Request q) { worker.push_back(std::move(q)); return true; },
            [] { return std::optional<AuxService::Binding>{{11, 1}}; }, [] { return 42u; }, {},
            /*allowKanaSave=*/false, /*SaveCallback=*/{}, /*allowNativeSave=*/true,
            /*allowDicutInitialView=*/false, /*installed=*/item.installed);
        const auto path = dir.path + (item.installed ? "/aux-installed.sock" : "/aux-fresh.sock");
        check(service.start(path), "installed role endpoint");
        int gui = connectGui(path);
        writeAll(gui, frame(Create, 1, 1));
        unsigned ticks = 0, phase = 0;
        Bytes received;
        std::vector<Reply> replies;
        auto timer = loop.addTimeEvent(CLOCK_MONOTONIC, fcitx::now(CLOCK_MONOTONIC) + 1000, 1000,
            [&](fcitx::EventSourceTime *source, uint64_t) {
                check(++ticks < 1000, "installed role timeout");
                if (phase == 0 && !worker.empty()) {
                    const auto &q = worker.front();
                    check(q.session == 42, "GUI context uses the allocator ID");
                    check(q.type == item.expected, item.why);
                    Reply d{};
                    d.type = Done;
                    d.session = q.session;
                    check(service.onReply(q, d), "GUI CREATE completion routed");
                    phase = 1;
                }
                uint8_t buffer[4096];
                for (;;) {
                    auto n = recv(gui, buffer, sizeof(buffer), 0);
                    if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) break;
                    if (n < 0 && errno == EINTR) continue;
                    if (n <= 0) break;
                    received.insert(received.end(), buffer, buffer + n);
                }
                while (received.size() >= 4) {
                    auto n = u32(received.data());
                    if (received.size() < size_t(n) + 4) break;
                    replies.push_back(decode(Bytes(received.begin(), received.begin() + n + 4)));
                    received.erase(received.begin(), received.begin() + n + 4);
                }
                if (phase == 1 && !replies.empty()) {
                    check(replies.back().type == Done && replies.back().session == 1 &&
                          replies.back().code == 0, "CREATE reply only successful DONE");
                    loop.exit();
                    return true;
                }
                source->setNextInterval(1000);
                source->setOneShot();
                return true;
            });
        check(loop.exec(), "installed role event loop");
        close(gui);
        unlink(path.c_str());
    }
    std::cout << "PASS installed GUI CREATE requests the native-gui role; opt-ins alone keep CreateGui\n";
}

// A tiny stand-in worker that records argv and the save environment, then binds
// the worker socket and waits to be terminated.
std::string mockWorker(const std::string &path) {
    std::ofstream f(path);
    f << "#!/usr/bin/python3\n"
         "import os, sys, socket, signal, time\n"
         "with open(os.environ['ATOK_TEST_RECORD'], 'w') as out:\n"
         "    out.write('\\n'.join(sys.argv[1:]) + '\\n')\n"
         "    out.write('SAVE=' + str(os.environ.get('ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE')) + '\\n')\n"
         "s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)\n"
         "s.bind(sys.argv[2])\n"
         "os.chmod(sys.argv[2], 0o600)\n"
         "s.listen(4)\n"
         "signal.signal(signal.SIGTERM, lambda *a: sys.exit(0))\n"
         "while True:\n"
         "    time.sleep(0.05)\n";
    f.close();
    check(chmod(path.c_str(), 0700) == 0, "mock worker mode");
    return path;
}

void installedWorkerArgvTest() {
    TempDir dir;
    const std::string runtime = dir.path + "/run", data = dir.path + "/data";
    check(mkdir(runtime.c_str(), 0700) == 0, "runtime dir");
    check(mkdir(data.c_str(), 0700) == 0, "data dir");
    const std::string le = dir.path + "/libatokx3.so", mock = mockWorker(dir.path + "/mock-worker.py");
    const std::string record = dir.path + "/record";
    { std::ofstream f(le); f << "synthetic"; }
    unsetenv("ATOK_PROPERTYAUX_ALLOW_NATIVE_SAVE");
    setenv("XDG_RUNTIME_DIR", runtime.c_str(), 1);
    setenv("XDG_DATA_HOME", data.c_str(), 1);
    setenv("ATOKX3_NATIVE_WORKER", mock.c_str(), 1);
    setenv("ATOKX3_LE_MODULE", le.c_str(), 1);
    setenv("ATOK_TEST_RECORD", record.c_str(), 1);

    auto runOnce = [&](bool installedGui) {
        unlink(record.c_str());
        NativeWorker worker;
        worker.setInstalledGui(installedGui);
        std::string error;
        const bool started = worker.start(error);
        check(started, error.c_str());
        for (int i = 0; i < 400 && !worker.ready(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        check(worker.ready(), "mock worker socket readiness");
        std::ifstream in(record);
        std::vector<std::string> lines;
        std::string line;
        while (std::getline(in, line)) lines.push_back(line);
        worker.stop();
        unlink((runtime + "/atokx3/worker.sock").c_str());
        return lines;
    };

    const auto plain = runOnce(false);
    const auto installed = runOnce(true);
    check(plain.size() == 5, "plain native startup keeps the five-argument contract");
    check(plain[2] == "--native-store" && plain[3] == data + "/atokx3/le-store", "plain store contract");
    check(plain[4] == "SAVE=None", "plain native worker must not grant the installed save role");
    check(installed.size() == 6 && installed[4] == "--native-gui", "installed worker appends the GUI flag");
    check(installed[5] == "SAVE=1", "installed worker grants the GUI-local save role");
    std::cout << "PASS installed native worker appends --native-gui and grants save; plain startup unchanged\n";
}
} // namespace

int main() {
    try {
        installedRoleMappingTest();
        installedWorkerArgvTest();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL " << e.what() << '\n';
        return 1;
    }
}
