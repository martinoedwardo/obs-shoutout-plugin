@echo off
setlocal

echo ==============================================
echo  OBS Shoutout Manager - Build Script
echo ==============================================
echo.

REM ---------------------------------------------------------------------------
REM  EDIT THESE THREE PATHS IF NEEDED
REM ---------------------------------------------------------------------------

REM ---------------------------------------------------------------------------
REM  OBS COMPATIBILITY - READ THIS BEFORE UPGRADING OBS
REM
REM  OBS refuses to load a plugin built against a NEWER libobs than the OBS
REM  that is running. It happily loads plugins built against an OLDER libobs.
REM
REM  So: build against the OLDEST OBS version you want to support. The
REM  resulting DLL then keeps working on every newer OBS release with no
REM  rebuild needed when you upgrade OBS.
REM
REM  Recommendation: extract the OBS 30.0.0 sources to the path below and
REM  leave them there permanently. Do NOT re-point this at a newer OBS
REM  source just because you upgraded the OBS application.
REM ---------------------------------------------------------------------------
REM Where you extracted the OBS sources tarball (see note above)
set OBS_SOURCE=C:\obs-source

REM Where OBS Studio is installed (from the .exe installer)
set OBS_INSTALL=C:\Program Files\obs-studio

REM Qt6. Leave BLANK to auto-detect from the common locations below, or set
REM an explicit path to override. Any Qt 6.x works - Qt guarantees forward
REM binary compatibility within Qt 6, so building against 6.5 still runs
REM against the 6.8/6.9 that OBS ships.
set QT6_DIR=

REM ---------------------------------------------------------------------------
REM  Where the finished plugin DLL gets installed.
REM
REM  OBS scans this location in addition to its own program folder. It is set
REM  by AddExtraModulePaths() in obs-app.cpp, which on Windows resolves to
REM  CSIDL_COMMON_APPDATA -> C:\ProgramData (NOT %%APPDATA%%\Roaming).
REM
REM  Expected layout:
REM    <PLUGIN_ROOT>\bin\64bit\obs-shoutout-manager.dll
REM    <PLUGIN_ROOT>\data\locale\en-US.ini
REM
REM  OBS installer updates never touch this folder.
REM
REM  To use the OBS program folder instead, change PLUGIN_DIR to:
REM    set PLUGIN_DIR=%OBS_INSTALL%\obs-plugins\64bit
REM  (that one can be wiped by some OBS installer updates)
REM ---------------------------------------------------------------------------
set PLUGIN_ROOT=%ProgramData%\obs-studio\plugins\obs-shoutout-manager
set PLUGIN_DIR=%PLUGIN_ROOT%\bin\64bit
set PLUGIN_DATA=%PLUGIN_ROOT%\data

REM ---------------------------------------------------------------------------
set BUILD_DIR=%~dp0build_x64
set OBS_SDK=%~dp0obs-sdk

REM Version string written into the generated obsconfig.h. Cosmetic only -
REM the version OBS actually checks comes from %OBS_SOURCE%\libobs\obs-config.h
set OBS_TARGET_VERSION=30.0.0

REM --- Auto-detect Qt6 if not set explicitly above ---
set QT6_CFG=lib\cmake\Qt6\Qt6Config.cmake
if not defined QT6_DIR if exist "%OBS_SOURCE%\.deps\obs-deps-qt6-2025-08-23-x64\%QT6_CFG%" set "QT6_DIR=%OBS_SOURCE%\.deps\obs-deps-qt6-2025-08-23-x64"
if not defined QT6_DIR if exist "C:\Qt\6.8.3\msvc2022_64\%QT6_CFG%" set "QT6_DIR=C:\Qt\6.8.3\msvc2022_64"
if not defined QT6_DIR if exist "C:\Qt\6.8.3\msvc2019_64\%QT6_CFG%" set "QT6_DIR=C:\Qt\6.8.3\msvc2019_64"
if not defined QT6_DIR if exist "C:\Qt\6.7.3\msvc2019_64\%QT6_CFG%" set "QT6_DIR=C:\Qt\6.7.3\msvc2019_64"
if not defined QT6_DIR if exist "C:\Qt\6.7.0\msvc2019_64\%QT6_CFG%" set "QT6_DIR=C:\Qt\6.7.0\msvc2019_64"
if not defined QT6_DIR if exist "C:\Qt\6.5.3\msvc2019_64\%QT6_CFG%" set "QT6_DIR=C:\Qt\6.5.3\msvc2019_64"
if not defined QT6_DIR set "QT6_DIR=C:\Qt\6.8.3\msvc2022_64"

REM --- Check cmake ---
where cmake >nul 2>&1
if %ERRORLEVEL% NEQ 0 goto NO_CMAKE

REM --- Check MSVC ---
where cl >nul 2>&1
if %ERRORLEVEL% NEQ 0 goto NO_MSVC

REM --- Check OBS source ---
if not exist "%OBS_SOURCE%\libobs\obs-module.h" goto NO_OBS_SOURCE

REM --- Check Qt6 ---
if not exist "%QT6_DIR%\lib\cmake\Qt6\Qt6Config.cmake" goto NO_QT

REM --- Check OBS installed ---
REM OBS no longer needs to be installed to build - the import libraries
REM are generated from tools\*.def. This is only a friendly heads-up.
if not exist "%OBS_INSTALL%\bin\64bit\obs.dll" echo   NOTE: OBS not found at %OBS_INSTALL% - building anyway.

echo All dependencies found.
echo   OBS source:  %OBS_SOURCE%
echo   OBS install: %OBS_INSTALL%
echo   Qt6:         %QT6_DIR%
echo   Build dir:   %BUILD_DIR%
echo.

REM ---------------------------------------------------------------------------
REM  Step 1: Build the mini OBS SDK
REM
REM  We do NOT build OBS. We only need headers (already in %OBS_SOURCE%) plus
REM  two import libraries, which are generated from the checked-in .def
REM  files in tools\. Takes a couple of seconds instead of ~10 minutes, and
REM  needs no FFmpeg / obs-deps / Qt sources, and no OBS install.
REM ---------------------------------------------------------------------------
if exist "%OBS_SDK%\lib\obs.lib" if exist "%OBS_SDK%\lib\obs-frontend-api.lib" if exist "%OBS_SDK%\include\obsconfig.h" (
    echo [1/4] OBS SDK already generated - skipping.
    goto STEP2
)

echo [1/4] Generating OBS import libraries from installed OBS...
powershell -NoProfile -ExecutionPolicy Bypass -File "%~dp0tools\make-obs-sdk.ps1" -OutDir "%OBS_SDK%" -ObsVersion "%OBS_TARGET_VERSION%"
if %ERRORLEVEL% NEQ 0 goto SDK_FAILED

:STEP2
REM --- Step 2: Configure plugin ---
echo.
echo [2/4] Configuring plugin...

cmake -B "%BUILD_DIR%" -G "Visual Studio 17 2022" -A x64 -DCMAKE_BUILD_TYPE=RelWithDebInfo -DCMAKE_PREFIX_PATH="%QT6_DIR%" -DOBS_SOURCE_DIR="%OBS_SOURCE%" -DOBS_INSTALL_DIR="%OBS_INSTALL%" -DPLUGIN_INSTALL_DIR="%PLUGIN_DIR:\=/%" -DOBS_SDK_DIR="%OBS_SDK:\=/%" "%~dp0"
if %ERRORLEVEL% NEQ 0 goto PLUGIN_CMAKE_FAILED

REM --- Step 3: Build plugin ---
echo.
echo [3/4] Building plugin...

cmake --build "%BUILD_DIR%" --config RelWithDebInfo
if %ERRORLEVEL% NEQ 0 goto PLUGIN_BUILD_FAILED

REM --- Step 4: Install ---
echo.
echo [4/4] Installing to: %PLUGIN_DIR%

if not exist "%PLUGIN_DIR%" mkdir "%PLUGIN_DIR%"
if not exist "%PLUGIN_DATA%\locale" mkdir "%PLUGIN_DATA%\locale"
copy /Y "%~dp0data\locale\en-US.ini" "%PLUGIN_DATA%\locale\" >nul 2>&1

cmake --install "%BUILD_DIR%" --config RelWithDebInfo
if %ERRORLEVEL% NEQ 0 (
    echo cmake --install failed, trying direct copy...
    copy /Y "%BUILD_DIR%\RelWithDebInfo\obs-shoutout-manager.dll" "%PLUGIN_DIR%\"
    if %ERRORLEVEL% NEQ 0 goto INSTALL_FAILED
)

echo.
echo ============================================================
echo  SUCCESS!
echo  Plugin installed to:
echo  %PLUGIN_DIR%\obs-shoutout-manager.dll
echo.
echo  Data folder:
echo  %PLUGIN_DATA%
echo.
echo  OBS scans this location automatically - updates will NOT remove it.
echo.
echo  Restart OBS, then open Docks - Shoutout Manager in the top menu bar
echo ============================================================
pause
exit /b 0

REM ---------------------------------------------------------------------------
REM  Error handlers
REM ---------------------------------------------------------------------------
:NO_CMAKE
echo.
echo ERROR: cmake not found on PATH.
echo Download from https://cmake.org/download/
echo During install, select "Add CMake to the system PATH for all users"
pause & exit /b 1

:NO_MSVC
echo.
echo ERROR: MSVC compiler not on PATH.
echo Run vcvars64.bat first:
echo "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
pause & exit /b 1

:NO_OBS_SOURCE
echo.
echo ERROR: OBS source not found at:
echo   %OBS_SOURCE%\libobs\obs-module.h
echo.
echo Extract OBS-Studio-32.1.2-Sources.tar.gz with 7-Zip twice,
echo then rename the resulting folder to C:\obs-source
echo Edit OBS_SOURCE at the top of this script if you used a different path.
pause & exit /b 1

:NO_QT
echo.
echo ERROR: Qt6 not found at:
echo   %QT6_DIR%
echo.
echo Check what version was installed - open C:\Qt\ in Explorer
echo and update QT6_DIR at the top of this script to match.
echo Example: set QT6_DIR=C:\Qt\6.7.3\msvc2019_64
pause & exit /b 1

:SDK_FAILED
echo.
echo ERROR: Could not generate the OBS import libraries.
echo.
echo Checks:
echo   - Are you in the 'x64 Native Tools Command Prompt for VS 2022'?
echo     (dumpbin.exe and lib.exe must be on PATH)
echo   - Does this file exist?
echo       %OBS_INSTALL%\bin\64bit\obs.dll
echo   - Update OBS_INSTALL at the top of this script if OBS is elsewhere.
pause & exit /b 1

:PLUGIN_CMAKE_FAILED
echo.
echo ERROR: CMake configure for plugin failed.
echo Check the output above for details.
pause & exit /b 1

:PLUGIN_BUILD_FAILED
echo.
echo ERROR: Plugin build failed.
echo Check the output above for details.
pause & exit /b 1

:INSTALL_FAILED
echo.
echo ERROR: Could not copy DLL to OBS plugins folder.
echo Copy the DLL manually:
echo   FROM: %BUILD_DIR%\RelWithDebInfo\obs-shoutout-manager.dll
echo   TO:   %PLUGIN_DIR%\
pause & exit /b 1
