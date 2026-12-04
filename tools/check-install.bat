@echo off
setlocal EnableDelayedExpansion

echo ============================================================
echo  Shoutout Manager - install check
echo ============================================================
echo.

set PLUGIN_ROOT=%ProgramData%\obs-studio\plugins\obs-shoutout-manager
set DLL=%PLUGIN_ROOT%\bin\64bit\obs-shoutout-manager.dll

echo [1] Expected layout under C:\ProgramData
echo.
if exist "%PLUGIN_ROOT%"                 (echo   [ok]      %PLUGIN_ROOT%)            else (echo   MISSING   %PLUGIN_ROOT%)
if exist "%PLUGIN_ROOT%\bin\64bit"       (echo   [ok]      bin\64bit)                else (echo   MISSING   bin\64bit)
if exist "%DLL%"                         (echo   [ok]      obs-shoutout-manager.dll) else (echo   MISSING   obs-shoutout-manager.dll)
if exist "%PLUGIN_ROOT%\data"            (echo   [ok]      data)                     else (echo   MISSING   data)
if exist "%PLUGIN_ROOT%\data\locale\en-US.ini" (echo   [ok]      data\locale\en-US.ini) else (echo   MISSING   data\locale\en-US.ini)
echo.

echo [2] Stale copies in other locations
echo.
if exist "C:\Program Files\obs-studio\obs-plugins\64bit\obs-shoutout-manager.dll" (
    echo   WARNING  old copy still in Program Files - delete it:
    echo     del "C:\Program Files\obs-studio\obs-plugins\64bit\obs-shoutout-manager.dll"
) else (
    echo   [ok]     none in Program Files
)
if exist "%APPDATA%\obs-studio\plugins\obs-shoutout-manager" (
    echo   WARNING  copy in %%APPDATA%% - OBS never scans this on Windows, remove it:
    echo     rd /s /q "%APPDATA%\obs-studio\plugins\obs-shoutout-manager"
) else (
    echo   [ok]     none in APPDATA
)
echo.

echo [3] What the latest OBS log says
echo.
set LOGDIR=%APPDATA%\obs-studio\logs
set LATEST=
for /f "delims=" %%F in ('dir /b /o-d "%LOGDIR%\*.txt" 2^>nul') do (
    if not defined LATEST set LATEST=%%F
)
if not defined LATEST (
    echo   No OBS logs found in %LOGDIR%
) else (
    echo   %LOGDIR%\!LATEST!
    echo.
    echo   --- lines mentioning shoutout / module loading ---
    findstr /i "shoutout-manager Loading module Failed to initialize module Failed to load" "%LOGDIR%\!LATEST!"
    echo   --- end ---
)
echo.
echo If section [1] is all [ok] but the log shows nothing about
echo obs-shoutout-manager, OBS has not rescanned yet - fully quit
echo and restart OBS, then run this again.
echo.
pause
