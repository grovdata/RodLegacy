#!/bin/bash
# Cross-compile a MorphOS PPC rodlegacy binary with AmigaGCConDocker.
# Output: rodlegacy-morphos.lha (binary + Ambient .info icon)
set -euo pipefail

cd "$(dirname "$0")/.."
IMAGE=walkero/amigagccondocker:mos-gcc11-1.1.0
LHA=rodlegacy-morphos.lha

docker run --rm \
    -e HOME=/tmp \
    -v "$PWD":/opt/code -w /opt/code "$IMAGE" bash -euc '
        # Image .pc files point at /gg/usr/local but SDL lives under /gg.
        mkdir -p /tmp/pc
        cat > /tmp/pc/sdl2.pc <<EOF
prefix=/gg
exec_prefix=\${prefix}
libdir=\${exec_prefix}/lib
includedir=\${prefix}/include
Name: sdl2
Description: Simple DirectMedia Layer
Version: 2.32.10
Libs: -L\${libdir} -lSDL2 -lGL -noixemul -lc -lm
Cflags: -I\${includedir} -I\${includedir}/SDL2 -noixemul
EOF
        cat > /tmp/pc/SDL2_image.pc <<EOF
prefix=/gg
exec_prefix=\${prefix}
libdir=\${exec_prefix}/lib
includedir=\${prefix}/include
Name: SDL2_image
Description: SDL2_image
Version: 2.8.13
Requires: sdl2
Libs: -L\${libdir} -lSDL2_image
Cflags: -I\${includedir}/SDL2
EOF
        cat > /tmp/pc/SDL2_mixer.pc <<EOF
prefix=/gg
exec_prefix=\${prefix}
libdir=\${exec_prefix}/lib
includedir=\${prefix}/include
Name: SDL2_mixer
Description: SDL2_mixer
Version: 2.8.2
Requires: sdl2
Libs: -L\${libdir} -lSDL2_mixer
Cflags: -I\${includedir}/SDL2
EOF
        export PKG_CONFIG_LIBDIR=/tmp/pc

        [ -f build-morphos/build.ninja ] || {
            rm -rf build-morphos
            meson setup build-morphos --cross-file packaging/cross-morphos.txt --buildtype=release
        }
        ninja -C build-morphos rodlegacy
        ppc-morphos-strip build-morphos/rodlegacy
        # Ambient treats a sibling PNG named .info as the program icon.
        cp data/res/icon.png build-morphos/rodlegacy.info

        rm -rf /tmp/rodlegacy-lha
        mkdir /tmp/rodlegacy-lha
        cp build-morphos/rodlegacy build-morphos/rodlegacy.info /tmp/rodlegacy-lha/
        rm -f '"$LHA"'
        (cd /tmp/rodlegacy-lha && lha a /opt/code/'"$LHA"' rodlegacy rodlegacy.info)
    '
echo "Built $LHA"
