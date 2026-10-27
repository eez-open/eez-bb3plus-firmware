# The build environment of the packages, see build.mjs.
FROM debian:trixie

RUN set -e; \
    cross=; \
    if [ "$(dpkg --print-architecture)" != arm64 ]; then \
        dpkg --add-architecture arm64; \
        cross=crossbuild-essential-arm64; \
    fi; \
    apt-get update; \
    apt-get install -y --no-install-recommends \
        apt-utils gnupg procps build-essential debhelper fakeroot lintian cmake device-tree-compiler \
        $cross libsdl2-dev:arm64; \
    rm -rf /var/lib/apt/lists/*
