FROM atok-propertyaux-runtime:trixie

# Separate, product-free image used only for opt-in startup metadata tracing.
RUN set -eux; \
    apt-get update; \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends strace; \
    rm -rf /var/lib/apt/lists/*
