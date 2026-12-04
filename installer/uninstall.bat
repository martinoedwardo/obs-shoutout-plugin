@echo off
setlocal

echo ============================================================
echo  OBS Shoutout Manager - Uninstaller
echo ============================================================
echo.

set DEST=%ProgramData%\obs-studio\plugins\obs-shoutout-manager
set CFG=%APPDATA%\obs-studio\plugin_config\obs-shoutout-manager

tasklist /FI "IMAGENAME eq obs64.exe" 2>nul | find /I "obs64.exe" >nul
if not errorlevel 1 (
    echo WARNING: OBS is currently running.
    echo Close OBS completely, then run this uninstaller again.
    echo.
    pause
    exit /b 1
)

if exist "%DEST%" (
    rd /S /Q "%DEST%"
    echo Removed plugin files.
) else (
    echo Plugin was not installed at %DEST%
)

echo.
echo Your Twitch credentials and saved login are still at:
echo   %CFG%
echo.
set /p KEEP=Delete those too? (y/N):
if /I "%KEEP%"=="y" (
    if exist "%CFG%" (
        rd /S /Q "%CFG%"
        echo Removed saved credentials.
    )
)

echo.
echo Done.
pause
