# The build environment of the firmwares, see firmware.mjs: the compiler is the version
# STM32CubeIDE has, from Arm.
FROM debian:trixie

RUN set -e; \
    apt-get update; \
    apt-get install -y --no-install-recommends ca-certificates cmake curl dpkg-dev fakeroot git ninja-build xz-utils; \
    rm -rf /var/lib/apt/lists/*

RUN set -e; \
    case "$(uname -m)" in \
        x86_64) sum=95c011cee430e64dd6087c75c800f04b9c49832cc1000127a92a97f9c8d83af4 ;; \
        aarch64) sum=c8824bffd057afce2259f7618254e840715f33523a3d4e4294f471208f976764 ;; \
    esac; \
    name="arm-gnu-toolchain-13.3.rel1-$(uname -m)-arm-none-eabi"; \
    curl -fsSL -o /tmp/gcc.tar.xz "https://developer.arm.com/-/media/Files/downloads/gnu/13.3.rel1/binrel/$name.tar.xz"; \
    echo "$sum  /tmp/gcc.tar.xz" | sha256sum -c; \
    mkdir /opt/arm-gnu-toolchain; \
    tar -xJf /tmp/gcc.tar.xz -C /opt/arm-gnu-toolchain --strip-components=1 --exclude='*/share/doc' --exclude='*/share/info' --exclude='*/share/man'; \
    rm /tmp/gcc.tar.xz

ENV ARM_GCC_BIN=/opt/arm-gnu-toolchain/bin
