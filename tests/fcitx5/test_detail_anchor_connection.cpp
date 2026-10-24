#include "wayland_detail_anchor.h"
#include <wayland-client.h>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#include <cstdlib>
#include <iostream>

static void check(bool value, const char *message) {
    if (!value) { std::cerr << message << '\n'; std::exit(1); }
}

int main() {
    {
        atok::DetailAnchorConnection missing(nullptr);
        missing.setWanted(true);
        check(!missing.mapped(), "missing display must not map");
        missing.setWanted(false);
    }
    int sockets[2];
    check(socketpair(AF_UNIX, SOCK_STREAM | SOCK_CLOEXEC, 0, sockets)==0, "socketpair");
    auto *display=wl_display_connect_to_fd(sockets[0]);
    check(display!=nullptr, "borrowed display fixture");
    int marker=17;
    wl_display_set_user_data(display, &marker);
    {
        atok::DetailAnchorConnection connection(display);
        connection.setWanted(true);
        check(!connection.mapped(), "no globals must fail closed without blocking");
        check(wl_display_get_user_data(display)==&marker, "must not replace Fcitx display data");
        connection.setWanted(false);
        connection.setWanted(false);
    }
    check(fcntl(sockets[0], F_GETFD)>=0, "anchor destructor must not close borrowed display");
    check(wl_display_get_fd(display)==sockets[0], "borrowed display must remain usable");
    check(wl_display_get_user_data(display)==&marker, "destructor must preserve display owner");
    char bytes[256];
    check(recv(sockets[1], bytes, sizeof bytes, MSG_DONTWAIT)>0,
          "own registry request must be flushed without a roundtrip");
    wl_display_disconnect(display);
    close(sockets[1]);
}
