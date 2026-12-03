#!/bin/sh
# Fetch the dynarmic A32 JIT (azahar-emu fork, 0BSD; upstream lioncash/dynarmic is frozen since 2024-03,
# see docs/kb/arm-on-x64.md) into build/deps/dynarmic, with its bundled externals. Pinned commit.
set -e
ROOT=$(cd "$(dirname "$0")/.." && pwd)
DEST="$ROOT/build/deps/dynarmic"
COMMIT=a46601580d5512d324104f985b5f0209dc980ddc
if [ ! -d "$DEST/.git" ]; then
    git clone --recurse-submodules https://github.com/azahar-emu/dynarmic.git "$DEST"
fi
git -C "$DEST" fetch --depth 1 origin "$COMMIT" 2>/dev/null || true
git -C "$DEST" checkout -q "$COMMIT"
git -C "$DEST" submodule update --init --recursive --depth 1
echo "dynarmic at $(git -C "$DEST" rev-parse --short HEAD)"
