FROM atok-dicut-xvfb:trixie
COPY xim-observer.c /tmp/xim-observer.c
COPY xim-prime.c /tmp/xim-prime.c

# Product-free tools for Xvfb-only DicUT window inspection/automation.
RUN set -eux; \
    apt-get update; \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      xdotool openbox xclip x11-apps netpbm tesseract-ocr tesseract-ocr-jpn; \
    rm -rf /var/lib/apt/lists/*

# Public GTK2 headers are used only by the opt-in Xvfb observer.
RUN set -eux; \
    dpkg --add-architecture i386; \
    apt-get update; \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      gcc-multilib libc6-dev-i386 libgtk2.0-dev:i386 pkg-config; \
    rm -rf /var/lib/apt/lists/*; \
    PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig \
      gcc -m32 -shared -fPIC -O2 -o /usr/local/lib/libdicut-xim-observer.so \
      /tmp/xim-observer.c $(PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig pkg-config --cflags --libs gtk+-2.0) -ldl; \
    PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig \
      gcc -m32 -O2 -o /usr/local/bin/atok-xim-prime \
      /tmp/xim-prime.c $(PKG_CONFIG_LIBDIR=/usr/lib/i386-linux-gnu/pkgconfig:/usr/share/pkgconfig pkg-config --cflags --libs gtk+-2.0); \
    chmod 0555 /usr/local/lib/libdicut-xim-observer.so; \
    chmod 0555 /usr/local/bin/atok-xim-prime; \
    rm /tmp/xim-observer.c /tmp/xim-prime.c

# Reuse this product-free Tríxie runtime image for the isolated 32-bit worker
# when the host does not provide /lib32 or /usr/lib32. No host libraries are
# mounted into the worker container in that mode.
RUN set -eux; \
    ln -s /lib/i386-linux-gnu /lib32; \
    test -d /usr/lib32
