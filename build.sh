#!/bin/bash
set -e

echo "==> Syncing submodules..."
git submodule update --init --recursive

echo "==> Cleaning old build directory..."
 rm -rf build

BUILD_TARGET=${1:-linux}
if [ "$BUILD_TARGET" == "windows" ]; then
    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release \
          -DCMAKE_TOOLCHAIN_FILE=toolchain-mingw-w64.cmake
else
    cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
fi

echo "==> Building project..."
cmake --build build
echo "==> Build complete! Executable is in ./build/"



