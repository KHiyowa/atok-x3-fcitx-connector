# The 32-bit worker, PropertyAux bridge and Python helpers are built in an
# Ubuntu release matching the host install target. 26.04 stays the default;
# build 26.10 with --build-arg BASE_IMAGE=ubuntu:26.10. ATOK_TEST_IMAGE still
# selects an existing image without rebuilding it.
ARG BASE_IMAGE=ubuntu:26.04
FROM ${BASE_IMAGE}

RUN apt-get update && apt-get install -y --no-install-recommends \
    gcc g++ gcc-multilib g++-multilib make python3 docker.io file git \
    && rm -rf /var/lib/apt/lists/*
