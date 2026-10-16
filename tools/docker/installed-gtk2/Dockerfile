# Product-free runtime that runs the 64-bit Fcitx5 Engine and the 32-bit GTK2
# PropertyAux GUI in one Ubuntu 26.04 container. It contains only public OS
# packages plus a private copy of the Debian libpangox-1.0-0 i386 runtime; it
# never contains ATOK binaries, dictionaries, configuration, or user data.
FROM atok-x3-fcitx5:resolute

# libpangox-1.0-0 was removed from 26.04 but is required by the legacy 32-bit
# GTK2 tool. Copy the public Debian runtime from the vetted product-free image
# into a private /legacy prefix. No license blob is stored in the repository.
COPY --from=atok-dicut-ui-xim:trixie /legacy /legacy

# 32-bit GTK2/X11 runtime and the public X11 test helpers, installed inside this
# image only. libgtk2.0-0t64/libglib2.0-0t64/libxml2-16 are the current 26.04
# package names; no name-only compatibility symlink is created.
RUN set -eux; \
    dpkg --add-architecture i386; \
    apt-get update; \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      libc6:i386 libc6-dev-i386 libstdc++6:i386 libgcc-s1:i386 \
      libgtk2.0-0t64:i386 libgtk2.0-dev:i386 libxml2-16:i386 \
      gcc-multilib pkg-config \
      xvfb xdotool openbox xauth x11-utils x11-xserver-utils x11-apps xclip netpbm \
      dbus-x11 \
      fonts-dejavu-core fonts-noto-cjk; \
    rm -rf /var/lib/apt/lists/*

# Make the private legacy PangoX visible to the dynamic linker and confirm the
# public i386 GTK2 stack, the 32-bit loader, and the legacy library all resolve.
# Only public/prepared libraries are inspected here; no product binary or
# reverse engineering is involved, and the host dynamic linker is never touched.
RUN set -eux; \
    echo /legacy/usr/lib/i386-linux-gnu > /etc/ld.so.conf.d/00-legacy-pangox.conf; \
    ldconfig; \
    ldconfig -p | grep -F 'libpangox-1.0.so.0'; \
    test -x /lib/ld-linux.so.2; \
    [ -e /lib32 ] || ln -s /lib/i386-linux-gnu /lib32; \
    [ -e /usr/lib32 ] || ln -s /usr/lib/i386-linux-gnu /usr/lib32; \
    test -e /lib32/ld-linux.so.2; \
    printf '#include <gtk/gtk.h>\nint main(int argc, char **argv) { return gtk_init_check(&argc, &argv) ? 0 : 0; }\n' > /tmp/gtk2-smoke.c; \
    printf 'int main(void) { return 0; }\n' > /tmp/loader-smoke.c; \
    gtk2_flags=$(PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig pkg-config --cflags --libs gtk+-2.0); \
    gcc -m32 /tmp/gtk2-smoke.c $gtk2_flags -o /tmp/gtk2-smoke; \
    gcc -m32 /tmp/loader-smoke.c -o /tmp/loader-smoke; \
    /lib/ld-linux.so.2 /tmp/loader-smoke; \
    ! ldd /tmp/gtk2-smoke | grep -F 'not found'; \
    ! ldd /legacy/usr/lib/i386-linux-gnu/libpangox-1.0.so.0 | grep -F 'not found'; \
    rm -f /tmp/gtk2-smoke.c /tmp/loader-smoke.c /tmp/gtk2-smoke /tmp/loader-smoke
