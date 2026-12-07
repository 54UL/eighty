@echo off
setlocal enabledelayedexpansion

REM ============================================================
REM  Eighty — Android build script (Windows)
REM  Usage: build-android.bat [--release] [--install] [--clean]
REM ============================================================

set "SCRIPT_DIR=%~dp0"
set "ANDROID_DIR=%SCRIPT_DIR%..\src\Mobile\android"

set "BUILD_TYPE=assembleDebug"
set "INSTALL="
set "CLEAN="

:parse_args
if "%~1"=="" goto :done_args
if "%~1"=="--release" set "BUILD_TYPE=assembleRelease" & shift & goto :parse_args
if "%~1"=="--install" set "INSTALL=yes" & shift & goto :parse_args
if "%~1"=="--clean"   set "CLEAN=yes" & shift & goto :parse_args
if "%~1"=="--help"    goto :help
if "%~1"=="-h"        goto :help
echo Unknown option: %~1
exit /b 1

:help
echo Usage: build-android.bat [--release] [--install] [--clean]
exit /b 0

:done_args
if not exist "%ANDROID_DIR%\app\build.gradle" (
    echo ERROR: Android project not found. Run setup first:
    echo   dev_env\setup-android.bat
    exit /b 1
)

pushd "%ANDROID_DIR%"

if defined CLEAN (
    echo [INFO] Cleaning...
    call gradlew.bat clean
)

echo [INFO] Building (%BUILD_TYPE%)...
call gradlew.bat %BUILD_TYPE%

if defined INSTALL (
    set "INSTALL_TASK=%BUILD_TYPE:assemble=install%"
    echo [INFO] Installing (!INSTALL_TASK!)...
    call gradlew.bat !INSTALL_TASK!
)

popd
echo [INFO] Done.
