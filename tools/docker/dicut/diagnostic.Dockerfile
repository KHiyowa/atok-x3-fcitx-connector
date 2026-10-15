FROM atok-dicut-xvfb:trixie

# Product-free tools for an explicitly requested DicUT startup observation.
RUN set -eux; \
    apt-get update; \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends strace; \
    rm -rf /var/lib/apt/lists/*
