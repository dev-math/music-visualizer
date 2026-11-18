# dev: toolchain image shared by the devcontainer and the pre-commit CI.
FROM docker.io/library/debian:trixie AS dev

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        build-essential \
        ca-certificates \
        curl \
        clang-format \
        ffmpeg \
        gdb \
        git \
        libavcodec-dev \
        libavformat-dev \
        libavutil-dev \
        libsdl3-dev \
        libswresample-dev \
        openssh-client \
        pkg-config \
        uftrace \
    && rm -rf /var/lib/apt/lists/*

# uid 1000 matches the host user under `podman --userns=keep-id`, so files
# written in the bind-mounted workspace stay owned by the host user.
RUN useradd --create-home --uid 1000 --shell /bin/bash dev \
    && install -d -o dev -g dev -m 0700 /tmp/xdg /tmp/xdg/pulse /home/dev/.ssh

USER dev
WORKDIR /work

# devcontainer: dev plus editor tooling (clangd for host editors attaching to
# the container); CI and the release build stay on the leaner dev stage.
FROM dev AS devcontainer
USER root
RUN apt-get update \
    && apt-get install -y --no-install-recommends clangd \
    && rm -rf /var/lib/apt/lists/*
USER dev

# build: release binary plus its shared-library closure in /tmp/rootfs.
FROM dev AS build
COPY --chown=dev:dev . /work
RUN make release \
    && scripts/collect-runtime.sh build/release/visualizer /tmp/rootfs

# runtime: distroless, glibc must match trixie's, hence debian13.
FROM gcr.io/distroless/cc-debian13:nonroot AS runtime
COPY --from=build /tmp/rootfs/ /
ENTRYPOINT ["/usr/local/bin/visualizer"]
