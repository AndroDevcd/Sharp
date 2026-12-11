@echo off
rem Removes Sharp from this Windows user: every installed version (the folders bin and versions of
rem %LOCALAPPDATA%\Sharp, and the file `current`) and its entry in your PATH.
rem Programs you compiled are yours and are not touched. What hone downloaded (the folder packages) and
rem your login (github.token) stay: they are not part of an install.
rem
rem     double-click this file          (win-uninstall.cmd /quiet  does not wait at the end)
rem     win-uninstall.cmd /quiet /root <folder>    another folder (tests, CI); the PATH is then left alone
rem
rem (To remove ONE version and keep the others:  hone sharp uninstall <version>)
setlocal enableextensions
set "QUIET="
set "ROOTARG="
:arguments
if "%~1"=="" goto argumentsdone
if /i "%~1"=="/quiet" set "QUIET=/quiet"
if /i "%~1"=="/root" set "ROOTARG=%~2"
if /i "%~1"=="/root" shift
shift
goto arguments
:argumentsdone
set "CUSTOM="
set "DEST=%LOCALAPPDATA%\Sharp"
if not "%SHARP_INSTALL_ROOT%"=="" set "CUSTOM=1"
if not "%SHARP_INSTALL_ROOT%"=="" set "DEST=%SHARP_INSTALL_ROOT%"
if not "%ROOTARG%"=="" set "CUSTOM=1"
if not "%ROOTARG%"=="" set "DEST=%ROOTARG%"
for %%I in ("%DEST%") do set "DEST=%%~fI"

if defined CUSTOM goto pathdone
powershell -NoProfile -ExecutionPolicy Bypass -Command "$bin = Join-Path $env:LOCALAPPDATA 'Sharp\bin'; $path = [Environment]::GetEnvironmentVariable('Path', 'User'); if ($path) { $parts = $path.Split(';') | Where-Object { $_ -and ($_.TrimEnd('\') -ne $bin) }; [Environment]::SetEnvironmentVariable('Path', ($parts -join ';'), 'User') }"
:pathdone

if not exist "%DEST%\bin" if not exist "%DEST%\versions" if not exist "%DEST%\compiler" goto nothing
rem Everything of Sharp goes, but NOT %DEST%\packages and %DEST%\github.token: those are what the user
rem downloaded with hone and the user's login, not part of an install.
if exist "%DEST%\bin" rmdir /s /q "%DEST%\bin"
if exist "%DEST%\versions" rmdir /s /q "%DEST%\versions"
del /q "%DEST%\current" "%DEST%\current.tmp" "%DEST%\options" 2>nul
rem (the files of an install of the old, flat kind)
for %%D in (compiler lib examples hone) do if exist "%DEST%\%%D" rmdir /s /q "%DEST%\%%D"
del /q "%DEST%\VERSION.txt" 2>nul
if exist "%DEST%\bin" goto stuck
if exist "%DEST%\versions" goto stuck
rem (this file may be the copy inside that folder: it cannot delete itself while it runs, so a second
rem  command line, started in that folder, does it after this script has ended)
cd /d "%TEMP%"
start "" /b /d "%DEST%" cmd /c "ping -n 2 127.0.0.1 >nul & del /q win-uninstall.cmd"
echo Sharp was removed from %DEST% (packages and github.token, if there are any, were kept). Open a new terminal: 'sharp' and 'sharpc' are gone from it.
if /i not "%QUIET%"=="/quiet" pause
exit /b 0

:stuck
echo Not everything could be removed from %DEST%: a Sharp program is probably still running. Close it and run this again.
if /i not "%QUIET%"=="/quiet" pause
exit /b 1

:nothing
echo Sharp is not installed in %DEST% (nothing to remove).
if /i not "%QUIET%"=="/quiet" pause
exit /b 0
