// Product-free Wayland v1 input-panel protocol exerciser for private KWin.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <wayland-client.h>
#include "input-method-unstable-v1-client-protocol.h"
#include "xdg-shell-client-protocol.h"
#include "text-input-unstable-v3-client-protocol.h"
#include "wayland_detail_anchor.h"

#include <sys/mman.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <sys/un.h>
#include <poll.h>
#include <fcntl.h>
#include <unistd.h>

#include <cerrno>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cstdlib>
#include <functional>
#include <memory>
#include <string>

namespace {
struct State {
    wl_display *display = nullptr;
    wl_registry *registry = nullptr;
    wl_compositor *compositor = nullptr;
    wl_shm *shm = nullptr;
    wl_seat *seat = nullptr;
    zwp_input_panel_v1 *panel = nullptr;
    zwp_input_method_v1 *input_method = nullptr;
    zwp_input_method_context_v1 *context = nullptr;
    std::unique_ptr<atok::DetailAnchorConnection> production_anchor;
    wl_surface *surface = nullptr;
    zwp_input_panel_surface_v1 *role = nullptr;
    wl_buffer *buffer = nullptr;
    xdg_wm_base *wm_base = nullptr;
    xdg_surface *xdg_surface_obj = nullptr;
    xdg_toplevel *toplevel = nullptr;
    zwp_text_input_manager_v3 *text_input_manager = nullptr;
    zwp_text_input_v3 *text_input = nullptr;
    bool xdg_configured = false;
    bool text_entered = false;
    bool text_enabled = false;
    bool want_enable = true;
    int32_t cursor_x = 30, cursor_y = 40, cursor_w = 2, cursor_h = 18;
    void *pixels = MAP_FAILED;
    size_t pixel_bytes = 0;
    int memfd = -1;
};
int serve_control(State &, const std::string &,
                  const std::function<bool(const char *)> &);

void context_surrounding(void *, zwp_input_method_context_v1 *, const char *,
                         uint32_t, uint32_t) {}
void context_content_type(void *, zwp_input_method_context_v1 *, uint32_t,
                          uint32_t) {}
void context_invoke_action(void *, zwp_input_method_context_v1 *, uint32_t,
                           uint32_t) {}
void context_commit_state(void *, zwp_input_method_context_v1 *, uint32_t) {}
void context_reset(void *, zwp_input_method_context_v1 *) {}
void context_preferred_language(void *, zwp_input_method_context_v1 *, const char *) {}
const zwp_input_method_context_v1_listener context_listener = {
    context_surrounding, context_reset, context_content_type,
    context_invoke_action, context_commit_state, context_preferred_language
};

void destroy_panel(State &s) {
    // The role must be destroyed before its wl_surface.
    if (s.role) { zwp_input_panel_surface_v1_destroy(s.role); s.role = nullptr; }
    if (s.surface) { wl_surface_destroy(s.surface); s.surface = nullptr; }
    if (s.buffer) { wl_buffer_destroy(s.buffer); s.buffer = nullptr; }
    if (s.pixels != MAP_FAILED) { munmap(s.pixels, s.pixel_bytes); s.pixels = MAP_FAILED; }
    if (s.memfd >= 0) { close(s.memfd); s.memfd = -1; }
    s.pixel_bytes = 0;
}

void method_activate(void *data, zwp_input_method_v1 *,
                     zwp_input_method_context_v1 *context) {
    auto &s = *static_cast<State *>(data);
    if (s.context && s.context != context) {
        zwp_input_method_context_v1_destroy(s.context);
    }
    s.context = context;
    zwp_input_method_context_v1_add_listener(context, &context_listener, &s);
}
void method_deactivate(void *data, zwp_input_method_v1 *,
                       zwp_input_method_context_v1 *context) {
    auto &s = *static_cast<State *>(data);
    destroy_panel(s);
    if (s.production_anchor) s.production_anchor->setWanted(false);
    if (s.context == context) {
        zwp_input_method_context_v1_destroy(s.context);
        s.context = nullptr;
    }
}
const zwp_input_method_v1_listener method_listener = {method_activate,
                                                       method_deactivate};

void registry_global(void *data, wl_registry *registry, uint32_t name,
                     const char *interface, uint32_t version) {
    auto &s = *static_cast<State *>(data);
    if (!std::strcmp(interface, "wl_compositor"))
        s.compositor = static_cast<wl_compositor *>(wl_registry_bind(
            registry, name, &wl_compositor_interface, version < 4 ? version : 4));
    else if (!std::strcmp(interface, "wl_shm"))
        s.shm = static_cast<wl_shm *>(wl_registry_bind(registry, name,
                                                       &wl_shm_interface, 1));
    else if (!std::strcmp(interface, "wl_seat"))
        s.seat = static_cast<wl_seat *>(wl_registry_bind(registry, name,
                                                         &wl_seat_interface, 1));
    else if (!std::strcmp(interface, "zwp_input_panel_v1"))
        s.panel = static_cast<zwp_input_panel_v1 *>(wl_registry_bind(
            registry, name, &zwp_input_panel_v1_interface, 1));
    else if (!std::strcmp(interface, "zwp_input_method_v1"))
        s.input_method = static_cast<zwp_input_method_v1 *>(wl_registry_bind(
            registry, name, &zwp_input_method_v1_interface, 1));
    else if (!std::strcmp(interface, "xdg_wm_base"))
        s.wm_base = static_cast<xdg_wm_base *>(wl_registry_bind(
            registry, name, &xdg_wm_base_interface, 1));
    else if (!std::strcmp(interface, "zwp_text_input_manager_v3"))
        s.text_input_manager = static_cast<zwp_text_input_manager_v3 *>(wl_registry_bind(
            registry, name, &zwp_text_input_manager_v3_interface, 1));
}
void registry_remove(void *, wl_registry *, uint32_t) {}
const wl_registry_listener registry_listener = {registry_global, registry_remove};

void wm_ping(void *, xdg_wm_base *wm, uint32_t serial) { xdg_wm_base_pong(wm, serial); }
const xdg_wm_base_listener wm_listener = {wm_ping};
void xdg_configure(void *data, xdg_surface *surface, uint32_t serial) {
    auto &s = *static_cast<State *>(data);
    xdg_surface_ack_configure(surface, serial);
    s.xdg_configured = true;
}
const xdg_surface_listener xdg_surface_events = {xdg_configure};
void toplevel_configure(void *, xdg_toplevel *, int32_t, int32_t, wl_array *) {}
void toplevel_close(void *, xdg_toplevel *) {}
void toplevel_bounds(void *, xdg_toplevel *, int32_t, int32_t) {}
void toplevel_capabilities(void *, xdg_toplevel *, wl_array *) {}
const xdg_toplevel_listener toplevel_events = {toplevel_configure,
    toplevel_close, toplevel_bounds, toplevel_capabilities};

void text_enter(void *data, zwp_text_input_v3 *, wl_surface *surface) {
    auto &s = *static_cast<State *>(data);
    s.text_entered = surface == s.surface;
    if (s.text_entered && s.want_enable) {
        zwp_text_input_v3_enable(s.text_input);
        zwp_text_input_v3_set_surrounding_text(s.text_input, "", 0, 0);
        zwp_text_input_v3_set_cursor_rectangle(s.text_input, s.cursor_x,
            s.cursor_y, s.cursor_w, s.cursor_h);
        zwp_text_input_v3_commit(s.text_input);
        s.text_enabled = true;
    }
}
void text_leave(void *data, zwp_text_input_v3 *, wl_surface *surface) {
    auto &s = *static_cast<State *>(data);
    if (surface == s.surface) { s.text_entered = false; s.text_enabled = false; }
}
void text_preedit(void *, zwp_text_input_v3 *, const char *, int32_t, int32_t) {}
void text_commit_string(void *, zwp_text_input_v3 *, const char *) {}
void text_delete(void *, zwp_text_input_v3 *, uint32_t, uint32_t) {}
void text_done(void *, zwp_text_input_v3 *, uint32_t) {}
const zwp_text_input_v3_listener text_events = {text_enter, text_leave,
    text_preedit, text_commit_string, text_delete, text_done};

bool create_panel(State &s, bool candidate) {
    destroy_panel(s);
    const int width = candidate ? 160 : 1;
    const int height = candidate ? 40 : 1;
    s.pixel_bytes = static_cast<size_t>(width) * height * 4;
    s.memfd = memfd_create("kwin-panel-shm", MFD_CLOEXEC);
    if (s.memfd < 0 || ftruncate(s.memfd, static_cast<off_t>(s.pixel_bytes)) < 0)
        return false;
    s.pixels = mmap(nullptr, s.pixel_bytes, PROT_READ | PROT_WRITE, MAP_SHARED,
                    s.memfd, 0);
    if (s.pixels == MAP_FAILED) return false;
    // Candidate pixels are opaque neutral gray; anchor is fully transparent.
    std::memset(s.pixels, candidate ? 0xff : 0x00, s.pixel_bytes);
    wl_shm_pool *pool = wl_shm_create_pool(s.shm, s.memfd,
                                          static_cast<int32_t>(s.pixel_bytes));
    if (!pool) return false;
    s.buffer = wl_shm_pool_create_buffer(pool, 0, width, height, width * 4,
                                         WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    if (!s.buffer) return false;
    s.surface = wl_compositor_create_surface(s.compositor);
    if (!s.surface) return false;
    s.role = zwp_input_panel_v1_get_input_panel_surface(s.panel, s.surface);
    if (!s.role) return false;
    zwp_input_panel_surface_v1_set_overlay_panel(s.role);
    if (!candidate) {
        wl_region *empty = wl_compositor_create_region(s.compositor);
        wl_surface_set_input_region(s.surface, empty);
        wl_region_destroy(empty);
    }
    wl_surface_attach(s.surface, s.buffer, 0, 0);
    wl_surface_damage(s.surface, 0, 0, width, height);
    wl_surface_commit(s.surface);
    return wl_display_flush(s.display) >= 0;
}

void cleanup(State &s) {
    if (s.production_anchor) {
        s.production_anchor->setWanted(false);
        s.production_anchor.reset();
    }
    if (s.role) {
        destroy_panel(s);
    } else {
        if (s.toplevel) { xdg_toplevel_destroy(s.toplevel); s.toplevel = nullptr; }
        if (s.xdg_surface_obj) { xdg_surface_destroy(s.xdg_surface_obj); s.xdg_surface_obj = nullptr; }
        if (s.surface) { wl_surface_destroy(s.surface); s.surface = nullptr; }
        if (s.buffer) { wl_buffer_destroy(s.buffer); s.buffer = nullptr; }
        if (s.pixels != MAP_FAILED) { munmap(s.pixels, s.pixel_bytes); s.pixels = MAP_FAILED; }
        if (s.memfd >= 0) { close(s.memfd); s.memfd = -1; }
    }
    if (s.text_input) { zwp_text_input_v3_destroy(s.text_input); s.text_input = nullptr; }
    if (s.text_input_manager) { zwp_text_input_manager_v3_destroy(s.text_input_manager); s.text_input_manager = nullptr; }
    if (s.wm_base) { xdg_wm_base_destroy(s.wm_base); s.wm_base = nullptr; }
    if (s.context) { zwp_input_method_context_v1_destroy(s.context); s.context = nullptr; }
    if (s.input_method) { zwp_input_method_v1_destroy(s.input_method); s.input_method = nullptr; }
    if (s.panel) { zwp_input_panel_v1_destroy(s.panel); s.panel = nullptr; }
    if (s.seat) { wl_seat_destroy(s.seat); s.seat = nullptr; }
    if (s.shm) { wl_shm_destroy(s.shm); s.shm = nullptr; }
    if (s.compositor) { wl_compositor_destroy(s.compositor); s.compositor = nullptr; }
    if (s.registry) { wl_registry_destroy(s.registry); s.registry = nullptr; }
}

bool wait_wayland(State &s, const std::function<bool()> &condition) {
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!condition()) {
        auto remain = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (remain <= 0) return false;
        pollfd fd{wl_display_get_fd(s.display), POLLIN, 0};
        int rc;
        do { rc = poll(&fd, 1, static_cast<int>(remain)); } while (rc < 0 && errno == EINTR);
        if (rc <= 0 || (fd.revents & (POLLERR | POLLHUP | POLLNVAL)) ||
            wl_display_dispatch(s.display) < 0) return false;
    }
    return true;
}

void destroy_client_surface(State &s) {
    if (s.text_input) {
        if (s.text_enabled) {
            zwp_text_input_v3_disable(s.text_input);
            zwp_text_input_v3_commit(s.text_input);
        }
        zwp_text_input_v3_destroy(s.text_input); s.text_input = nullptr;
    }
    if (s.toplevel) { xdg_toplevel_destroy(s.toplevel); s.toplevel = nullptr; }
    if (s.xdg_surface_obj) { xdg_surface_destroy(s.xdg_surface_obj); s.xdg_surface_obj = nullptr; }
    if (s.surface) { wl_surface_destroy(s.surface); s.surface = nullptr; }
    if (s.buffer) { wl_buffer_destroy(s.buffer); s.buffer = nullptr; }
    if (s.pixels != MAP_FAILED) { munmap(s.pixels, s.pixel_bytes); s.pixels = MAP_FAILED; }
    if (s.memfd >= 0) { close(s.memfd); s.memfd = -1; }
    s.pixel_bytes = 0;
    s.text_entered = s.text_enabled = s.xdg_configured = false;
}

bool enable_text(State &s) {
    if (!s.text_input || !s.text_entered || !s.surface) return false;
    zwp_text_input_v3_enable(s.text_input);
    zwp_text_input_v3_set_surrounding_text(s.text_input, "", 0, 0);
    zwp_text_input_v3_set_cursor_rectangle(s.text_input, s.cursor_x,
        s.cursor_y, s.cursor_w, s.cursor_h);
    zwp_text_input_v3_commit(s.text_input);
    s.text_enabled = true;
    return wl_display_flush(s.display) >= 0;
}

int client_mode(const char *path) {
    State s;
    s.display = wl_display_connect(nullptr);
    if (!s.display) return 21;
    s.registry = wl_display_get_registry(s.display);
    wl_registry_add_listener(s.registry, &registry_listener, &s);
    if (wl_display_roundtrip(s.display) < 0 || !s.compositor || !s.shm ||
        !s.seat || !s.wm_base || !s.text_input_manager) {
        cleanup(s); wl_display_disconnect(s.display); return 22;
    }
    xdg_wm_base_add_listener(s.wm_base, &wm_listener, &s);
    s.surface = wl_compositor_create_surface(s.compositor);
    s.xdg_surface_obj = xdg_wm_base_get_xdg_surface(s.wm_base, s.surface);
    s.toplevel = xdg_surface_get_toplevel(s.xdg_surface_obj);
    if (!s.surface || !s.xdg_surface_obj || !s.toplevel) {
        cleanup(s); wl_display_disconnect(s.display); return 23;
    }
    xdg_surface_add_listener(s.xdg_surface_obj, &xdg_surface_events, &s);
    xdg_toplevel_add_listener(s.toplevel, &toplevel_events, &s);
    xdg_toplevel_set_app_id(s.toplevel, "atok-panel-probe");
    xdg_toplevel_set_title(s.toplevel, "ATOK isolated panel probe");
    xdg_toplevel_set_min_size(s.toplevel, 640, 400);
    xdg_toplevel_set_max_size(s.toplevel, 640, 400);
    s.text_input = zwp_text_input_manager_v3_get_text_input(s.text_input_manager, s.seat);
    if (!s.text_input) { cleanup(s); wl_display_disconnect(s.display); return 24; }
    zwp_text_input_v3_add_listener(s.text_input, &text_events, &s);
    wl_surface_commit(s.surface);
    if (wl_display_flush(s.display) < 0 || !wait_wayland(s, [&] { return s.xdg_configured; })) {
        cleanup(s); wl_display_disconnect(s.display); return 25;
    }
    s.pixel_bytes = 640u * 400u * 4u;
    s.memfd = memfd_create("kwin-client-shm", MFD_CLOEXEC);
    if (s.memfd < 0 || ftruncate(s.memfd, static_cast<off_t>(s.pixel_bytes)) < 0) {
        cleanup(s); wl_display_disconnect(s.display); return 26;
    }
    s.pixels = mmap(nullptr, s.pixel_bytes, PROT_READ | PROT_WRITE, MAP_SHARED, s.memfd, 0);
    if (s.pixels == MAP_FAILED) { cleanup(s); wl_display_disconnect(s.display); return 27; }
    // A solid synthetic buffer; no user text is ever rendered or logged.
    std::memset(s.pixels, 0xff, s.pixel_bytes);
    wl_shm_pool *pool = wl_shm_create_pool(s.shm, s.memfd, static_cast<int32_t>(s.pixel_bytes));
    if (!pool) { cleanup(s); wl_display_disconnect(s.display); return 28; }
    s.buffer = wl_shm_pool_create_buffer(pool, 0, 640, 400, 640 * 4,
                                         WL_SHM_FORMAT_ARGB8888);
    wl_shm_pool_destroy(pool);
    if (!s.buffer) { cleanup(s); wl_display_disconnect(s.display); return 29; }
    wl_surface_attach(s.surface, s.buffer, 0, 0);
    wl_surface_damage(s.surface, 0, 0, 640, 400);
    wl_surface_commit(s.surface);
    if (wl_display_flush(s.display) < 0 || !wait_wayland(s, [&] { return s.text_entered; }) ||
        !enable_text(s)) { cleanup(s); wl_display_disconnect(s.display); return 30; }

    int result = serve_control(s, path, [&](const char *line) {
        if (!std::strcmp(line, "disable")) {
            s.want_enable = false;
            if (s.text_entered && s.text_enabled) {
                zwp_text_input_v3_disable(s.text_input);
                zwp_text_input_v3_commit(s.text_input);
                s.text_enabled = false;
            }
            return wl_display_flush(s.display) >= 0;
        }
        if (!std::strcmp(line, "enable")) {
            s.want_enable = true;
            return !s.text_entered || enable_text(s);
        }
        if (!std::strncmp(line, "caret ", 6)) {
            int x, y, w, h; char trailing;
            if (std::sscanf(line + 6, "%d %d %d %d%c", &x, &y, &w, &h, &trailing) != 4 ||
                x < 0 || y < 0 || w < 1 || h < 1 || x > 10000 || y > 10000 || w > 10000 || h > 10000) return false;
            s.cursor_x = x; s.cursor_y = y; s.cursor_w = w; s.cursor_h = h;
            if (s.text_entered && s.text_enabled) {
                zwp_text_input_v3_set_cursor_rectangle(s.text_input, x, y, w, h);
                zwp_text_input_v3_commit(s.text_input);
            }
            return wl_display_flush(s.display) >= 0;
        }
        if (!std::strcmp(line, "destroy")) { destroy_client_surface(s); return wl_display_flush(s.display) >= 0; }
        if (!std::strcmp(line, "quit")) { destroy_client_surface(s); return true; }
        return false;
    });
    cleanup(s);
    wl_display_flush(s.display);
    wl_display_disconnect(s.display);
    return result;
}

bool private_parent(const std::string &path) {
    const auto slash = path.find_last_of('/');
    if (slash == std::string::npos || slash == 0) return false;
    std::string parent = path.substr(0, slash);
    struct stat st{};
    return lstat(parent.c_str(), &st) == 0 && S_ISDIR(st.st_mode) &&
           st.st_uid == getuid() && (st.st_mode & 0777) == 0700;
}

int serve_control(State &s, const std::string &control_path,
                  const std::function<bool(const char *)> &command) {
    if (control_path.size() >= sizeof(sockaddr_un::sun_path) ||
        !private_parent(control_path)) return 10;
    int server = socket(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0);
    if (server < 0) return 13;
    sockaddr_un address{};
    address.sun_family = AF_UNIX;
    std::memcpy(address.sun_path, control_path.c_str(), control_path.size() + 1);
    if (bind(server, reinterpret_cast<sockaddr *>(&address), sizeof(address)) < 0) {
        close(server); return 14;
    }
    if (chmod(control_path.c_str(), 0600) < 0 || listen(server, 1) < 0) {
        close(server); unlink(control_path.c_str()); return 14;
    }
    pollfd listener{server, POLLIN, 0};
    int rc;
    do { rc = poll(&listener, 1, 30000); } while (rc < 0 && errno == EINTR);
    if (rc <= 0) { close(server); unlink(control_path.c_str()); return 15; }
    int client = accept4(server, nullptr, nullptr, SOCK_CLOEXEC);
    close(server);
    if (client < 0) { unlink(control_path.c_str()); return 16; }
    unlink(control_path.c_str());
    char line[64]; size_t used = 0;
    bool done = false, failed = false;
    const int wayland_fd = wl_display_get_fd(s.display);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(30);
    while (!done && !failed) {
        auto remain = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - std::chrono::steady_clock::now()).count();
        if (remain <= 0) { failed = true; break; }
        pollfd fds[2] = {{client, POLLIN, 0}, {wayland_fd, POLLIN, 0}};
        do { rc = poll(fds, 2, static_cast<int>(remain)); } while (rc < 0 && errno == EINTR);
        if (rc <= 0 || (fds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) ||
            (fds[1].revents & (POLLERR | POLLHUP | POLLNVAL))) { failed = true; break; }
        if (fds[1].revents & POLLIN) {
            if (wl_display_dispatch(s.display) < 0) { failed = true; break; }
        }
        if (fds[0].revents & POLLIN) {
            char ch;
            ssize_t n = read(client, &ch, 1);
            if (n != 1 || used + 1 >= sizeof(line)) { failed = true; break; }
            if (ch != '\n') { line[used++] = ch; continue; }
            line[used] = '\0'; used = 0;
            if (!command(line) || write(client, "ok\n", 3) != 3) { failed = true; break; }
            if (!std::strcmp(line, "quit")) done = true;
        }
    }
    close(client);
    return failed ? 17 : 0;
}

int inputmethod(const char *path) {
    const std::string control_path(path);
    if (control_path.size() >= sizeof(sockaddr_un::sun_path) || !private_parent(control_path)) return 10;
    State s;
    s.display = wl_display_connect(nullptr);
    if (!s.display) return 11;
    s.registry = wl_display_get_registry(s.display);
    wl_registry_add_listener(s.registry, &registry_listener, &s);
    if (wl_display_roundtrip(s.display) < 0 || !s.compositor || !s.shm ||
        !s.panel || !s.input_method || !s.seat) { cleanup(s); wl_display_disconnect(s.display); return 12; }
    s.production_anchor = std::make_unique<atok::DetailAnchorConnection>(s.display);
    if (wl_display_roundtrip(s.display) < 0) { cleanup(s); wl_display_disconnect(s.display); return 12; }
    zwp_input_method_v1_add_listener(s.input_method, &method_listener, &s);
    // Seat is required by the v1 input-method bind. A context is created by KWin
    // only after a real text-input client activates; panel creation itself is
    // intentionally independent of fabricated text or key events.
    (void)zwp_input_method_v1_get_version(s.input_method);

    int result = serve_control(s, control_path, [&](const char *line) {
        if (!std::strcmp(line, "candidate")) {
            if (s.production_anchor) s.production_anchor->setWanted(false);
            return create_panel(s, true);
        }
        if (!std::strcmp(line, "anchor")) {
            destroy_panel(s);
            if (!s.production_anchor) return false;
            s.production_anchor->setWanted(true);
            return wl_display_flush(s.display) >= 0 && s.production_anchor->mapped();
        }
        if (!std::strcmp(line, "unmap")) {
            destroy_panel(s);
            if (s.production_anchor) s.production_anchor->setWanted(false);
            return wl_display_flush(s.display) >= 0;
        }
        if (!std::strcmp(line, "quit")) {
            destroy_panel(s);
            if (s.production_anchor) s.production_anchor->setWanted(false);
            return true;
        }
        return false;
    });
    cleanup(s);
    wl_display_flush(s.display);
    wl_display_disconnect(s.display);
    return result;
}
} // namespace

int main(int argc, char **argv) {
    const char *isolated = std::getenv("ATOK_ISOLATED_KWIN_TEST");
    if (!isolated || std::strcmp(isolated, "1") != 0) {
        std::fprintf(stderr, "refusing: helper is restricted to isolated KWin tests\n");
        return 1;
    }
    if (argc == 4 && !std::strcmp(argv[1], "inputmethod") &&
        !std::strcmp(argv[2], "--control")) return inputmethod(argv[3]);
    if (argc == 4 && !std::strcmp(argv[1], "client") &&
        !std::strcmp(argv[2], "--control")) return client_mode(argv[3]);
    std::fprintf(stderr, "usage: %s inputmethod|client --control PATH\n", argv[0]);
    return 2;
}
