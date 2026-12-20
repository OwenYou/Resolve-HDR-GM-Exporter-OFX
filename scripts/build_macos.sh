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

MACOS_DEPLOYMENT_TARGET="${MACOSX_DEPLOYMENT_TARGET:-12.0}"

GENERATOR_FLAG=""
command -v ninja >/dev/null 2>&1 && GENERATOR_FLAG="-G Ninja"

echo "=== Configuring HDRGainMapExporter OFX (macOS Release, minOS=$MACOS_DEPLOYMENT_TARGET, JPEG_ROOT=$JPEG_ROOT) ==="
cmake $GENERATOR_FLAG \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$MACOS_DEPLOYMENT_TARGET" \
    -DJPEG_ROOT="$JPEG_ROOT" \
    -S "$ROOT" \
    -B "$BUILD_DIR"

echo "=== Building ==="
cmake --build "$BUILD_DIR" --config Release

echo "=== Running C++ self-tests ==="
"$BUILD_DIR/test_pipeline"

echo "=== Verifying exported symbols (EN) ==="
nm -gU "$BUILD_DIR/HDRGainMapExporter.ofx.bundle/Contents/MacOS/HDRGainMapExporter.ofx"

echo "=== Verifying exported symbols (ZH) ==="
nm -gU "$BUILD_DIR/HDRGainMapExporter_ZH.ofx.bundle/Contents/MacOS/HDRGainMapExporter_ZH.ofx"

if command -v vtool >/dev/null 2>&1; then
    echo "=== Verifying Mach-O deployment target (EN) ==="
    vtool -show-build "$BUILD_DIR/HDRGainMapExporter.ofx.bundle/Contents/MacOS/HDRGainMapExporter.ofx"
    echo "=== Verifying Mach-O deployment target (ZH) ==="
    vtool -show-build "$BUILD_DIR/HDRGainMapExporter_ZH.ofx.bundle/Contents/MacOS/HDRGainMapExporter_ZH.ofx"
fi

echo "=== Build complete ==="
echo "Bundles (can be installed individually or side-by-side):"
echo "  English: $BUILD_DIR/HDRGainMapExporter.ofx.bundle"
echo "  Chinese: $BUILD_DIR/HDRGainMapExporter_ZH.ofx.bundle"
echo "To install for DaVinci Resolve, copy either or both bundles:"
echo "  sudo cp -R \"$BUILD_DIR/HDRGainMapExporter.ofx.bundle\" /Library/OFX/Plugins/"
echo "  sudo cp -R \"$BUILD_DIR/HDRGainMapExporter_ZH.ofx.bundle\" /Library/OFX/Plugins/"
