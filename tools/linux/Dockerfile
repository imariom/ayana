# Linux build + test environment (the same packages as the CI "linux" job).
#   docker build -t ayana-linux tools/linux
#   tools/linux/build-and-test.sh          (from the repository root)
# Vulkan comes from Mesa's lavapipe (software rendering); Xvfb provides a display
# for the editor / player smoke tests.
FROM ubuntu:24.04
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update && apt-get install -y --no-install-recommends \
        clang lld libclang-rt-dev cmake ninja-build make patch perl git python3 ca-certificates curl \
        libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxss-dev libxfixes-dev libxtst-dev \
        libxkbcommon-dev libwayland-dev wayland-protocols libegl-dev libgl-dev libdecor-0-dev \
        libasound2-dev libpulse-dev libudev-dev libdbus-1-dev libibus-1.0-dev \
        libvulkan1 mesa-vulkan-drivers vulkan-tools zlib1g-dev libcurl4-openssl-dev \
        xvfb xauth \
    && rm -rf /var/lib/apt/lists/*
# .NET SDK for C# scripting (M3). Keep the version in sync with global.json.
RUN apt-get update && apt-get install -y --no-install-recommends libicu74 && rm -rf /var/lib/apt/lists/* \
    && curl -fsSL https://dot.net/v1/dotnet-install.sh -o /tmp/dotnet-install.sh \
    && bash /tmp/dotnet-install.sh --version 11.0.100 --install-dir /usr/share/dotnet \
    && ln -s /usr/share/dotnet/dotnet /usr/local/bin/dotnet && rm /tmp/dotnet-install.sh
ENV DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1
ENV CC=clang CXX=clang++
WORKDIR /src
