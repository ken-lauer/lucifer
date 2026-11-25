#!/bin/bash
#
# Build Lucifer as WebAssembly: wasm/build/lucifer-node.js (a command line program for
# node) and wasm/build/lucifer.mjs (an ES module for a browser worker).
#
# Usage: wasm/build.sh [ninja arguments]

set -euo pipefail
source "$(dirname "${BASH_SOURCE[0]}")/env.sh"

# toml-f is the one library Lucifer needs that Bmad does not.
tomlf=$BUILD_DIR/deps/toml-f
if [ ! -d "$tomlf" ]; then
  git clone --depth=1 -b "$TOMLF_TAG" https://github.com/toml-f/toml-f "$tomlf"
fi

python3 "$WASM_DIR/gen_ninja.py" --toolchain "$LUCIFER_WASM_TC" --bmad-build "$BMAD_WASM_BUILD" \
  --tomlf "$tomlf" --build-dir "$BUILD_DIR"
ninja -C "$BUILD_DIR" "$@"
