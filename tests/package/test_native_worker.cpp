#include "native_worker.h"
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

int main() {
    char runtime[] = "/tmp/opencode/atok-native-runtime-XXXXXX";
    if (!mkdtemp(runtime) || chmod(runtime, 0700) < 0) {
        std::cerr << "FAIL create private XDG_RUNTIME_DIR\n";
        return 1;
    }
    setenv("XDG_RUNTIME_DIR", runtime, 1);
    atok::NativeWorker worker;
    std::string error;
    if (!worker.start(error)) {
        std::cerr << "FAIL native worker start: " << error << '\n';
        rmdir(runtime);
        return 1;
    }
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    while (!worker.ready() && !worker.exited() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    if (!worker.ready()) {
        std::cerr << "FAIL native worker did not create a private socket\n";
        worker.stop();
        rmdir(runtime);
        return 1;
    }
    std::cout << "READY " << worker.socketPath() << std::endl;
    deadline = std::chrono::steady_clock::now() + std::chrono::seconds(40);
    while (!worker.exited() && std::chrono::steady_clock::now() < deadline)
        std::this_thread::sleep_for(std::chrono::milliseconds(20));
    if (!worker.exited()) {
        std::cerr << "FAIL worker did not exit after IPC STOP\n";
        worker.stop();
        rmdir(runtime);
        return 1;
    }
    if (worker.ready()) {
        std::cerr << "FAIL worker socket remained after shutdown; status=" << worker.exitStatus() << "\n";
        rmdir(runtime);
        return 1;
    }
    rmdir((std::string(runtime) + "/atokx3").c_str());
    rmdir(runtime);
    std::cout << "PASS addon-style native worker spawn, private socket, LE IPC lifecycle\n";
}
