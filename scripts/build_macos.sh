#!/usr/bin/env bash
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
BUILD_DIR="$ROOT/build-macos"

JPEG_ROOT="${1:-$HOME/uhdr-deps}"
if [ ! -f "$JPEG_ROOT/lib/libjpeg.a" ]; then
    if [ -f "/opt/homebrew/opt/jpeg-turbo/lib/libjpeg.a" ]; then
        JPEG_ROOT="/opt/homebrew/opt/jpeg-turbo"
    elif [ -f "/usr/local/opt/jpeg-turbo/lib/libjpeg.a" ]; then
        JPEG_ROOT="/usr/local/opt/jpeg-turbo"
    fi
fi

GENERATOR_FLAG=""
command -v ninja >/dev/null 2>&1 && GENERATOR_FLAG="-G Ninja"

echo "=== Configuring HDRGainMapExporter OFX (macOS Release, JPEG_ROOT=$JPEG_ROOT) ==="
cmake $GENERATOR_FLAG \
    -DCMAKE_BUILD_TYPE=Release \
    -DJPEG_ROOT="$JPEG_ROOT" \
    -S "$ROOT" \
    -B "$BUILD_DIR"

echo "=== Building ==="
cmake --build "$BUILD_DIR" --config Release

echo "=== Running C++ self-tests ==="
"$BUILD_DIR/test_pipeline"

echo "=== Verifying exported symbols ==="
nm -gU "$BUILD_DIR/HDRGainMapExporter.ofx.bundle/Contents/MacOS/HDRGainMapExporter.ofx"

echo "=== Build complete ==="
echo "Bundle: $BUILD_DIR/HDRGainMapExporter.ofx.bundle"
echo "To install for DaVinci Resolve, run:"
echo "  sudo cp -R \"$BUILD_DIR/HDRGainMapExporter.ofx.bundle\" /Library/OFX/Plugins/"
