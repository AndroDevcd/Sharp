@echo off
rem Installs Sharp @VERSION@ for the current Windows user. No administrator rights needed.
rem
rem     double-click this file          (or run it from a terminal;  win-install.cmd /quiet  does not wait at the end)
rem     win-install.cmd /quiet /root <folder>     install into another folder (tests, CI); the PATH is then left alone
rem                                               (the environment variable SHARP_INSTALL_ROOT does the same as /root)
rem
rem What it does: Sharp lives in %LOCALAPPDATA%\Sharp, every version SIDE BY SIDE:
rem
rem     bin\                the starters on your PATH: sharp.exe  sdb.exe  sharpc.cmd  hone.cmd (each version carries its own: `hone sharp use` puts them here;
rem                         they run the version named in `current`)
rem     versions\<version>\ one whole version: sharp-vm.exe (the VM), sharp-vm-debug.exe (the debug VM: `sharp --debug`), sdb.exe,
rem                         sharpgui.dll, compiler, lib, examples, hone, VERSION.txt
rem     current             a text file: the version in use
rem     packages\           what hone downloaded (shared by every version; no install or uninstall removes it)
rem
rem This installer adds the version it came with as versions\<version>\ (an installed version of the
rem same number is replaced, no other is touched), makes it the one in use, adds <root>\bin to your PATH
rem (the user's PATH, not the system's) and compiles and runs a small program to prove that it works.
rem An older install in the flat layout (sharp.exe in bin, compiler and lib beside it) is moved to
rem versions\<its version> first.
setlocal enableextensions
set "HERE=%~dp0"
for %%I in ("%HERE%..\shared") do set "SHARED=%%~fI"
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
rem what the starters and the proof below use: this root, and no version chosen by the environment
set "SHARP_INSTALL_ROOT=%DEST%"
set "SHARP_VERSION="

rem the version this zip holds: the first line of its VERSION.txt, "Sharp 0.7.0"
set "VERSION=@VERSION@"
set "FIRST="
if exist "%HERE%..\VERSION.txt" set /p FIRST=<"%HERE%..\VERSION.txt"
if defined FIRST for /f "tokens=2" %%V in ("%FIRST%") do set "VERSION=%%V"
echo %VERSION%| findstr /r /c:"^[0-9A-Za-z][0-9A-Za-z._+-]*$" >nul
if errorlevel 1 goto broken

if not exist "%HERE%sharp-vm.exe" goto broken
if not exist "%SHARED%\lib" goto broken
if not exist "%SHARED%\compiler" goto broken
if not exist "%HERE%starter.exe" goto broken

set "VERSIONS=%DEST%\versions"
set "TARGET=%VERSIONS%\%VERSION%"

rem A Sharp program that is still running keeps its VM locked, and Windows then refuses to
rem replace the folder it is in. So this is checked first, before anything is changed (opening the file
rem to add nothing to it fails exactly when a program is using it). Each program of the version: the VM,
rem the debug VM, the debugger - and sharp.exe, the VM of a version of this number from before it had two.
for %%P in (sharp-vm.exe sharp-vm-debug.exe sdb.exe sharp.exe) do (
    if exist "%TARGET%\%%P" (
        2>nul ( >>"%TARGET%\%%P" call ) || goto running
    )
)
if exist "%DEST%\compiler" if exist "%DEST%\bin\sharp.exe" (
    2>nul ( >>"%DEST%\bin\sharp.exe" call ) || goto running
)

echo Installing Sharp %VERSION% into %DEST% ...
mkdir "%VERSIONS%" 2>nul
mkdir "%DEST%\bin" 2>nul

rem ---- an install of the OLD kind (flat: bin\sharp.exe, compiler\ and lib\ right under the root): its files
rem move, whole and not deleted, to versions\<the old version>\ - so it stays usable beside this one
if exist "%DEST%\compiler" ( call :migrate || goto nocopy )

rem ---- the new version is written to <version>.part and renamed when it is whole
if exist "%TARGET%.part" rmdir /s /q "%TARGET%.part"
mkdir "%TARGET%.part"
copy /y "%HERE%sharp-vm.exe" "%TARGET%.part\" >nul
rem the debug VM: what `sharp --debug` runs
if exist "%HERE%sharp-vm-debug.exe" copy /y "%HERE%sharp-vm-debug.exe" "%TARGET%.part\" >nul
rem sdb, the debugger
if exist "%HERE%sdb.exe" copy /y "%HERE%sdb.exe" "%TARGET%.part\" >nul
rem the GUI's native library goes beside the VM: std.guikit loads it from the VM's own folder
if exist "%HERE%sharpgui.dll" copy /y "%HERE%sharpgui.dll" "%TARGET%.part\" >nul
copy /y "%HERE%..\VERSION.txt" "%TARGET%.part\" >nul 2>nul
xcopy /e /i /q /y "%SHARED%\compiler" "%TARGET%.part\compiler" >nul
xcopy /e /i /q /y "%SHARED%\lib" "%TARGET%.part\lib" >nul
xcopy /e /i /q /y "%SHARED%\examples" "%TARGET%.part\examples" >nul
rem hone, the package manager
if exist "%SHARED%\hone" xcopy /e /i /q /y "%SHARED%\hone" "%TARGET%.part\hone" >nul
rem the starters this version brings: `hone sharp use` puts them in bin\ when the version becomes the one in use
mkdir "%TARGET%.part\starters" 2>nul
copy /y "%HERE%starter.exe" "%TARGET%.part\starters\" >nul
copy /y "%HERE%sharpc.cmd" "%TARGET%.part\starters\" >nul
if exist "%HERE%hone.cmd" copy /y "%HERE%hone.cmd" "%TARGET%.part\starters\" >nul
if not exist "%TARGET%.part\sharp-vm.exe" goto nocopy
if not exist "%TARGET%.part\lib" goto nocopy

rem ---- an installed version of this same number is replaced now that the new one is whole
if exist "%TARGET%.old" rmdir /s /q "%TARGET%.old"
if exist "%TARGET%" move "%TARGET%" "%TARGET%.old" >nul
if exist "%TARGET%" goto running_part
move "%TARGET%.part" "%TARGET%" >nul
if not exist "%TARGET%\sharp-vm.exe" goto nocopy
if exist "%TARGET%.old" rmdir /s /q "%TARGET%.old"

rem ---- the starters, in bin\ (a file that is the same is left alone; a running one is renamed out of the way)
call :put "%HERE%starter.exe" "%DEST%\bin\sharp.exe"
if errorlevel 1 goto nocopy
call :put "%HERE%starter.exe" "%DEST%\bin\sdb.exe"
if errorlevel 1 goto nocopy
call :put "%HERE%sharpc.cmd" "%DEST%\bin\sharpc.cmd"
if errorlevel 1 goto nocopy
if exist "%HERE%hone.cmd" call :put "%HERE%hone.cmd" "%DEST%\bin\hone.cmd"
if errorlevel 1 goto nocopy
copy /y "%HERE%win-uninstall.cmd" "%DEST%\" >nul

rem ---- this version is the one in use: `current` is written to a temporary file and renamed
<nul set /p "=%VERSION%" >"%DEST%\current.tmp"
move /y "%DEST%\current.tmp" "%DEST%\current" >nul
if errorlevel 1 goto nocopy

rem ---- the PATH of this user: add <root>\bin once (PowerShell: no length limit, and running programs are told)
if defined CUSTOM goto pathdone
powershell -NoProfile -ExecutionPolicy Bypass -Command "$bin = Join-Path $env:LOCALAPPDATA 'Sharp\bin'; $path = [Environment]::GetEnvironmentVariable('Path', 'User'); $parts = @(); if ($path) { $parts = @($path.Split(';') | Where-Object { $_ -and ($_.TrimEnd('\') -ne $bin) }) }; $parts += $bin; [Environment]::SetEnvironmentVariable('Path', ($parts -join ';'), 'User')"
if errorlevel 1 echo (the PATH could not be changed: add %DEST%\bin to your PATH by hand)
:pathdone

rem ---- the proof, through the starters in bin\: compile and run the example, ask hone
set "WORK=%TEMP%\sharp-install-test"
if exist "%WORK%" rmdir /s /q "%WORK%"
mkdir "%WORK%"
call "%DEST%\bin\sharpc.cmd" "%TARGET%\examples\hello.sharp" -o "%WORK%\hello" > "%WORK%\compile.txt" 2>&1
"%DEST%\bin\sharp.exe" "%WORK%\hello" > "%WORK%\run.txt" 2>&1
findstr /c:"Hello from Sharp" "%WORK%\run.txt" >nul
if errorlevel 1 goto failed
if exist "%TARGET%\hone" call "%DEST%\bin\hone.cmd" --version > "%WORK%\hone.txt" 2>&1
if errorlevel 1 goto failed

echo.
findstr /c:"Hello from Sharp" "%WORK%\run.txt"
if exist "%TARGET%\hone" type "%WORK%\hone.txt"
echo.
echo Sharp %VERSION% is installed, and is the version in use.
if defined CUSTOM goto customdone
echo Open a NEW terminal (so it sees the new PATH), then from any folder:
:customdone
echo     sharpc myprogram.sharp -o myprogram
echo     sharp myprogram
echo To debug it:  sharpc myprogram.sharp -dbg -o myprogram   then   sdb myprogram
echo Another version of Sharp, beside this one:  hone sharp list,  hone sharp use ^<version^>
echo An example to start from: %TARGET%\examples\hello.sharp
rmdir /s /q "%WORK%"
if /i not "%QUIET%"=="/quiet" pause
exit /b 0

:failed
echo.
echo Sharp was copied to %DEST%, but the test program did not run. What it said:
type "%WORK%\compile.txt"
type "%WORK%\run.txt"
if exist "%WORK%\hone.txt" type "%WORK%\hone.txt"
echo (the full output is in %WORK%)
if /i not "%QUIET%"=="/quiet" pause
exit /b 1

:nocopy
echo The files could not be copied to %DEST%.
if /i not "%QUIET%"=="/quiet" pause
exit /b 1

:running_part
rem (the folder of this version could not be moved aside: something has a file of it open)
rmdir /s /q "%TARGET%.part"
:running
echo.
echo A Sharp program of version %VERSION% (or of the older install) is still running, so it cannot be replaced.
echo Close every Sharp program (and any window one opened), then run this installer again.
echo Nothing was changed.
if /i not "%QUIET%"=="/quiet" pause
exit /b 1

:broken
echo This script must stay inside the unzipped sharp-%VERSION% folder: it needs the
echo 'shared' folder next to the 'windows' folder (and VERSION.txt above them). Unzip the WHOLE archive first
echo (right-click the zip, "Extract All"), then run win-install.cmd from the windows folder.
if /i not "%QUIET%"=="/quiet" pause
exit /b 1

rem ------------------------------------------------------------------------------------------
rem :put <from> <to>   copy a starter; when <to> is the same file already, leave it alone; when it is a
rem program that is running (Windows will not overwrite it, but lets it be renamed), rename it away first
:put
if exist "%~2" fc /b "%~1" "%~2" >nul 2>&1 && exit /b 0
if exist "%~2.old" del /q "%~2.old" >nul 2>&1
if exist "%~2" move /y "%~2" "%~2.old" >nul 2>&1
copy /y "%~1" "%~2" >nul
if errorlevel 1 exit /b 1
if exist "%~2.old" del /q "%~2.old" >nul 2>&1
exit /b 0

rem ------------------------------------------------------------------------------------------
rem :migrate   the flat layout becomes versions\<old version>\ (the old version is the second word of the
rem first line of the VERSION.txt in the root; `old` when there is none)
:migrate
set "OLD=old"
set "OLDFIRST="
if exist "%DEST%\VERSION.txt" set /p OLDFIRST=<"%DEST%\VERSION.txt"
if defined OLDFIRST for /f "tokens=2" %%V in ("%OLDFIRST%") do set "OLD=%%V"
echo %OLD%| findstr /r /c:"^[0-9A-Za-z][0-9A-Za-z._+-]*$" >nul
if errorlevel 1 set "OLD=old"
set "OLDDIR=%VERSIONS%\%OLD%"
set "COUNT=1"
:migratefree
if not exist "%OLDDIR%" goto migratemove
set /a COUNT+=1
set "OLDDIR=%VERSIONS%\%OLD%-%COUNT%"
goto migratefree
:migratemove
echo The OLD layout of Sharp was found in %DEST%: moving it to %OLDDIR% (nothing is deleted) ...
mkdir "%OLDDIR%"
if exist "%DEST%\bin\sharp.exe" move "%DEST%\bin\sharp.exe" "%OLDDIR%\" >nul
if errorlevel 1 exit /b 1
if exist "%DEST%\bin\sdb.exe" move "%DEST%\bin\sdb.exe" "%OLDDIR%\" >nul
if exist "%DEST%\bin\sharpgui.dll" move "%DEST%\bin\sharpgui.dll" "%OLDDIR%\" >nul
for %%D in (compiler lib examples hone) do if exist "%DEST%\%%D" move "%DEST%\%%D" "%OLDDIR%\%%D" >nul
if exist "%DEST%\VERSION.txt" move "%DEST%\VERSION.txt" "%OLDDIR%\" >nul
exit /b 0
