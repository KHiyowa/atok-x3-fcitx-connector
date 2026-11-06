FROM ubuntu:26.04

RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ cmake make pkg-config python3 git fcitx5 dbus-daemon qt6-base-dev \
    libfcitx5core-dev libfcitx5config-dev libfcitx5utils-dev libxkbcommon-dev xkb-data \
    && rm -rf /var/lib/apt/lists/*
