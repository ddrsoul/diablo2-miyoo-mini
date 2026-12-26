#!/bin/bash
# Build the RG DS (ROCKNIX, aarch64) version from a clean checkout.
# Needs: Zig 0.17.x (D2_ZIG=/path/to/zig), CMake 3.28+, ninja, git, python3, curl, make,
# binutils-aarch64-linux-gnu and the SDL2 headers (Debian: libsdl2-dev; headers only).
# usage: D2_ZIG=... scripts/rgds/build.sh   -> outputs/rgds/diablo2-rgds
set -e
root=$(cd "$(dirname "$0")/../.." && pwd); here=$root/scripts/rgds
: "${D2_ZIG:?set D2_ZIG to the zig executable}"
cmake=${D2_CMAKE:-cmake}; jobs=${JOBS:-4}; work=$root/work/rgds
mkdir -p "$work/bin" "$work/include" "$root/outputs/rgds"
cd "$root"

# 1. The pinned sources and their patches (openal is not used: the firmware has its own)
python3 - <<'P'
import json, subprocess
from pathlib import Path
root = Path.cwd()
run = lambda *a, cwd=root: subprocess.run([str(x) for x in a], cwd=cwd, check=True)
for name, dep in json.loads((root / "dependencies.json").read_text()).items():
    folder = root / dep["path"]
    patches = {"engine": ["engine.patch", "rgds-engine.patch"], "storm": ["storm.patch"]}.get(name, [])
    ready = folder / ".rgds-ready"   # also in the release's source archive, so that one builds offline
    if not ready.exists():
        folder.mkdir(parents=True, exist_ok=True)
        run("git", "init", "-q", cwd=folder)
        run("git", "fetch", "-q", "--depth", "1", dep["url"], dep["revision"], cwd=folder)
        run("git", "checkout", "-q", "--detach", "FETCH_HEAD", cwd=folder)
        for patch in patches:
            run("git", "apply", "--whitespace=nowarn", root / "patches" / patch, cwd=folder)
        ready.touch()
P

# 2. The compiler: zig's clang for the RK3566 and a glibc older than ROCKNIX's
for tool in cc:cc cxx:c++; do
    printf '#!/bin/sh\nexec "%s" %s -target aarch64-linux-gnu.2.38 -mcpu=cortex_a55 -idirafter "%s/compat" -g0 "$@"\n' "$D2_ZIG" "${tool##*:}" "$here" > "$work/bin/zig-${tool%%:*}"
done
chmod +x "$work"/bin/*
export D2_RGDS_BIN=$work/bin

# 3. SDL2 is dlopen'd on the device, only its headers are used here
if [ ! -d "$work/include/SDL2" ]; then
    cp -r "${SDL2_INCLUDE:-/usr/include/SDL2}" "$work/include/SDL2"
    cp /usr/include/*-linux-gnu/SDL2/_real_SDL_config.h "$work/include/SDL2/" 2>/dev/null || true
fi

# 4. OpenAL is the firmware's libopenal.so.1: a stub with its names is enough to link
if [ ! -f "$work/libopenal.so.1" ]; then
    cat work/deps/openal/include/AL/{al,alc,alext}.h | grep -oE '\balc?[A-Z][A-Za-z0-9]+ *\(' | tr -d ' (' | sort -u |
        sed 's/.*/void &(void) {}/' > "$work/openal_stub.c"
    "$work/bin/zig-cc" -shared -Wl,-soname,libopenal.so.1 -o "$work/libopenal.so.1" "$work/openal_stub.c"
fi

# 5. FFmpeg, only what the game's Bink cinematics need (LGPL)
ff=$work/ffmpeg
if [ ! -f "$ff/lib/libavformat.a" ]; then
    if [ ! -d "$work/ffmpeg-9.0.2" ]; then
        curl -fsSL -o "$work/ffmpeg.tar.xz" https://ffmpeg.org/releases/ffmpeg-9.0.2.tar.xz
        echo "8c3850283eb25fa026482078a04051e0be17347b09ef81a0849bec15a96e002e  $work/ffmpeg.tar.xz" | sha256sum -c --quiet
        tar xJf "$work/ffmpeg.tar.xz" -C "$work"
    fi
    mkdir -p "$work/ffmpeg-build"
    (cd "$work/ffmpeg-build" && ../ffmpeg-9.0.2/configure --prefix="$ff" --disable-everything --disable-autodetect --disable-programs \
        --disable-doc --disable-network --disable-avdevice --disable-avfilter --disable-pthreads --disable-runtime-cpudetect \
        --disable-debug --enable-static --disable-shared --enable-pic --enable-demuxer=bink \
        --enable-decoder='bink,binkaudio_rdft,binkaudio_dct' --enable-cross-compile --target-os=linux --arch=aarch64 \
        --cc="$work/bin/zig-cc" --ar=aarch64-linux-gnu-ar --nm=aarch64-linux-gnu-nm --ranlib=aarch64-linux-gnu-ranlib \
        --strip=aarch64-linux-gnu-strip && make -j"$jobs" install) > "$work/ffmpeg.log" 2>&1 || { tail -5 "$work/ffmpeg.log"; exit 1; }
fi

# 6. The game
"$cmake" -S . -B "$work/build" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$here/aarch64.cmake" -DCMAKE_BUILD_TYPE=Release \
    -DD2_RGDS=ON -DD2_BUILD_DESKTOP=ON -DD2_BUILD_CONSOLE=ON -DD2_FFMPEG="$ff" -DD2_OPENAL_LIB="$work/libopenal.so.1" \
    -DCMAKE_CXX_SCAN_FOR_MODULES=OFF -DCMAKE_SKIP_RPATH=ON \
    -DSDL_SNDIO=OFF -DSDL_ALSA=OFF -DSDL_PULSEAUDIO=OFF -DSDL_PIPEWIRE=OFF -DSDL_JACK=OFF \
    -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG" -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG -idirafter $work/include" > "$work/configure.log" 2>&1 ||
    { tail -20 "$work/configure.log"; exit 1; }
"$cmake" --build "$work/build" --target d2-desktop -j"$jobs" > "$work/build.log" 2>&1 ||
    { grep -m8 -A6 "error:\|undefined" "$work/build.log"; tail -3 "$work/build.log"; exit 1; }
aarch64-linux-gnu-strip -o outputs/rgds/diablo2-rgds "$work/build/d2-desktop"
ls -l outputs/rgds/diablo2-rgds
