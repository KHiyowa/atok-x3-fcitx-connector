FROM --platform=linux/amd64 python:3.11-slim-trixie

# A GTK2/X11 compatibility runtime for the externally supplied 32-bit GUI.
# Product files and bridge binaries are mounted read-only at runtime, never baked in.
ARG PANGOX_DEB_URL=https://archive.debian.org/debian/pool/main/p/pangox-compat/libpangox-1.0-0_0.0.2-5.1_i386.deb
ARG PANGOX_DEB_SHA256=0a7c9c4bbe54086ea1d2091673ddad06516a1cc61608f42e69abbc0d93914598
RUN set -eux; \
    test -n "$PANGOX_DEB_URL"; test -n "$PANGOX_DEB_SHA256"; \
    dpkg --add-architecture i386; \
    apt-get update; \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      ca-certificates curl libgtk2.0-0t64:i386 libstdc++6:i386 libxt6t64:i386 \
      libxmu6:i386 libnsl2:i386 libcrypt1:i386 libpam0g:i386 libwrap0:i386 \
      libxml2:i386 libxaw7:i386 libxtst6:i386 libxpm4:i386 libpangoxft-1.0-0:i386 \
      libc6:i386 fonts-noto-cjk; \
    curl -fL "$PANGOX_DEB_URL" -o /tmp/pangox.deb; \
    echo "$PANGOX_DEB_SHA256  /tmp/pangox.deb" | sha256sum -c -; \
    mkdir -p /legacy; dpkg-deb -x /tmp/pangox.deb /legacy; \
    rm -f /tmp/pangox.deb; \
    apt-get purge -y --auto-remove curl; rm -rf /var/lib/apt/lists/*

ENV LANG=C.UTF-8
WORKDIR /
