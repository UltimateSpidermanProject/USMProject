#!/usr/bin/env bash
# Translates the shaders and keeps the result in the repository, so that whoever
# builds the game does not need the shader compiler. Run it after changing a
# shader. Needs glslangValidator (package glslang-tools).
#   scripts/shaders.sh [folder with USMProject, default: this repository]
set -euo pipefail
ROOT=$(cd "${1:-$(dirname "${BASH_SOURCE[0]}")/..}" && pwd)
S=$ROOT/USMProject/tools/shaders
translate() {  # output, target, name, "-Ddefine" or "", source, files it includes...
  local out=$1 target=$2 name=$3 define=$4 source=$5; shift 5
  local hash; hash=$(sha256sum "$source" "$@" | cut -d' ' -f1 | sha256sum | cut -d' ' -f1)
  if [ -f "$out" ] && [ "$(head -1 "$out")" = "// openusm shader $hash" ]; then return; fi
  mkdir -p "$(dirname "$out")"
  glslangValidator -V --target-env "$target" $define --vn "$name" -o "$out.tmp" "$source" > /dev/null
  { echo "// openusm shader $hash"; tr -d '\r' < "$out.tmp"; } > "$out"
  rm "$out.tmp"
  echo "translated ${out#"$ROOT"/}"
}
for stage in vert frag; do
  translate "$S/compiled/viewport_$stage.h" vulkan1.0 "viewport_$stage" "" "$S/viewport.$stage" "$S/comic.glsl"
done
E=$S/enhanced
if [ -d "$E" ]; then
  # The list of variants is in CMakeLists.txt: name=file[:define]
  grep -oE '\b[a-z_]+=[a-z]+\.(vert|frag|comp)(:[A-Z]+)?' "$ROOT/USMProject/CMakeLists.txt" | while IFS='=:' read -r name file define; do
    translate "$S/compiled_remaster/enh_$name.h" vulkan1.2 "enh_$name" "${define:+-D$define}" "$E/$file" \
      "$E/lighting_passes.glsl" "$E/common.glsl" "$E/material.glsl" "$E/seen.glsl" "$E/beams.glsl" "$S/comic.glsl"
  done
fi
echo "Shaders up to date."
