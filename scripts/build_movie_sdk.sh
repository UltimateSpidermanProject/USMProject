#!/usr/bin/env bash
# Run in Linux or WSL with make, gcc, xz-utils and gcc-mingw-w64-x86-64-win32.
# Download https://ffmpeg.org/releases/ffmpeg-8.1.4.tar.xz separately.
# Usage: bash scripts/build_movie_sdk.sh [ffmpeg-8.1.4.tar.xz] [output-directory]
set -euo pipefail
export LC_ALL=C

archive=${1:-ffmpeg-8.1.4.tar.xz}
out=$(realpath -m -- "${2:-minimal}")
sha=8155bdaf6640bfcec206d543a152832d1737a225eb64edf7d9e4f912f0f04bac
cross=x86_64-w64-mingw32-
if [[ -e "$out" ]]; then
    echo "Choose a new output directory: $out" >&2
    exit 1
fi
for tool in gcc make tar xz "${cross}"{gcc,dlltool,objdump}; do
    command -v "$tool" >/dev/null || { echo "Missing build tool: $tool" >&2; exit 1; }
done

# Keep generated files on the Linux filesystem, including when the SDK goes to NTFS.
work=$(mktemp -d /tmp/usmproject-movie.XXXXXXXX)
trap 'rm -rf -- "$work"' EXIT
cp -- "$archive" "$work/source.tar.xz"
cd "$work"
printf '%s  source.tar.xz\n' "$sha" | sha256sum -c -
tar -xJf source.tar.xz
cd ffmpeg-8.1.4

asm=()
if ! command -v nasm >/dev/null; then asm=(--disable-asm); fi
./configure --prefix=/mingw64 --target-os=mingw32 --arch=x86_64 \
    --cross-prefix="$cross" --enable-cross-compile --extra-ldflags=-static-libgcc \
    --enable-version3 --enable-shared --disable-static --enable-small \
    --disable-debug --disable-doc --disable-programs --disable-network \
    --disable-autodetect --disable-avdevice --disable-avfilter --disable-pthreads \
    --disable-everything --enable-protocol=file --enable-demuxer=bink \
    --enable-decoder=bink,binkaudio_rdft,binkaudio_dct "${asm[@]}"

# FFmpeg can drop requested components with only a warning if a dependency is missing.
components=$(awk '$3 == 1 && $2 ~ /_(DECODER|ENCODER|MUXER|DEMUXER|PROTOCOL)$/ {print $2}' config_components.h | sort)
diff -u <(printf '%s\n' CONFIG_BINKAUDIO_DCT_DECODER CONFIG_BINKAUDIO_RDFT_DECODER \
    CONFIG_BINK_DECODER CONFIG_BINK_DEMUXER CONFIG_FILE_PROTOCOL) <(printf '%s\n' "$components")
make -j"${JOBS:-$(nproc)}" DESTDIR="$work/stage" install-libs install-headers

sdk="$work/stage/mingw64"
libs=(avformat-62 avcodec-62 avutil-60 swresample-6 swscale-9)
for lib in "${libs[@]}"; do
    dll="$sdk/bin/$lib.dll"
    test -s "$sdk/lib/$lib.def"
    test -s "$sdk/lib/lib${lib%-*}.dll.a"
    imports=$("${cross}objdump" -p "$dll" | awk '/DLL Name:/ {print $3}')
    printf '%s.dll imports: %s\n' "$lib" "${imports//$'\n'/ }"
    if grep -Eiq 'mingw|libgcc|winpthread|libstdc\+\+' <<< "$imports"; then
        echo "Unexpected MinGW runtime in $lib.dll" >&2
        exit 1
    fi
done

mkdir -p -- "$(dirname -- "$out")"
mkdir -- "$out"
mkdir "$out/bin" "$out/lib"
cp "$sdk/bin/"*.dll "$out/bin/"
cp "$sdk/lib/"*.dll.a "$sdk/lib/"*.def "$sdk/bin/"*.lib "$out/lib/"
cp -R "$sdk/include" "$out/"
cp COPYING.LGPLv3 "$out/LICENSE.txt"
echo "Created x64 Bink SDK in $out"
