#!/bin/sh
# Linux and macOS, build with: cmake --build build/linux (or build/macos)
if [ "$(uname)" = "Darwin" ]; then
    BUILD_DIR=build/macos
else
    BUILD_DIR=build/linux
fi

mkdir -p $BUILD_DIR
cd $BUILD_DIR

cmake ../.. -DCMAKE_BUILD_TYPE=Release

cd ../..
