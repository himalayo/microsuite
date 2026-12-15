# The toolchain for the checks that need no board: the host tests, the fuzzers and the Linux server. The repo is not in the image;
# scripts/docker_check.sh mounts it, so one image serves every commit. Ubuntu 26.04, as the machine the project is developed on:
# GCC 15 for the host tests and the server, clang 21 with libFuzzer for the fuzzers, Redis and openssl (its certificates) for the
# end-to-end test, and protoc for the API's generated code.
FROM ubuntu:26.04

RUN apt-get update \
    && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        g++ clang libclang-rt-dev cmake ninja-build git ca-certificates libssl-dev openssl python3 procps redis-server \
        protobuf-compiler python3-protobuf \
    && rm -rf /var/lib/apt/lists/*

# nanopb's generator, the version of components/nanopb's runtime: scripts/host_test.sh checks the API's generated code with it
# (scripts/gen_protos.sh --check), without fetching anything.
RUN git clone -q --depth 1 --branch 0.4.9.1 https://github.com/nanopb/nanopb.git /opt/nanopb
ENV NANOPB_DIR=/opt/nanopb

WORKDIR /src
