#!/bin/bash
# Build this fork's Miyoo Mini / Mini Plus version (one screen) from a clean checkout, with the improvements
# made for the RG DS. Needs: Zig 0.17.x (D2_ZIG=/path/to/zig), CMake 3.28+, ninja, git, python3, curl, make, nm.
# usage: D2_ZIG=... scripts/miyoo-plus/build.sh   -> outputs/miyoo-plus/{diablo2-miyoo,diablo2-audio}
set -e
root=$(cd "$(dirname "$0")/../.." && pwd)
: "${D2_ZIG:?set D2_ZIG to the zig executable}"; export D2_ZIG
cmake=${D2_CMAKE:-cmake}; jobs=${JOBS:-4}; work=$root/work/miyoo-plus
mkdir -p "$work" "$root/outputs/miyoo-plus"
cd "$root"

# 1. The pinned sources and their patches. The engine is the same as the RG DS build's.
python3 - <<'P'
import json, subprocess
from pathlib import Path
root = Path.cwd()
run = lambda *a, cwd=root: subprocess.run([str(x) for x in a], cwd=cwd, check=True)
def patch(folder, names, mark):
    if not (folder / mark).exists():
        for name in names: run("git", "apply", "--whitespace=nowarn", root / "patches" / name, cwd=folder)
        (folder / mark).touch()
for name, dep in json.loads((root / "dependencies.json").read_text()).items():
    folder = root / dep["path"]
    ready = folder / ".rgds-ready"
    if not ready.exists():
        folder.mkdir(parents=True, exist_ok=True)
        run("git", "init", "-q", cwd=folder)
        run("git", "fetch", "-q", "--depth", "1", dep["url"], dep["revision"], cwd=folder)
        run("git", "checkout", "-q", "--detach", "FETCH_HEAD", cwd=folder)
        patch(folder, {"engine": ["engine.patch", "rgds-engine.patch"], "storm": ["storm.patch"]}.get(name, []), ".rgds-ready")
patch(root / "work/deps/openal", ["openal.patch"], ".miyoo-ready")   # the RG DS uses its firmware's OpenAL
P

# 2. FFmpeg, only what the game's Bink cinematics need (LGPL)
ff=$work/ffmpeg
if [ ! -f "$ff/lib/libavformat.a" ]; then
    src=$work/ffmpeg-9.0.2
    if [ ! -d "$src" ]; then
        curl -fsSL -o "$work/ffmpeg.tar.xz" https://ffmpeg.org/releases/ffmpeg-9.0.2.tar.xz
        echo "8c3850283eb25fa026482078a04051e0be17347b09ef81a0849bec15a96e002e  $work/ffmpeg.tar.xz" | sha256sum -c --quiet
        tar xJf "$work/ffmpeg.tar.xz" -C "$work"
    fi
    mkdir -p "$work/ffmpeg-build"
    (cd "$work/ffmpeg-build" && "$src/configure" --prefix="$ff" --disable-everything --disable-autodetect --disable-programs \
        --disable-doc --disable-network --disable-avdevice --disable-avfilter --disable-pthreads --disable-runtime-cpudetect \
        --disable-debug --enable-static --disable-shared --enable-demuxer=bink \
        --enable-decoder='bink,binkaudio_rdft,binkaudio_dct' --enable-cross-compile --target-os=linux --arch=armv7-a --enable-neon \
        --cc="$root/scripts/zig-cc" --ar="$root/scripts/zig-ar" --ranlib="$root/scripts/zig-ranlib" --nm=nm --strip=true &&
        make -j"$jobs" install) > "$work/ffmpeg.log" 2>&1 || { tail -5 "$work/ffmpeg.log"; exit 1; }
fi

# 3. The game and its sound helper
"$cmake" -S . -B "$work/build" -G Ninja -DCMAKE_TOOLCHAIN_FILE=scripts/arm32.cmake -DCMAKE_BUILD_TYPE=Release \
    -DD2_BUILD_CONSOLE=ON -DD2_FFMPEG="$ff" -DALSOFT_ENABLE_MODULES=OFF -DCMAKE_CXX_SCAN_FOR_MODULES=OFF \
    -DCMAKE_C_FLAGS_RELEASE="-O2 -DNDEBUG -g0" -DCMAKE_CXX_FLAGS_RELEASE="-O2 -DNDEBUG -g0" \
    -DCMAKE_EXE_LINKER_FLAGS="-static -Wl,--strip-all" > "$work/configure.log" 2>&1 || { tail -20 "$work/configure.log"; exit 1; }
"$cmake" --build "$work/build" --target d2-desktop d2-audio-helper -j"$jobs" > "$work/build.log" 2>&1 ||
    { grep -m8 -A6 "error:\|undefined" "$work/build.log"; tail -3 "$work/build.log"; exit 1; }
cp "$work/build/d2-desktop" outputs/miyoo-plus/diablo2-miyoo
cp "$work/build/diablo2-audio" outputs/miyoo-plus/diablo2-audio
ls -l outputs/miyoo-plus
