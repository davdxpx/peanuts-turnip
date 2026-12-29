# SPDX-License-Identifier: GPL-3.0-only
FROM ubuntu:24.04

LABEL org.opencontainers.image.title="peanuts-turnip-builder"
LABEL org.opencontainers.image.description="Reproducible Android NDK r28c builder for peanuts-turnip (GPL-3.0-only packaged Turnip KGSL Vulkan driver)"
LABEL org.opencontainers.image.licenses="GPL-3.0-only"

ENV DEBIAN_FRONTEND=noninteractive

ARG NDK_REVISION=r28c
ARG NDK_ARCHIVE=android-ndk-r28c-linux.zip
ARG NDK_URL=https://dl.google.com/android/repository/android-ndk-r28c-linux.zip
ARG NDK_SHA256=dfb20d396df28ca02a8c708314b814a4d961dc9074f9a161932746f815aa552f

RUN apt-get update && apt-get install -y --no-install-recommends \
        ca-certificates \
        curl \
        unzip \
        zip \
        git \
        jq \
        build-essential \
        pkg-config \
        meson \
        ninja-build \
        bison \
        flex \
        patchelf \
        python3 \
        python3-pip \
        python3-mako \
        python3-yaml \
        python3-packaging \
        python3-ply \
        glslang-tools \
        spirv-tools \
        llvm-18 \
        clang-18 \
        lld-18 \
        bolt-18 \
    && pip3 install --no-cache-dir --break-system-packages "meson>=1.7.0" \
    && rm -rf /var/lib/apt/lists/*

# Download and verify Android NDK r28c (28.2.13676358).
RUN curl -fsSL -o "/tmp/${NDK_ARCHIVE}" "${NDK_URL}" \
    && echo "${NDK_SHA256}  /tmp/${NDK_ARCHIVE}" | sha256sum -c - \
    && unzip -q "/tmp/${NDK_ARCHIVE}" -d /opt \
    && rm -f "/tmp/${NDK_ARCHIVE}"

ENV ANDROID_NDK_HOME="/opt/android-ndk-${NDK_REVISION}"
ENV ANDROID_NDK_ROOT="/opt/android-ndk-${NDK_REVISION}"
ENV PATH="/usr/lib/llvm-18/bin:${ANDROID_NDK_HOME}/toolchains/llvm/prebuilt/linux-x86_64/bin:${PATH}"

RUN python3 --version \
    && meson --version \
    && ninja --version \
    && patchelf --version \
    && llvm-profdata --version \
    && llvm-bolt --version \
    && test -d "${ANDROID_NDK_HOME}"

WORKDIR /workspace
CMD ["/bin/bash"]
