#!/usr/bin/env bash
set -euo pipefail

SRC="${1:-$HOME/git/c-toxcore}"
BUILD="$HOME/git/build-toxcore"

git -C "$SRC" checkout v0.2.24

cmake -S "$SRC" -B "$BUILD" -G Ninja -DBUILD_TOXAV=OFF -DENABLE_STATIC=ON -DCMAKE_BUILD_TYPE=Release
cmake --build "$BUILD" -j"$(nproc)"
