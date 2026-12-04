@echo off
setlocal

echo ============================================================
echo  OBS Shoutout Manager - Installer
echo ============================================================
echo.

set SRC=%~dp0obs-shoutout-manager
set DEST=%ProgramData%\obs-studio\plugins\obs-shoutout-manager

if not exist "%SRC%\bin\64bit\obs-shoutout-manager.dll" goto BAD_ZIP

echo This will install to:
echo   %DEST%
echo.

REM --- Warn if OBS is running: the DLL is locked while it is open ---
tasklist /FI "IMAGENAME eq obs64.exe" 2>nul | find /I "obs64.exe" >nul
if not errorlevel 1 (
    echo WARNING: OBS is currently running.
    echo Close OBS completely, then run this installer again.
    echo.
    pause
    exit /b 1
)

echo Installing...
xcopy /E /I /Y /Q "%SRC%" "%DEST%" >nul
if errorlevel 1 goto COPY_FAILED

REM --- Remove copies in older locations so OBS cannot load a stale build ---
set OLD1=C:\Program Files\obs-studio\obs-plugins\64bit\obs-shoutout-manager.dll
set OLD2=%APPDATA%\obs-studio\plugins\obs-shoutout-manager
if exist "%OLD1%" (
    echo Removing old copy from Program Files...
    del /F /Q "%OLD1%" >nul 2>&1
)
if exist "%OLD2%" (
    echo Removing old copy from AppData...
    rd /S /Q "%OLD2%" >nul 2>&1
)

echo.
echo ============================================================
echo  Installed successfully.
echo.
echo  Next steps:
echo    1. Start OBS
echo    2. In the top menu bar, open  Docks -^> Shoutout Manager
echo    3. Paste your Twitch Client ID and Client Secret
echo    4. Click "Connect Twitch Account"
echo.
echo  Setup help: see README.md
echo ============================================================
echo.
pause
exit /b 0

:BAD_ZIP
echo ERROR: obs-shoutout-manager\bin\64bit\obs-shoutout-manager.dll
echo not found next to this installer.
echo.
echo Extract the whole ZIP first, keeping its folder structure,
echo then run install.bat from the extracted folder.
echo.
pause
exit /b 1

:COPY_FAILED
echo.
echo ERROR: Could not copy files to:
echo   %DEST%
echo.
echo Try right-clicking install.bat and choosing
echo "Run as administrator".
echo.
pause
exit /b 1
