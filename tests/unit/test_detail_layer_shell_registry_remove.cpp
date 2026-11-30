#include "../../src/detail/layer_shell_surface.cpp"

#include <cassert>
#include <cerrno>
#include <cstring>
#include <sys/socket.h>
#include <unistd.h>
#include <vector>

int main()
{
    int sockets[2];
    assert(socketpair(AF_UNIX,SOCK_STREAM|SOCK_CLOEXEC,0,sockets)==0);
    auto *display=wl_display_connect_to_fd(sockets[0]);
    assert(display);
    auto *registry=wl_display_get_registry(display);
    assert(registry);
    atok::detail::LayerShellGlobalProbe probe;
    assert(wl_registry_add_listener(registry,&atok::detail::registryListener,&probe)==0);
    assert(wl_display_flush(display)>=0);
    const auto registryId=wl_proxy_get_id(reinterpret_cast<wl_proxy *>(registry));
    const char interface[]="zwlr_layer_shell_v1";
    const std::size_t padded=(sizeof(interface)+3)&~std::size_t(3);
    std::vector<unsigned char> events(20+padded+12,0);
    auto put=[&](std::size_t offset,std::uint32_t value) {
        std::memcpy(events.data()+offset,&value,sizeof(value));
    };
    const std::uint32_t globalSize=20+padded;
    put(0,registryId);
    put(4,globalSize<<16);
    put(8,7);
    put(12,sizeof(interface));
    std::memcpy(events.data()+16,interface,sizeof(interface));
    put(16+padded,1);
    put(globalSize,registryId);
    put(globalSize+4,(12u<<16)|1u);
    put(globalSize+8,7);
    std::size_t sent=0;
    while(sent<events.size()) {
        const auto count=write(sockets[1],events.data()+sent,events.size()-sent);
        if(count<0 && errno==EINTR) continue;
        assert(count>0);
        sent+=static_cast<std::size_t>(count);
    }
    assert(wl_display_dispatch(display)>=0);
    wl_registry_destroy(registry);
    wl_display_disconnect(display);
    close(sockets[1]);
}
