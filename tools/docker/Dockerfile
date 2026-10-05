FROM python:3.11-slim-bookworm

RUN apt-get update && apt-get install -y --no-install-recommends \
    gcc g++ gcc-multilib g++-multilib make docker.io file git \
    && rm -rf /var/lib/apt/lists/*
