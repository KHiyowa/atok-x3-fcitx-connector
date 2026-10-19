// Installed settings scope: the Engine must refuse to grant the installed GUI
// endpoint and the GUI-local save role unless native mode is requested, either
// explicitly (ATOK_FCITX_ENABLE_NATIVE=1) or by a complete installed payload,
// and no explicit isolated worker socket is in use.  A launcher that merely
// exists, a launcher-only payload, or an explicit native disable must never
// grant it.  This is the guard that keeps the existing isolated input trial
// (ATOK_FCITX_SOCKET, no ATOK_AUX_SOCKET) from leaking into the installed
// settings role.
#include "engine.h"
#include <fcitx/instance.h>
#include <fcitx/userinterfacemanager.h>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <getopt.h>
#include <iostream>
#include <stdexcept>
#include <string>
#include <vector>
#include <sys/stat.h>
#include <unistd.h>

using namespace atok;
namespace {
void check(bool ok, const char *why) { if (!ok) throw std::runtime_error(why); }

std::string makeScratch(const char *tag) {
    std::string templ = std::string("/tmp/opencode/") + tag + "-XXXXXX";
    std::vector<char> buffer(templ.begin(), templ.end());
    buffer.push_back('\0');
    char *made = mkdtemp(buffer.data());
    check(made, "installed scope scratch");
    return made;
}

void clearEnvironment() {
    for (const char *key : {"ATOK_FCITX_ALLOW_ISOLATED", "ATOK_FCITX_SOCKET", "ATOK_AUX_SOCKET",
                            "ATOKX3_GUI_LAUNCHER", "ATOK_PROPERTYAUX_LAUNCHER",
                            "ATOK_PROPERTYAUX_SESSION", "ATOK_PROPERTYAUX_PYTHON",
                            "ATOK_FCITX_ENABLE_NATIVE", "ATOKX3_NATIVE_WORKER", "ATOKX3_LE_MODULE"})
        unsetenv(key);
}

std::string safeLauncher(const std::string &scratch) {
    const std::string script = scratch + "/atokx3-tool.py";
    { std::ofstream file(script); file << "#!/usr/bin/python3\nraise SystemExit(0)\n"; }
    check(chmod(script.c_str(), 0700) == 0, "installed launcher mode");
    return script;
}

// Build an Engine under the current environment and report whether the
// installed settings role was granted, optionally exposing whether the Engine
// reads the LE input mode back (required for a genuine post-save mode sync).
bool installedGranted(const std::string &scratch, bool *modeReadback = nullptr, bool *dictionary = nullptr) {
    char arg0[] = "atok-installed-scope", arg1[] = "--disable=all";
    char *args[] = {arg0, arg1};
    optind = 0;
    fcitx::Instance instance(2, args);
    instance.initialize();
    Engine engine(&instance);
    if (dictionary) *dictionary = instance.userInterfaceManager().lookupAction("atokx3-dicut") != nullptr;
    if (modeReadback) *modeReadback = engine.modeReadbackEnabled();
    if (instance.userInterfaceManager().lookupAction("atokx3-propertyaux")) return true;
    struct stat st{};
    return lstat((scratch + "/atokx3/aux.sock").c_str(), &st) == 0;
}
} // namespace

int main() {
    try {
        {
            // Positive control: explicit native enable plus a safe launcher grants.
            const std::string scratch = makeScratch("atok-installed-granted");
            clearEnvironment();
            const std::string script = safeLauncher(scratch);
            setenv("XDG_RUNTIME_DIR", scratch.c_str(), 1);
            setenv("ATOKX3_GUI_LAUNCHER", script.c_str(), 1);
            setenv("ATOK_FCITX_ENABLE_NATIVE", "1", 1);
            bool readback = false;
            check(installedGranted(scratch, &readback), "explicit native enable with a safe launcher must grant");
            check(readback, "the installed settings role must read the LE input mode back");
        }
        {
            // An explicit isolated worker socket takes priority: the isolated
            // input trial must never leak into the installed settings role.
            const std::string scratch = makeScratch("atok-installed-isolated");
            clearEnvironment();
            const std::string script = safeLauncher(scratch);
            setenv("XDG_RUNTIME_DIR", scratch.c_str(), 1);
            setenv("ATOKX3_GUI_LAUNCHER", script.c_str(), 1);
            setenv("ATOK_FCITX_ENABLE_NATIVE", "1", 1);
            setenv("ATOK_FCITX_ALLOW_ISOLATED", "1", 1);
            setenv("ATOK_FCITX_SOCKET", (scratch + "/trial.sock").c_str(), 1);
            bool readback = true;
            check(!installedGranted(scratch, &readback), "an explicit isolated worker socket must not grant the installed GUI");
            check(!readback, "an isolated worker socket must not enable the installed mode readback");
        }
        {
            // Explicit native disable must not grant.
            const std::string scratch = makeScratch("atok-installed-disabled");
            clearEnvironment();
            const std::string script = safeLauncher(scratch);
            setenv("XDG_RUNTIME_DIR", scratch.c_str(), 1);
            setenv("ATOKX3_GUI_LAUNCHER", script.c_str(), 1);
            setenv("ATOK_FCITX_ENABLE_NATIVE", "0", 1);
            bool readback = true;
            check(!installedGranted(scratch, &readback), "an explicit native disable must not grant the installed GUI");
            check(!readback, "an explicit native disable must not enable the installed mode readback");
        }
        {
            // A launcher alone, with the native worker never enabled, must not grant.
            const std::string scratch = makeScratch("atok-installed-launcher-only");
            clearEnvironment();
            const std::string script = safeLauncher(scratch);
            setenv("XDG_RUNTIME_DIR", scratch.c_str(), 1);
            setenv("ATOKX3_GUI_LAUNCHER", script.c_str(), 1);
            bool readback = true;
            check(!installedGranted(scratch, &readback), "a launcher alone must not grant the installed GUI");
            check(!readback, "a launcher alone must not enable the installed mode readback");
        }
        {
            // A complete installed payload must work without requiring users to
            // edit their desktop environment. A launcher alone is insufficient.
            const std::string scratch = makeScratch("atok-installed-complete");
            clearEnvironment();
            const std::string script = safeLauncher(scratch);
            const std::string worker = scratch + "/atok-worker", le = scratch + "/atokx3.so";
            { std::ofstream file(worker); file << "#!/bin/sh\nexit 1\n"; }
            { std::ofstream file(le); file << "synthetic module, not executed"; }
            check(chmod(worker.c_str(),0700)==0,"synthetic installed worker mode");
            setenv("XDG_RUNTIME_DIR", scratch.c_str(), 1);
            setenv("ATOKX3_GUI_LAUNCHER", script.c_str(), 1);
            setenv("ATOKX3_NATIVE_WORKER", worker.c_str(), 1);
            setenv("ATOKX3_LE_MODULE", le.c_str(), 1);
            bool readback = false, dictionary = false;
            check(installedGranted(scratch, &readback, &dictionary), "complete installed payload must register settings without environment opt-in");
            check(readback, "the auto-detected installed payload must read the LE input mode back");
            check(dictionary, "complete installed payload must register DicUT without fresh-trial environment variables");
            setenv("ATOK_FCITX_ENABLE_NATIVE", "0", 1);
            readback = true;
            check(!installedGranted(scratch, &readback, &dictionary), "explicit native disable overrides complete installed payload");
            check(!dictionary, "explicit native disable must not grant installed DicUT");
            check(!readback, "explicit native disable overrides the installed mode readback");
            unsetenv("ATOK_FCITX_ENABLE_NATIVE");
            setenv("ATOK_FCITX_ALLOW_ISOLATED", "1", 1);
            setenv("ATOK_FCITX_SOCKET", (scratch + "/trial.sock").c_str(), 1);
            readback = true;
            check(!installedGranted(scratch, &readback, &dictionary), "isolated socket overrides complete installed payload");
            check(!dictionary, "isolated input without fresh DicUT capability must not grant installed DicUT");
            check(!readback, "isolated socket overrides the installed mode readback");
        }
        std::cout << "PASS installed GUI scope: complete installation or explicit enable; isolated socket, native=0 and launcher-only refuse\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "FAIL " << e.what() << '\n';
        return 1;
    }
}
