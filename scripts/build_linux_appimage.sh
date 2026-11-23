#!/bin/bash
# Build an x86_64 Linux AppImage in Docker, the same way the release workflow does.
# Output: rodlegacy-test.AppImage in the repo root. Slow on arm64 (x86_64 emulation).
set -euo pipefail

cd "$(dirname "$0")/.."
# Bump the tag when the Dockerfile below changes.
IMAGE=rodlegacy-appimage:3

# Dependencies and linuxdeploy are baked into an image once; later runs only compile.
if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
    docker build --platform linux/amd64 -t "$IMAGE" - <<'EOF'
FROM debian:trixie
ENV DEBIAN_FRONTEND=noninteractive
RUN apt-get update -qq && apt-get install -y -qq --no-install-recommends \
    build-essential cmake meson ninja-build pkg-config \
    libsdl2-dev libogg-dev libvorbis-dev libasound2-dev libpulse-dev \
    libx11-dev libxext-dev libxcursor-dev libxinerama-dev libxi-dev \
    libxfixes-dev libxrandr-dev libxss-dev libxxf86vm-dev libxrender-dev \
    libxcb1-dev libxau-dev libxdmcp-dev libdrm-dev libgbm-dev libwayland-dev \
    libxkbcommon-dev libdecor-0-dev git ca-certificates file patchelf \
    desktop-file-utils wget
# Unpacked once, so nothing needs FUSE. The AppImage magic at ELF offset 8 is blanked first: x86_64
# emulation on arm64 refuses to run the file with it.
RUN cd /opt && for t in linuxdeploy linuxdeploy-plugin-appimage; do \
      wget -qO $t.AppImage "https://github.com/linuxdeploy/$t/releases/download/continuous/$t-x86_64.AppImage" && \
      printf '\0\0\0' | dd of=$t.AppImage bs=1 seek=8 count=3 conv=notrunc status=none && \
      chmod +x $t.AppImage && ./$t.AppImage --appimage-extract >/dev/null && \
      mv squashfs-root $t && rm $t.AppImage && ln -s /opt/$t/AppRun /usr/local/bin/$t; \
    done && chmod -R a+rX /opt
EOF
fi

docker run --rm --platform linux/amd64 --user "$(id -u):$(id -g)" \
    -e HOME=/tmp -e APPIMAGE_EXTRACT_AND_RUN=1 \
    -v "$PWD":/src -w /src "$IMAGE" bash -euc '
        # A setup that was cut short leaves the folder without build.ninja.
        [ -f build-linux/build.ninja ] || { rm -rf build-linux; meson setup build-linux --buildtype=release; }
        ninja -C build-linux rodlegacy
        strip build-linux/rodlegacy
        rm -rf /tmp/AppDir
        cp data/res/icon.png /tmp/rodlegacy.png
        OUTPUT=rodlegacy-test.AppImage linuxdeploy --appdir /tmp/AppDir \
            -e build-linux/rodlegacy -d packaging/rodlegacy.desktop -i /tmp/rodlegacy.png \
            --output appimage
    '
echo "Built rodlegacy-test.AppImage"
