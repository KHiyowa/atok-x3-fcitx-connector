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
#include <algorithm>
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
    struct Case { bool installed; bool dicut; uint32_t expected; const char *why; };
    const Case cases[] = {
        {true, false, WireCreateNativeGui, "installed endpoint must request the native-gui role"},
        {false, false, CreateGui, "fresh native save opt-in must keep CreateGui"},
        {true, true, 16, "installed dictionary endpoint must request the dedicated native DicUT role"},
        {false, true, CreateDicut, "fresh dictionary endpoint must retain the legacy fresh DicUT role"},
    };
    for (const auto &item : cases) {
        fcitx::EventLoop loop;
        std::vector<Request> worker;
        AuxService service(loop,
            [&](Request q) { worker.push_back(std::move(q)); return true; },
            [] { return std::optional<AuxService::Binding>{{11, 1}}; }, [] { return 42u; }, {},
            /*allowKanaSave=*/false, /*SaveCallback=*/{}, /*allowNativeSave=*/true,
            /*allowDicutInitialView=*/item.dicut, /*installed=*/item.installed);
        const auto path = dir.path + (item.installed ? "/aux-installed.sock" : "/aux-fresh.sock");
        check(service.start(path), "installed role endpoint");
        int gui = connectGui(path);
        writeAll(gui, frame(item.dicut ? CreateDicut : Create, 1, 1));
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

Bytes auxGetPayload() {
    // Valid read-only PropertyAux request; only the DicUT role may refuse it.
    return integers({4, 7, 0, 7, 0, 0xff200000, 0, 0, 0, 0, 0});
}

Bytes nativeSavePayload() {
    // Valid PropertyAux native Save request; only the DicUT role may refuse it.
    Bytes out = integers({4, 4, 2, 4, 2, 0x04200008, 17});
    put(out, 2); out.push_back(0); out.push_back('a');
    put(out, 2); out.push_back(0); out.push_back('b');
    return out;
}

// A dedicated dictionary session must not borrow PropertyAux Save or input
// routing from the installed settings role.
void installedDicutIsolationTest() {
    TempDir dir;
    fcitx::EventLoop loop;
    std::vector<Request> worker;
    AuxService service(loop,
        [&](Request q) { worker.push_back(std::move(q)); return true; },
        [] { return std::optional<AuxService::Binding>{{11, 1}}; }, [] { return 42u; }, {},
        /*allowKanaSave=*/false, /*SaveCallback=*/{}, /*allowNativeSave=*/true,
        /*allowDicutInitialView=*/true, /*installed=*/true);
    const auto path = dir.path + "/aux-installed-dicut.sock";
    check(service.start(path), "installed DicUT endpoint");
    int gui = connectGui(path);
    writeAll(gui, frame(CreateDicut, 1, 1));
    unsigned ticks = 0, phase = 0;
    Bytes received;
    std::vector<Reply> replies;
    auto hasReply = [&](uint32_t id) {
        return std::any_of(replies.begin(), replies.end(),
                           [id](const Reply &r) { return r.request == id; });
    };
    auto replyFor = [&](uint32_t id) -> const Reply & {
        for (const auto &r : replies) if (r.request == id) return r;
        throw std::runtime_error("missing DicUT isolation reply");
    };
    auto timer = loop.addTimeEvent(CLOCK_MONOTONIC, fcitx::now(CLOCK_MONOTONIC) + 1000, 1000,
        [&](fcitx::EventSourceTime *source, uint64_t) {
            check(++ticks < 1000, "installed DicUT isolation timeout");
            if (phase == 0 && !worker.empty()) {
                check(worker.size() == 1 && worker[0].type == CreateNativeDicut &&
                      worker[0].session == 42, "installed DicUT uses the dedicated native role");
                Reply done{};
                done.type = Done;
                done.session = worker[0].session;
                check(service.onReply(worker[0], done), "installed DicUT completion routed");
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
            if (phase == 1 && hasReply(1)) {
                writeAll(gui, frame(Key, 2, 1, integers({65, 97, 0})));
                writeAll(gui, frame(AuxGet, 3, 1, auxGetPayload()));
                writeAll(gui, frame(NativeAuxSave, 4, 1, nativeSavePayload()));
                phase = 2;
            }
            if (phase == 2 && hasReply(2) && hasReply(3) && hasReply(4)) {
                for (uint32_t id = 2; id <= 4; ++id)
                    check(replyFor(id).type == Error, "DicUT role must reject cross-tool routing");
                check(worker.size() == 1, "cross-tool requests must not reach the worker");
                loop.exit();
                return true;
            }
            source->setNextInterval(1000);
            source->setOneShot();
            return true;
        });
    check(loop.exec(), "installed DicUT event loop");
    close(gui);
    std::cout << "PASS installed DicUT uses type 16 and refuses PropertyAux/key cross-tool routing\n";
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

    auto runOnce = [&](bool installedGui, bool installedDicut) {
        unlink(record.c_str());
        NativeWorker worker;
        worker.setInstalledGui(installedGui);
        worker.setInstalledDicut(installedDicut);
        std::string error;
        const bool started = worker.start(error);
        check(started, error.c_str());
        for (int i = 0; i < 400 && !worker.ready(); ++i)
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        check(worker.ready(), "mock worker socket readiness");
        const std::string workerSocket = worker.socketPath();
        check(workerSocket != runtime + "/atokx3/worker.sock",
              "each spawn must not reuse the fixed legacy worker socket path");
        std::ifstream in(record);
        std::vector<std::string> lines;
        std::string line;
        while (std::getline(in, line)) lines.push_back(line);
        worker.stop();
        // The supervisor removes only its own per-generation socket inode.
        check(access(workerSocket.c_str(), F_OK) != 0,
              "supervisor must clean up its own per-generation worker socket");
        return lines;
    };

    const auto plain = runOnce(false, false);
    const auto settings = runOnce(true, false);
    const auto dictionary = runOnce(false, true);
    const auto both = runOnce(true, true);
    check(plain.size() == 5, "plain native startup keeps the five-argument contract");
    check(plain[2] == "--native-store" && plain[3] == data + "/atokx3/le-store", "plain store contract");
    check(plain[4] == "SAVE=None", "plain native worker must not grant the installed save role");
    check(settings.size() == 6 && settings[4] == "--native-gui", "settings-only worker appends only the GUI flag");
    check(settings[5] == "SAVE=1", "settings-only worker grants the GUI-local save role");
    check(dictionary.size() == 6 && dictionary[4] == "--native-dicut", "dictionary-only worker appends only the dictionary flag");
    check(dictionary[5] == "SAVE=None", "dictionary-only worker must not inherit the settings save role");
    check(both.size() == 7 && both[4] == "--native-gui" && both[5] == "--native-dicut",
          "combined worker appends both installed capability flags");
    check(both[6] == "SAVE=1", "combined worker still grants only the settings save role");
    std::cout << "PASS installed native worker appends GUI/dictionary flags independently; plain startup unchanged\n";
}
} // namespace

int main() {
    try {
        installedRoleMappingTest();
        installedDicutIsolationTest();
        installedWorkerArgvTest();
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL " << e.what() << '\n';
        return 1;
    }
}
