#include "wayland_detail_anchor.h"

#include "input-method-unstable-v1-client-protocol.h"

#include <wayland-client.h>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <fcntl.h>
#include <linux/memfd.h>
#include <string_view>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

namespace atok {
struct DetailAnchorConnection::Impl {
    wl_display *display = nullptr; // borrowed; never dispatched or disconnected
    wl_registry *registry = nullptr;
    wl_compositor *compositor = nullptr;
    wl_shm *shm = nullptr;
    zwp_input_panel_v1 *inputPanel = nullptr;
    wl_surface *surface = nullptr;
    zwp_input_panel_surface_v1 *panelSurface = nullptr;
    wl_region *inputRegion = nullptr;
    wl_shm_pool *pool = nullptr;
    wl_buffer *buffer = nullptr;
    bool wants = false;
    bool isMapped = false;
    bool unavailable = false;
    uint32_t compositorName = 0;
    uint32_t shmName = 0;
    uint32_t panelName = 0;

    static int createMemfd() {
#ifdef SYS_memfd_create
        int fd = static_cast<int>(syscall(SYS_memfd_create, "atok-detail-anchor",
                                          static_cast<unsigned int>(MFD_CLOEXEC | MFD_ALLOW_SEALING)));
        if (fd >= 0 || errno != ENOSYS) return fd;
#endif
        return -1;
    }

    void flush() {
        if (!display) return;
        // This connection belongs to Fcitx. EAGAIN and other flush errors must
        // not turn an optional anchor into an input-method failure.
        (void)wl_display_flush(display);
    }

    void destroyOverlay() {
        isMapped = false;
        if (surface) {
            wl_surface_attach(surface, nullptr, 0, 0);
            wl_surface_commit(surface);
        }
        if (panelSurface) {
            zwp_input_panel_surface_v1_destroy(panelSurface);
            panelSurface = nullptr;
        }
        if (surface) {
            wl_surface_destroy(surface);
            surface = nullptr;
        }
        if (inputRegion) {
            wl_region_destroy(inputRegion);
            inputRegion = nullptr;
        }
        if (buffer) {
            wl_buffer_destroy(buffer);
            buffer = nullptr;
        }
        if (pool) {
            wl_shm_pool_destroy(pool);
            pool = nullptr;
        }
        flush();
    }

    void unbindPanel() {
        destroyOverlay();
        if (inputPanel) {
            zwp_input_panel_v1_destroy(inputPanel);
            inputPanel = nullptr;
        }
        panelName = 0;
    }

    void bindAvailable() {
        if (!registry) return;
        if (!compositor && compositorName)
            compositor = static_cast<wl_compositor *>(wl_registry_bind(
                registry, compositorName, &wl_compositor_interface, 1));
        if (!shm && shmName)
            shm = static_cast<wl_shm *>(wl_registry_bind(registry, shmName, &wl_shm_interface, 1));
        if (!inputPanel && panelName)
            inputPanel = static_cast<zwp_input_panel_v1 *>(wl_registry_bind(
                registry, panelName, &zwp_input_panel_v1_interface, 1));
        if (wants && compositor && shm && inputPanel) mapOverlay();
    }

    void mapOverlay() {
        if (surface || unavailable || !wants || !compositor || !shm || !inputPanel) return;
        int fd = createMemfd();
        if (fd < 0) { unavailable = true; return; }
        if (ftruncate(fd, 4) < 0) { close(fd); unavailable = true; return; }
        if (fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_SEAL) < 0) {
            close(fd); unavailable = true; return;
        }
        void *pixels = mmap(nullptr, 4, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (pixels == MAP_FAILED) { close(fd); unavailable = true; return; }
        *static_cast<uint32_t *>(pixels) = 0; // transparent ARGB8888
        pool = wl_shm_create_pool(shm, fd, 4);
        close(fd);
        if (!pool) {
            munmap(pixels, 4); unavailable = true; return;
        }
        buffer = wl_shm_pool_create_buffer(pool, 0, 1, 1, 4, WL_SHM_FORMAT_ARGB8888);
        munmap(pixels, 4);
        if (!buffer) {
            wl_shm_pool_destroy(pool); pool = nullptr; unavailable = true; return;
        }
        surface = wl_compositor_create_surface(compositor);
        if (!surface) { unavailable = true; destroyOverlay(); return; }
        inputRegion = wl_compositor_create_region(compositor);
        if (!inputRegion) { unavailable = true; destroyOverlay(); return; }
        // Empty region makes this helper surface non-interactive.
        wl_surface_set_input_region(surface, inputRegion);
        panelSurface = zwp_input_panel_v1_get_input_panel_surface(inputPanel, surface);
        if (!panelSurface) { unavailable = true; destroyOverlay(); return; }
        zwp_input_panel_surface_v1_set_overlay_panel(panelSurface);
        wl_surface_attach(surface, buffer, 0, 0);
        wl_surface_damage(surface, 0, 0, 1, 1);
        wl_surface_commit(surface);
        isMapped = true;
        flush();
    }

    static void global(void *data, wl_registry *registry, uint32_t name,
                       const char *interface, uint32_t version) {
        auto *self = static_cast<Impl *>(data);
        if (!interface) return;
        if (std::string_view(interface) == wl_compositor_interface.name) {
            self->compositorName = name;
        } else if (std::string_view(interface) == wl_shm_interface.name) {
            self->shmName = name;
        } else if (std::string_view(interface) == zwp_input_panel_v1_interface.name) {
            self->panelName = name;
        } else return;
        (void)registry;
        (void)version;
        self->bindAvailable();
    }

    static void globalRemove(void *data, wl_registry *, uint32_t name) {
        auto *self = static_cast<Impl *>(data);
        if (name == self->compositorName) {
            self->destroyOverlay();
            if (self->compositor) { wl_compositor_destroy(self->compositor); self->compositor = nullptr; }
            self->compositorName = 0;
        }
        if (name == self->shmName) {
            self->destroyOverlay();
            if (self->shm) { wl_shm_destroy(self->shm); self->shm = nullptr; }
            self->shmName = 0;
        }
        if (name == self->panelName) self->unbindPanel();
        self->unavailable = false;
        self->bindAvailable();
    }

    static constexpr wl_registry_listener registryListener = {global, globalRemove};

    explicit Impl(wl_display *borrowed) : display(borrowed) {
        if (!display) return;
        registry = wl_display_get_registry(display);
        if (!registry) return;
        wl_registry_add_listener(registry, &registryListener, this);
        flush();
    }

    ~Impl() {
        wants = false;
        destroyOverlay();
        if (inputPanel) zwp_input_panel_v1_destroy(inputPanel);
        if (shm) wl_shm_destroy(shm);
        if (compositor) wl_compositor_destroy(compositor);
        if (registry) wl_registry_destroy(registry);
        flush();
    }
};

constexpr wl_registry_listener DetailAnchorConnection::Impl::registryListener;

DetailAnchorConnection::DetailAnchorConnection(wl_display *borrowed)
    : impl_(new Impl(borrowed)) {}
DetailAnchorConnection::~DetailAnchorConnection() { delete impl_; }
void DetailAnchorConnection::setWanted(bool wanted) {
    if (!impl_) return;
    impl_->wants = wanted;
    if (!wanted) {
        impl_->unavailable = false;
        impl_->destroyOverlay();
    } else {
        impl_->bindAvailable();
        impl_->mapOverlay();
    }
}
bool DetailAnchorConnection::mapped() const { return impl_ && impl_->isMapped; }
} // namespace atok
