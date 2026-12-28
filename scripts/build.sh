#!/usr/bin/env bash
# Builds USMProject and runs its unit tests. Linux or WSL (Ubuntu 22.04 is the
# tested toolchain). No game data is needed to build.
#
#   scripts/build.sh deps              say which packages are missing
#   scripts/build.sh tests [filter]    native build + unit tests
#   scripts/build.sh windows           cross-build the Windows programs
#   scripts/build.sh all               both
#
# Programs for Windows end up in build/windows. Environment:
#   CLEAN=1       start over            JOBS=n    parallel jobs (default: cores)
#   OBJ=dir       where objects go      OUT=dir   where the Windows programs go
#   OPENUSM_GAME  game folder (the one with Data\packs); default: pc/<name>
#   OPENUSM_GAME_ICON  explicit .ico file; default: GameIcon.ico if found
# Without the game, the tests that read it are skipped, not failed.
set -euo pipefail
ROOT=$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)
MODE=${1:-all}
JOBS=${JOBS:-$(nproc)}
SHARDS=${SHARDS:-4}
OUT=${OUT:-$ROOT/build/windows}
SRC=$ROOT/openusm
# Building on a Windows drive from WSL is slow: keep the objects on Linux's disk.
if [ -z "${OBJ:-}" ]; then
  case "$ROOT" in
    /mnt/*) OBJ=${XDG_CACHE_HOME:-$HOME/.cache}/openusm/$(printf %s "$ROOT" | cksum | cut -d' ' -f1) ;;
    *) OBJ=$ROOT/build/obj ;;
  esac
fi

missing=()
need() { command -v "$1" > /dev/null 2>&1 || missing+=("$2"); }
need_file() { [ -e "$1" ] || missing+=("$2"); }
check_deps() {
  need cmake cmake
  need ninja ninja-build
  if [ "$1" != windows ]; then need g++ g++; fi
  if [ "$1" != tests ]; then
    need x86_64-w64-mingw32-g++ g++-mingw-w64-x86-64
    need i686-w64-mingw32-g++ g++-mingw-w64-i686
    need glslangValidator glslang-tools
  fi
  if [ ${#missing[@]} -gt 0 ]; then
    echo "Missing packages. On Ubuntu or Debian:"
    echo "  sudo apt install ${missing[*]}"
    exit 3
  fi
}

game_folder() {
  if [ -n "${OPENUSM_GAME:-}" ]; then echo "$OPENUSM_GAME"; return; fi
  if [ -f "$ROOT/game_folder.txt" ]; then  # saved by SETUP, as a Windows path
    local saved; saved=$(tr -d '\r\n' < "$ROOT/game_folder.txt" | sed -E 's#\\#/#g; s#^([A-Za-z]):#/mnt/\L\1#')
    if [ -f "$saved/Data/packs/amalga_PC.PAK" ]; then echo "$saved"; return; fi
  fi
  local d
  for d in "$ROOT"/pc "$ROOT"/pc/*/; do
    if [ -f "${d%/}/Data/packs/amalga_PC.PAK" ]; then echo "${d%/}"; return; fi
  done
}

build() {  # name, extra cmake arguments
  local dir=$OBJ/$1 log=$OBJ/$1.log; shift
  if [ "${CLEAN:-0}" = 1 ]; then rm -rf "$dir"; fi
  mkdir -p "$dir"
  if ! cmake -S "$SRC" -B "$dir" -G Ninja -DCMAKE_BUILD_TYPE=Release "$@" > "$log" 2>&1; then
    tail -30 "$log"; echo "CONFIGURE FAILED (log: $log)"; exit 1
  fi
  if ! cmake --build "$dir" -j "$JOBS" >> "$log" 2>&1; then
    grep -E 'error|Error' "$log" | head -30; echo "BUILD FAILED (log: $log)"; exit 1
  fi
  # A warning is a failure in this project.
  if grep -E 'warning:' "$log" | sort -u | head -20 | grep .; then echo "BUILD HAS WARNINGS (log: $log)"; exit 1; fi
}

run_tests() {
  build native -DOPENUSM_BUILD_TOOLS=OFF
  local game; game=$(game_folder)
  if [ -n "$game" ]; then
    export OPENUSM_CORPUS=$game/Data/packs/pc OPENUSM_AMALGAPAK=$game/Data/packs/amalga_PC.PAK
    echo "Game data: found"
  else
    unset OPENUSM_CORPUS OPENUSM_AMALGAPAK
    echo "Game data: not found, the tests that read it are skipped"
  fi
  cd "$OBJ/native"
  rm -f run.*.txt
  local pids=() i rc=0
  for i in $(seq 1 "$SHARDS"); do
    ./openusm_tests ${1:+"$1"} --shard "$i/$SHARDS" > "run.$i.txt" 2>&1 & pids+=($!)
  done
  for i in "${pids[@]}"; do wait "$i" || rc=1; done
  grep -h -A4 -E 'FAIL|no test case matches' run.*.txt | head -60 || true
  # The shards have to add up, or one of them crashed.
  local matched total
  matched=$(grep -hoE 'matched [0-9]+' run.1.txt | grep -oE '[0-9]+' || true)
  total=$(sed -nE 's/^([0-9]+) passed, ([0-9]+) failed, ([0-9]+) skipped \(of ([0-9]+)\)$/\1 \2 \3 \4/p' run.*.txt |
    awk '{p+=$1;f+=$2;s+=$3;n+=$4} END{print p+0,f+0,s+0,n+0}')
  local p f s n; read -r p f s n <<< "$total"
  if [ "$n" != "${matched:-none}" ]; then echo "TESTS INCOMPLETE: ran $n of ${matched:-none}"; rc=1; fi
  echo "TESTS: $p passed, $f failed, $s skipped (of $n)"
  cd "$ROOT"
  return $rc
}

build_windows() {
  local icon=${OPENUSM_GAME_ICON:-} game
  local -a bridge_resources=()
  if [ -n "$icon" ]; then
    if [ ! -f "$icon" ]; then
      echo "OPENUSM_GAME_ICON file not found: $icon" >&2
      exit 1
    fi
  else
    game=$(game_folder)
    if [ -n "$game" ] && [ -f "$game/GameIcon.ico" ]; then icon=$game/GameIcon.ico; fi
  fi
  if [ -n "$icon" ]; then icon=$(realpath "$icon"); fi
  mkdir -p "$OUT"
  build windows -DCMAKE_TOOLCHAIN_FILE="$ROOT/scripts/mingw.cmake" \
    '-DCMAKE_EXE_LINKER_FLAGS=-static-libgcc -static-libstdc++' -DOPENUSM_VULKAN=ON \
    -DOPENUSM_VULKAN_HEADERS="$SRC/third_party/vulkan" -DOPENUSM_VOLK_DIR="$SRC/third_party/volk" \
    "-DOPENUSM_GAME_ICON=$icon"
  # The game's movie decoder (binkw32.dll) is 32-bit, so its helper is too.
  if [ -n "$icon" ]; then
    (cd "$OBJ/windows" && i686-w64-mingw32-windres -i USMProject.rc -O coff -o bridge_icon.o)
    bridge_resources+=("$OBJ/windows/bridge_icon.o")
  fi
  i686-w64-mingw32-g++ -std=c++17 -O2 -municode -mwindows -static "$SRC/tools/movie_bridge32.cpp" \
    "${bridge_resources[@]}" -o "$OUT/movie_bridge32.exe" -lshell32
  cp "$OBJ"/windows/*.exe "$OUT/"
  if compgen -G "$OBJ/windows/*.dll" > /dev/null; then cp "$OBJ"/windows/*.dll "$OUT/"; fi
  cp -R "$OBJ/windows/licenses" "$OUT/"
  echo "WINDOWS: $OUT"
}

case "$MODE" in
  deps) check_deps all; echo "All packages found." ;;
  tests) check_deps tests; run_tests "${2:-}" ;;
  windows) check_deps windows; build_windows ;;
  all) check_deps all; run_tests; build_windows ;;
  *) sed -n '2,17p' "$0"; exit 2 ;;
esac
