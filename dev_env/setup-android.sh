#!/usr/bin/env bash
set -euo pipefail

# ============================================================
#  Eighty — Android development environment setup
#  Installs SDK, NDK, and symlinks SDL2 source for the build.
# ============================================================

SCRIPT_DIR="$(cd "$(dirname "$0")" && pwd)"
PROJECT_ROOT="$(cd "$SCRIPT_DIR/.." && pwd)"
MOBILE_DIR="$PROJECT_ROOT/src/Mobile"
ANDROID_DIR="$MOBILE_DIR/android"
JNI_DIR="$ANDROID_DIR/app/jni"

# --- Configuration (override via env vars) ---
ANDROID_SDK_VERSION="${ANDROID_SDK_VERSION:-34}"
ANDROID_NDK_VERSION="${ANDROID_NDK_VERSION:-26.1.10909125}"
ANDROID_BUILD_TOOLS="${ANDROID_BUILD_TOOLS:-34.0.0}"
SDL2_VERSION="${SDL2_VERSION:-2.30.9}"

echo "=== Eighty Android Setup ==="

# --- 1. Check Java ---
if ! command -v java &>/dev/null; then
    echo "ERROR: Java not found. Install JDK 17+:"
    echo "  Ubuntu:  sudo apt install openjdk-17-jdk"
    echo "  macOS:   brew install openjdk@17"
    echo "  Windows: winget install EclipseAdoptium.Temurin.17.JDK"
    exit 1
fi
echo "[OK] Java: $(java -version 2>&1 | head -1)"

# --- 2. Android SDK ---
if [ -z "${ANDROID_HOME:-}" ]; then
    ANDROID_HOME="$HOME/Android/Sdk"
    echo "[INFO] ANDROID_HOME not set, using default: $ANDROID_HOME"
fi

if [ ! -d "$ANDROID_HOME" ]; then
    echo "[INFO] Android SDK not found at $ANDROID_HOME"
    echo ""
    echo "Install Android Studio or the command-line tools:"
    echo "  https://developer.android.com/studio#command-line-tools-only"
    echo ""
    echo "Then run:"
    echo "  export ANDROID_HOME=\$HOME/Android/Sdk"
    echo "  sdkmanager --install 'platforms;android-$ANDROID_SDK_VERSION' \\"
    echo "                       'build-tools;$ANDROID_BUILD_TOOLS' \\"
    echo "                       'ndk;$ANDROID_NDK_VERSION' \\"
    echo "                       'cmake;3.22.1'"
    echo ""
    echo "Or re-run this script after installation."
    exit 1
fi
echo "[OK] Android SDK: $ANDROID_HOME"

# --- 3. Verify SDK components ---
SDKMANAGER="$ANDROID_HOME/cmdline-tools/latest/bin/sdkmanager"
if [ ! -f "$SDKMANAGER" ]; then
    SDKMANAGER="$ANDROID_HOME/tools/bin/sdkmanager"
fi

if [ -f "$SDKMANAGER" ]; then
    echo "[INFO] Installing required SDK components..."
    "$SDKMANAGER" --install \
        "platforms;android-$ANDROID_SDK_VERSION" \
        "build-tools;$ANDROID_BUILD_TOOLS" \
        "ndk;$ANDROID_NDK_VERSION" \
        "cmake;3.22.1" \
        2>/dev/null || echo "[WARN] sdkmanager failed — components may already be installed"
else
    echo "[WARN] sdkmanager not found — verify SDK components are installed manually"
fi

# --- 4. NDK ---
NDK_DIR="$ANDROID_HOME/ndk/$ANDROID_NDK_VERSION"
if [ ! -d "$NDK_DIR" ]; then
    echo "ERROR: NDK $ANDROID_NDK_VERSION not found at $NDK_DIR"
    echo "Install it:  sdkmanager --install 'ndk;$ANDROID_NDK_VERSION'"
    exit 1
fi
echo "[OK] NDK: $NDK_DIR"

# --- 5. SDL2 source ---
SDL_LINK="$JNI_DIR/SDL"

if [ -d "$SDL_LINK" ] || [ -L "$SDL_LINK" ]; then
    echo "[OK] SDL2 already linked at $SDL_LINK"
else
    # Try to find SDL2 source from vcpkg buildtrees
    VCPKG_SDL=""
    if [ -n "${VCPKG_ROOT:-}" ]; then
        VCPKG_SDL="$(find "$VCPKG_ROOT/buildtrees/sdl2/src" -maxdepth 1 -type d -name 'SDL2-*' 2>/dev/null | head -1 || true)"
    fi

    if [ -n "$VCPKG_SDL" ] && [ -d "$VCPKG_SDL" ]; then
        echo "[INFO] Found SDL2 source in vcpkg: $VCPKG_SDL"
        ln -s "$VCPKG_SDL" "$SDL_LINK"
    else
        # Download SDL2 source
        SDL2_TARBALL="SDL2-$SDL2_VERSION.tar.gz"
        SDL2_URL="https://github.com/libsdl-org/SDL/releases/download/release-$SDL2_VERSION/$SDL2_TARBALL"
        SDL2_EXTRACT="$JNI_DIR/SDL2-$SDL2_VERSION"

        if [ ! -d "$SDL2_EXTRACT" ]; then
            echo "[INFO] Downloading SDL2 $SDL2_VERSION..."
            curl -L -o "/tmp/$SDL2_TARBALL" "$SDL2_URL"
            tar xzf "/tmp/$SDL2_TARBALL" -C "$JNI_DIR"
            rm -f "/tmp/$SDL2_TARBALL"
        fi

        ln -s "$SDL2_EXTRACT" "$SDL_LINK"
    fi
    echo "[OK] SDL2 source linked at $SDL_LINK"
fi

# --- 6. Copy SDLActivity Java sources ---
SDL_JAVA_SRC="$SDL_LINK/android-project/app/src/main/java/org/libsdl/app"
DEST_JAVA="$ANDROID_DIR/app/src/main/java/org/libsdl/app"

if [ -d "$SDL_JAVA_SRC" ]; then
    mkdir -p "$DEST_JAVA"
    cp -r "$SDL_JAVA_SRC"/* "$DEST_JAVA/"
    echo "[OK] SDLActivity Java sources copied"
else
    echo "[WARN] SDLActivity sources not found at $SDL_JAVA_SRC"
    echo "       You may need to copy them manually from the SDL2 source."
fi

# --- 7. Create local.properties ---
LOCAL_PROPS="$ANDROID_DIR/local.properties"
echo "sdk.dir=$ANDROID_HOME" > "$LOCAL_PROPS"
echo "ndk.dir=$NDK_DIR" >> "$LOCAL_PROPS"
echo "[OK] local.properties written"

# --- 8. Gradle wrapper ---
if [ ! -f "$ANDROID_DIR/gradle/wrapper/gradle-wrapper.jar" ]; then
    echo "[INFO] Generating Gradle wrapper..."
    if command -v gradle &>/dev/null; then
        (cd "$ANDROID_DIR" && gradle wrapper --gradle-version 8.4)
    else
        echo "[WARN] gradle not found — install it or download the wrapper manually"
        echo "       https://gradle.org/install/"
    fi
fi

echo ""
echo "=== Setup complete ==="
echo ""
echo "Build commands:"
echo "  cd src/Mobile/android"
echo "  ./gradlew assembleDebug       # Build APK"
echo "  ./gradlew installDebug        # Build + install to connected device"
echo ""
echo "Or use the build script:"
echo "  dev_env/build-android.sh [--release]"
