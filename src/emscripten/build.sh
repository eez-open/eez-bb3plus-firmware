#!/usr/bin/env bash
# Builds the BB3+ web simulator into build/web (see README.md):
#
#   ./build.sh            Release build
#   ./build.sh Debug      Debug build
#
# The Emscripten SDK is taken from $EMSDK, or ~/emsdk, unless emcc is already
# on the PATH.
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build_type="${1:-Release}"

if ! command -v emcc > /dev/null; then
    emsdk_dir="${EMSDK:-$HOME/emsdk}"
    if [ ! -f "$emsdk_dir/emsdk_env.sh" ]; then
        echo "Emscripten SDK not found: set EMSDK to its folder" >&2
        exit 1
    fi
    # shellcheck disable=SC1091
    source "$emsdk_dir/emsdk_env.sh" > /dev/null
fi

emcmake cmake -S "$script_dir" -B "$script_dir/build" -DCMAKE_BUILD_TYPE="$build_type"
cmake --build "$script_dir/build" -j"$(nproc)"

echo
echo "Built: $script_dir/build/web"
echo "Run:   python3 $script_dir/serve.py"
