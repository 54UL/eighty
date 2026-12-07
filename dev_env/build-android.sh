#!/usr/bin/env bash
set -euo pipefail

# ============================================================
#  Eighty — Android build script
#  Usage: build-android.sh [--release] [--install] [--clean]
# ============================================================

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
ANDROID_DIR="$SCRIPT_DIR/../src/Mobile/android"

BUILD_TYPE="assembleDebug"
INSTALL=""
CLEAN=""

for arg in "$@"; do
    case "$arg" in
        --release) BUILD_TYPE="assembleRelease" ;;
        --install) INSTALL="yes" ;;
        --clean)   CLEAN="yes" ;;
        --help|-h)
            echo "Usage: build-android.sh [--release] [--install] [--clean]"
            echo "  --release   Build release APK"
            echo "  --install   Install to connected device after build"
            echo "  --clean     Clean before building"
            exit 0
            ;;
        *)
            echo "Unknown option: $arg"
            exit 1
            ;;
    esac
done

if [ ! -f "$ANDROID_DIR/app/build.gradle" ]; then
    echo "ERROR: Android project not found. Run setup first:"
    echo "  dev_env/setup-android.sh"
    exit 1
fi

cd "$ANDROID_DIR"

if [ -n "$CLEAN" ]; then
    echo "[INFO] Cleaning..."
    ./gradlew clean
fi

echo "[INFO] Building ($BUILD_TYPE)..."
./gradlew "$BUILD_TYPE"

if [ -n "$INSTALL" ]; then
    INSTALL_TASK="${BUILD_TYPE/assemble/install}"
    echo "[INFO] Installing ($INSTALL_TASK)..."
    ./gradlew "$INSTALL_TASK"
fi

# Show APK location
if [ "$BUILD_TYPE" = "assembleRelease" ]; then
    APK_DIR="app/build/outputs/apk/release"
else
    APK_DIR="app/build/outputs/apk/debug"
fi

if [ -d "$APK_DIR" ]; then
    echo ""
    echo "=== APK output ==="
    ls -la "$APK_DIR"/*.apk 2>/dev/null || echo "(no APK found)"
fi
