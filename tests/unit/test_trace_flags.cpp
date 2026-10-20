/* Trace policy must stay default-off in a normal build, while a diagnostic
 * bundle enables lifecycle context together with the detail trace.  This test
 * is compiled twice by CMake: once without ATOK_FCITX_TRACE_DETAIL_DEFAULT and
 * once with it, matching the two shipped build modes. */
#include "trace_flags.h"

#include <cstdio>
#include <cstring>

namespace {
int failures;
void check(bool value, const char *label) {
    if (!value) {
        std::fprintf(stderr, "FAIL: %s\n", label);
        ++failures;
    }
}
void expect(const atok::TraceFlags &flags, bool detail, bool lifecycle, const char *label) {
    check(flags.detail == detail, label);
    check(flags.lifecycle == lifecycle, label);
}
}

int main(int argc, char **argv) {
    const bool diagnosticBuild = argc == 2 && std::strcmp(argv[1], "--diagnostic") == 0;
    check(argc == 1 || diagnosticBuild, "unknown mode");

    if (diagnosticBuild) {
        // Compiled default-on: no environment variable is required, and a
        // parent process cannot lose the trace by starting Fcitx differently.
        expect(atok::diagnosticTraceFlags(nullptr, nullptr), true, true,
               "diagnostic build must enable detail and lifecycle traces");
        expect(atok::diagnosticTraceFlags("0", "0"), true, true,
               "diagnostic build remains enabled even with explicit 0 values");
    } else {
        // Ordinary build: all traces stay off with no opt-in.
        expect(atok::diagnosticTraceFlags(nullptr, nullptr), false, false,
               "normal build must keep every trace off by default");
        expect(atok::diagnosticTraceFlags("0", "0"), false, false,
               "normal build must ignore non-1 values");
        // Explicit detail diagnostics enable the surrounding lifecycle trace.
        expect(atok::diagnosticTraceFlags("1", nullptr), true, true,
               "ATOK_FCITX_TRACE_DETAIL=1 must enable lifecycle context");
        expect(atok::diagnosticTraceFlags("1", "0"), true, true,
               "detail diagnostics imply lifecycle context");
        // Lifecycle remains an independent opt-in for ordinary builds.
        expect(atok::diagnosticTraceFlags(nullptr, "1"), false, true,
               "ATOK_FCITX_TRACE_LIFECYCLE=1 must stay independent");
    }

    if (failures) return 1;
    std::printf("PASS trace policy (%s build)\n", diagnosticBuild ? "diagnostic" : "normal");
    return 0;
}
