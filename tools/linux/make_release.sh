#!/bin/sh
# Name:        tools/linux/make_release.sh
# Description: builds and packages GunBall-<version>-linux-x86_64.tar.gz inside tools/linux/Dockerfile
# Version:     0.1.0
# Created:     27-11-2026
#
# license:BSD-3-Clause
# After Makaimura Recomp's tools/linux/make_release.sh (BSD-3-Clause).
set -eu

VERSION="$1"
cd /work

NAME="GunBall-$VERSION-linux-x86_64"
OUT="release/$NAME"
TARBALL="release/$NAME.tar.gz"
BIN="build/bin-linux"

# ---- build Release gunball (no MAME C++20 reference tools needed in the container) ----
cmake -S . -B build/linux -DCMAKE_BUILD_TYPE=Release -DGUNBALL_REFERENCE=OFF \
    -DSDL2_DIR=/opt/sdl2/lib/cmake/SDL2 \
    -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON '-DCMAKE_INSTALL_RPATH=$ORIGIN' > build/linux-configure.log
cmake --build build/linux --target gunball -j"$(nproc)"

# ---- stage fresh release folder (strict allow-list) ----
rm -rf "$OUT" "$TARBALL"
mkdir -p "$OUT/licenses"
cp "$BIN/gunball" "$OUT/gunball"
strip "$OUT/gunball"
cp -L /opt/sdl2/lib/libSDL2-2.0.so.0 "$OUT/libSDL2-2.0.so.0"
cp ports/sdl2/release/README.txt "$OUT/README.txt"
cp CHANGELOG.md "$OUT/CHANGES.txt"
cp LICENSE "$OUT/licenses/LICENSE.txt"
cp ports/sdl2/release/NOTICES.txt "$OUT/licenses/NOTICES.txt"
cp /opt/sdl2/LICENSE.txt "$OUT/licenses/SDL2.txt"
for text in README.txt CHANGES.txt licenses/LICENSE.txt licenses/NOTICES.txt licenses/SDL2.txt; do
    sed -i 's/\r$//' "$OUT/$text"
done
chmod 755 "$OUT/gunball"
chmod 644 "$OUT/libSDL2-2.0.so.0" "$OUT"/*.txt "$OUT"/licenses/*.txt

# ---- verification checks ----
problems=""
problem() { problems="$problems
  $1"; }

allowed="gunball libSDL2-2.0.so.0 README.txt CHANGES.txt licenses/LICENSE.txt licenses/NOTICES.txt licenses/SDL2.txt"
for file in $(cd "$OUT" && find . -type f | sed 's|^\./||'); do
    case " $allowed " in *" $file "*) ;; *) problem "not on allow-list: $file" ;; esac
    case "$file" in
        *.zip|*.7z|*.dat|*.part|*.hi|*.state|*.inp|*.ini|*.bin|*.rom|*.regions|*.avi|*.mp4)
            problem "banned ROM/data/save/settings file: $file" ;;
    esac
done

file "$OUT/gunball" | grep -q "ELF 64-bit LSB.*x86-64" || problem "gunball is not a 64-bit x86-64 ELF"
[ "$(stat -c %s "$OUT/gunball")" -le 16777216 ] || problem "gunball is larger than 16 MB"

needed=$(cd "$OUT" && ldd ./gunball)
echo "$needed" | grep -q "not found" && problem "gunball has unresolved libraries: $(echo "$needed" | grep 'not found')"
echo "$needed" | grep "libSDL2" | grep -q "/release/$NAME/\(\./\)\{0,1\}libSDL2-2.0.so.0" \
    || problem "gunball does not resolve bundled libSDL2-2.0.so.0"
for lib in $(echo "$needed" | awk '/=>/ { print $1 }'); do
    case "$lib" in
        libSDL2-2.0.so.0|libc.so.6|libm.so.6|libdl.so.2|libpthread.so.0|librt.so.1|libgcc_s.so.1) ;;
        *) problem "gunball links non-baseline library $lib" ;;
    esac
done

# Ensure zero ROM slices leaked into executable
held=$(python3 -I - "$OUT/gunball" rom/gunball.zip rom/nitrobal.zip <<'PYTHON'
import os, sys, zipfile
program = open(sys.argv[1], "rb").read()
for path in sys.argv[2:]:
    if not os.path.exists(path):
        continue
    with zipfile.ZipFile(path) as archive:
        for entry in archive.infolist():
            if entry.file_size >= 4096 and archive.read(entry)[:256] in program:
                print(f"{entry.filename} from {path}")
PYTHON
)
[ -z "$held" ] || problem "gunball holds the start of $held"

# Live smoke test in an isolated folder with no display/audio, recording 180 frames to MP4 via ffmpeg
trial=$(mktemp -d)
cp -r "$OUT/." "$trial/"
mkdir "$trial/rom"
cp rom/gunball.zip rom/nitrobal.zip "$trial/rom/"
(cd "$trial" && SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy ./gunball --hidden --frames 180 --record trial.mp4 \
    > trial.log 2>&1) || problem "packaged gunball failed to run: $(tail -5 "$trial/trial.log")"
frames=$(ffprobe -v error -count_frames -select_streams v:0 -show_entries stream=nb_read_frames,width,height \
    -of csv=p=0 "$trial/trial.mp4" 2>/dev/null || true)
case "$frames" in
    1920,1080,17[0-9]|1920,1080,18[0-9]|2560,1440,17[0-9]|2560,1440,18[0-9])
        echo "packaged recording verified: $frames (width, height, frames)" ;;
    *) problem "packaged MP4 recording unexpected: '$frames'" ;;
esac
rm -rf "$trial"

if [ -n "$problems" ]; then
    rm -rf "$OUT"
    echo "No package made:$problems" >&2
    exit 1
fi

tar --owner=0 --group=0 --numeric-owner -czf "$TARBALL" -C release "$NAME"
echo "Made $TARBALL"
(cd "$OUT" && find . -type f -printf "  %-28P %12s bytes\n" | sort)
