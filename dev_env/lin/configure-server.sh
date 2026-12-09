#!/bin/bash
# Configure (but don't build) the headless server.
# Useful when you only want to regenerate the CMake cache.
#
# Usage:
#   ./dev_env/lin/configure-server.sh               # Debug configure
#   ./dev_env/lin/configure-server.sh --release      # Release configure
#   ./dev_env/lin/configure-server.sh --clean        # Wipe and reconfigure
set -euo pipefail

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/../.." && pwd)"
SRC_DIR="$PROJECT_ROOT/src"

BUILD_TYPE="Debug"
CLEAN=false

while [[ $# -gt 0 ]]; do
    case "$1" in
        --clean)   CLEAN=true ;;
        --release) BUILD_TYPE="Release" ;;
        *) echo "Unknown option: $1"; exit 1 ;;
    esac
    shift
done

BUILD_DIR="$SRC_DIR/build"

if [ -z "${VCPKG_ROOT:-}" ]; then
    echo "ERROR: VCPKG_ROOT is not set. Run setup-dev.sh or set it manually."
    exit 1
fi

if $CLEAN && [ -d "$BUILD_DIR" ]; then
    echo "[configure-server] Cleaning $BUILD_DIR ..."
    rm -rf "$BUILD_DIR"
fi

echo "[configure-server] Configuring ($BUILD_TYPE, HEADLESS=ON) ..."
mkdir -p "$BUILD_DIR"

OVERLAY_ARG=""
if [ -d "$PROJECT_ROOT/overlay-ports" ]; then
    OVERLAY_ARG="-DVCPKG_OVERLAY_PORTS=$PROJECT_ROOT/overlay-ports"
fi

cmake -S "$SRC_DIR" -B "$BUILD_DIR" \
    -DCMAKE_BUILD_TYPE="$BUILD_TYPE" \
    -DCMAKE_TOOLCHAIN_FILE="$VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" \
    $OVERLAY_ARG \
    -DEIGHTY_HEADLESS=ON

echo "[configure-server] Done. Build dir: $BUILD_DIR"
echo "  Next: ./dev_env/lin/build-server.sh"
