#!/bin/bash
# Runs inside the ubuntu:22.04 image of linux/Dockerfile: builds the game and puts it in /out with the
# libraries it needs (except the ones every desktop Linux has: glibc, libstdc++, OpenGL, X11/Wayland, sound
# servers...), the binary finding them in lib/ next to it (RPATH $ORIGIN/lib).
#   /src  = the repository (read only)   /out = where UA_coop and lib/ go
#   UA_FORCE_VERSION = the version to show (there's no git inside): it must match the Windows exe to play together
set -e
mkdir -p /tmp/build && cd /tmp/build
cmake /src/src -G Ninja -DCMAKE_BUILD_TYPE=Release > cmake.log
ninja > ninja.log || { tail -40 ninja.log; exit 1; }
rm -rf /out/* && mkdir -p /out/lib
cp UA_source /out/UA_coop

# Libraries the system must bring itself (they talk to its drivers, display and sound) or that every
# distribution has; bundling them breaks more than it fixes
SKIP='^(linux-vdso|ld-linux|libc\.|libm\.|libdl\.|libpthread\.|librt\.|libresolv\.|libutil\.|libstdc\+\+|libgcc_s|libGL|libEGL|libOpenGL|libGLX|libGLdispatch|libX|libxcb|libxkb|libdrm|libgbm|libwayland|libdecor|libasound|libpulse|libjack|libpipewire|libdbus|libsystemd|libudev|libexpat|libfontconfig|libfreetype|libharfbuzz|libz\.|libgpg-error|libgcrypt|libcom_err|libselinux|libblkid|libmount|libuuid|libffi|libglib|libgobject|libgio|libgmodule|libpcre|libcap|libbsd|libmd\.)'

copy_deps() {
    ldd "$1" | awk '/=> \// {print $3}' | while read -r lib; do
        name=$(basename "$lib")
        [[ "$name" =~ $SKIP ]] && continue
        [ -f "/out/lib/$name" ] && continue
        cp -L "$lib" "/out/lib/$name"
        copy_deps "$lib"
    done
}
copy_deps /out/UA_coop

# Loaded with dlopen by SDL2_image 2.0.5 (not seen by ldd): WebP is what the HD textures use
for extra in libwebp.so.7; do
    f=$(ldconfig -p | awk -v n="$extra" '$1 == n {print $NF; exit}')
    [ -n "$f" ] && { cp -L "$f" /out/lib/; copy_deps "$f"; }
done

patchelf --set-rpath '$ORIGIN/lib' /out/UA_coop
for l in /out/lib/*.so*; do patchelf --set-rpath '$ORIGIN' "$l"; done
strip /out/UA_coop

echo "UA_coop: $(du -h /out/UA_coop | cut -f1), lib: $(ls /out/lib | wc -l) libraries, $(du -sh /out/lib | cut -f1)"
echo "glibc needed: $(objdump -T /out/UA_coop /out/lib/*.so* 2>/dev/null | grep -o 'GLIBC_[0-9.]*' | sort -Vu | tail -1)"
