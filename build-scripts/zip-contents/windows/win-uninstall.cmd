@echo off
rem Removes Sharp from this Windows user: the folder %LOCALAPPDATA%\Sharp and its entry in your PATH.
rem Programs you compiled are yours and are not touched.
rem
rem     double-click this file          (win-uninstall.cmd /quiet  does not wait at the end)
setlocal
set "DEST=%LOCALAPPDATA%\Sharp"
set "QUIET=%~1"

powershell -NoProfile -ExecutionPolicy Bypass -Command "$bin = Join-Path $env:LOCALAPPDATA 'Sharp\bin'; $path = [Environment]::GetEnvironmentVariable('Path', 'User'); if ($path) { $parts = $path.Split(';') | Where-Object { $_ -and ($_.TrimEnd('\') -ne $bin) }; [Environment]::SetEnvironmentVariable('Path', ($parts -join ';'), 'User') }"

if not exist "%DEST%\bin" if not exist "%DEST%\compiler" goto nothing
rem Everything of Sharp goes, but NOT %DEST%\packages and %DEST%\github.token: those are what the user
rem downloaded with hone and the user's login, not part of an install.
rmdir /s /q "%DEST%\bin"
rmdir /s /q "%DEST%\compiler"
rmdir /s /q "%DEST%\lib"
rmdir /s /q "%DEST%\examples"
rmdir /s /q "%DEST%\hone"
del /q "%DEST%\VERSION.txt" 2>nul
rem (this file may be the copy inside that folder: it cannot delete itself while it runs, so a second
rem  command line, started in that folder, does it after this script has ended)
cd /d "%TEMP%"
start "" /b /d "%DEST%" cmd /c "ping -n 2 127.0.0.1 >nul & del /q win-uninstall.cmd"
echo Sharp was removed from %DEST%. Open a new terminal: 'sharp' and 'sharpc' are gone from it.
if /i not "%QUIET%"=="/quiet" pause
exit /b 0

:nothing
echo Sharp is not installed in %DEST% (nothing to remove).
if /i not "%QUIET%"=="/quiet" pause
exit /b 0
