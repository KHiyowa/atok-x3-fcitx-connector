FROM atok-propertyaux-runtime:trixie

# Product-free headless GUI inspection tools. Product assets are mounted only
# at runtime, read-only, by the isolated acceptance runner.
RUN set -eux; \
    apt-get update; \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
      xvfb x11-utils xauth; \
    rm -rf /var/lib/apt/lists/*
