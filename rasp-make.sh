#!/usr/bin/env bash
set -euo pipefail

script_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build_dir="$script_dir/src/cm5/build"

mkdir -p "$build_dir"
cd "$build_dir"
cmake .. -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
make -j"$(nproc)"
