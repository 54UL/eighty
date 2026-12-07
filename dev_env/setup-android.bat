@echo off
setlocal enabledelayedexpansion

REM ============================================================
REM  Eighty — Android development environment setup (Windows)
REM ============================================================

set "SCRIPT_DIR=%~dp0"
set "PROJECT_ROOT=%SCRIPT_DIR%.."
set "MOBILE_DIR=%PROJECT_ROOT%\src\Mobile"
set "ANDROID_DIR=%MOBILE_DIR%\android"
set "JNI_DIR=%ANDROID_DIR%\app\jni"

set "ANDROID_SDK_VERSION=34"
set "ANDROID_NDK_VERSION=26.1.10909125"
set "ANDROID_BUILD_TOOLS=34.0.0"
set "SDL2_VERSION=2.30.9"

echo === Eighty Android Setup ===

REM --- Check Java ---
where java >nul 2>&1
if errorlevel 1 (
    echo ERROR: Java not found. Install JDK 17+:
    echo   winget install EclipseAdoptium.Temurin.17.JDK
    exit /b 1
)
echo [OK] Java found

REM --- Android SDK ---
if not defined ANDROID_HOME (
    set "ANDROID_HOME=%LOCALAPPDATA%\Android\Sdk"
    echo [INFO] ANDROID_HOME not set, using default: !ANDROID_HOME!
)

if not exist "!ANDROID_HOME!" (
    echo [INFO] Android SDK not found at !ANDROID_HOME!
    echo.
    echo Install Android Studio or command-line tools:
    echo   https://developer.android.com/studio#command-line-tools-only
    echo.
    echo Then run:
    echo   set ANDROID_HOME=%%LOCALAPPDATA%%\Android\Sdk
    echo   sdkmanager --install "platforms;android-%ANDROID_SDK_VERSION%" ^
    echo                        "build-tools;%ANDROID_BUILD_TOOLS%" ^
    echo                        "ndk;%ANDROID_NDK_VERSION%" ^
    echo                        "cmake;3.22.1"
    exit /b 1
)
echo [OK] Android SDK: !ANDROID_HOME!

REM --- Install SDK components ---
set "SDKMANAGER=!ANDROID_HOME!\cmdline-tools\latest\bin\sdkmanager.bat"
if not exist "!SDKMANAGER!" set "SDKMANAGER=!ANDROID_HOME!\tools\bin\sdkmanager.bat"

if exist "!SDKMANAGER!" (
    echo [INFO] Installing required SDK components...
    call "!SDKMANAGER!" --install ^
        "platforms;android-%ANDROID_SDK_VERSION%" ^
        "build-tools;%ANDROID_BUILD_TOOLS%" ^
        "ndk;%ANDROID_NDK_VERSION%" ^
        "cmake;3.22.1"
) else (
    echo [WARN] sdkmanager not found — verify SDK components manually
)

REM --- NDK ---
set "NDK_DIR=!ANDROID_HOME!\ndk\%ANDROID_NDK_VERSION%"
if not exist "!NDK_DIR!" (
    echo ERROR: NDK %ANDROID_NDK_VERSION% not found at !NDK_DIR!
    exit /b 1
)
echo [OK] NDK: !NDK_DIR!

REM --- SDL2 source ---
set "SDL_LINK=%JNI_DIR%\SDL"
if exist "!SDL_LINK!" (
    echo [OK] SDL2 already present at !SDL_LINK!
) else (
    echo [INFO] SDL2 not found at !SDL_LINK!
    echo        Download SDL2-%SDL2_VERSION% source and extract to:
    echo        %SDL_LINK%
    echo.
    echo        Or if using Git Bash:
    echo        dev_env/setup-android.sh
)

REM --- Copy SDLActivity Java sources ---
set "SDL_JAVA_SRC=!SDL_LINK!\android-project\app\src\main\java\org\libsdl\app"
set "DEST_JAVA=%ANDROID_DIR%\app\src\main\java\org\libsdl\app"

if exist "!SDL_JAVA_SRC!" (
    if not exist "!DEST_JAVA!" mkdir "!DEST_JAVA!"
    xcopy /E /Y /Q "!SDL_JAVA_SRC!\*" "!DEST_JAVA!\" >nul
    echo [OK] SDLActivity Java sources copied
) else (
    echo [WARN] SDLActivity sources not found — run setup after placing SDL2 source
)

REM --- local.properties ---
echo sdk.dir=!ANDROID_HOME:\=/!> "%ANDROID_DIR%\local.properties"
echo ndk.dir=!NDK_DIR:\=/!>> "%ANDROID_DIR%\local.properties"
echo [OK] local.properties written

echo.
echo === Setup complete ===
echo.
echo Build: cd src\Mobile\android ^&^& gradlew assembleDebug
echo   Or:  dev_env\build-android.bat [--release]
