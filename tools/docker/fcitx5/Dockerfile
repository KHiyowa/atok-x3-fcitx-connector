# Ubuntu release of the Fcitx addon/build image is selectable so it can match
# the host install target. 26.04 stays the default; build 26.10 with
# --build-arg BASE_IMAGE=ubuntu:26.10.
ARG BASE_IMAGE=ubuntu:26.04
FROM ${BASE_IMAGE}

RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ cmake make pkg-config python3 git fcitx5 dbus-daemon qt6-base-dev \
    libfcitx5core-dev libfcitx5config-dev libfcitx5utils-dev libxkbcommon-dev xkb-data \
    && rm -rf /var/lib/apt/lists/*
