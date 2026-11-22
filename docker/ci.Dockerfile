# The toolchain for the checks that need no board: the host tests, the fuzzers and the Linux server. The repo is not in the image;
# scripts/docker_check.sh mounts it, so one image serves every commit. Ubuntu 26.04, as the machine the project is developed on:
# GCC 15 for the host tests and the server, clang 21 with libFuzzer for the fuzzers, and Redis for the end-to-end test.
FROM ubuntu:26.04

RUN apt-get update \
    && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        g++ clang libclang-rt-dev cmake ninja-build git ca-certificates libssl-dev python3 procps redis-server \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
