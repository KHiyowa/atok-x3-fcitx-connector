#ifndef ATOK_FCITX_TRACE_FLAGS_H
#define ATOK_FCITX_TRACE_FLAGS_H

#include <string_view>

namespace atok {
// Metadata-only diagnostics policy shared by the engine and bridge.
//
// ATOK_FCITX_TRACE_DETAIL=1 opts into the detail trace in an ordinary build.
// A diagnostic bundle may compile ATOK_FCITX_TRACE_DETAIL_DEFAULT=1 instead,
// so a Fcitx started by the desktop session cannot lose the trace because the
// parent environment is different.  Lifecycle context is part of the detail
// diagnostic bundle, but ATOK_FCITX_TRACE_LIFECYCLE=1 remains an independent
// opt-in for ordinary builds.  No payload text is governed by these flags.
struct TraceFlags {
    bool detail = false;
    bool lifecycle = false;
};

inline bool traceEnvEnabled(const char *value) {
    return value && std::string_view(value) == "1";
}

inline constexpr bool detailTraceDefaultEnabled() {
#ifdef ATOK_FCITX_TRACE_DETAIL_DEFAULT
    return true;
#else
    return false;
#endif
}

inline TraceFlags diagnosticTraceFlags(const char *detailEnv, const char *lifecycleEnv) {
    const bool detail = detailTraceDefaultEnabled() || traceEnvEnabled(detailEnv);
    return {detail, detail || traceEnvEnabled(lifecycleEnv)};
}
} // namespace atok

#endif
