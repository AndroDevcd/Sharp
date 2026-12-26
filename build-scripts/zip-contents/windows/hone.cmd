@echo off
rem hone: the package manager of Sharp.
rem
rem     hone install github.com/owner/repo          add a package to the project and download it
rem     hone help                                   everything it does
rem
rem hone is itself a Sharp program: this starts the VM on it. EACH VERSION CARRIES ITS OWN COPY of this file (versions<v>starters; `hone sharp use` puts it in bin):
rem it finds the version in use (the text of <install folder>\current, or SHARP_VERSION for one run) and
rem runs that version's hone, <install folder>\versions\<version>\hone\hone-v<its own version number>.
rem It tells hone where it is:
rem     SHARP_ROOT   the install folder (bin, versions, current, packages)
rem     HONE_HOME    the folder of the version in use (its VERSION.txt says which Sharp this is)
goto start

rem WHERE AN OLDER hone.cmd COMES BACK TO. `hone sharp update` puts this file over the hone.cmd that is running it, and Windows
rem goes on in the NEW file at the place it had reached in the old one (a count of bytes). The lines of colons below lie over
rem those places for every hone.cmd released so far: a line of colons does nothing wherever it is entered, and the `exit /b`
rem after them ends the run with the result hone gave (the number is written out: a bare `exit /b` gives 0 to `cmd /c hone`). KEEP THEM WHERE THEY ARE: what is above them must stay under 1600 bytes,
rem and they must reach past byte 1900. (This file's own last line never comes back to the file: see there.)
::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::
::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::
::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::
::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::::
exit /b %ERRORLEVEL%

:start
setlocal
set "BIN=%~dp0"
for %%I in ("%BIN%..") do set "ROOT=%%~fI"
if not "%SHARP_INSTALL_ROOT%"=="" set "ROOT=%SHARP_INSTALL_ROOT%"
set "VER=%SHARP_VERSION%"
if "%VER%"=="" if exist "%ROOT%\current" set /p VER=<"%ROOT%\current"
if "%VER%"=="" goto noversion
set "VDIR=%ROOT%\versions\%VER%"
rem the VM of that version: sharp-vm.exe (a version from before the VM had two programs: sharp.exe)
set "VM=%VDIR%\sharp-vm.exe"
if not exist "%VM%" set "VM=%VDIR%\sharp.exe"
if not exist "%VM%" goto notinstalled
set "HONE="
for %%F in ("%VDIR%\hone\hone-v*") do set "HONE=%%~fF"
if "%HONE%"=="" goto nohone
rem The memory hone may use: `hone.memory = 1gb` in <root>\options (`hone config set hone.memory 1gb`), else `memory = ...`
rem there, else 512 MB.
set "MEM="
if exist "%ROOT%\options" call :option MEM "hone\.memory"
if "%MEM%"=="" if exist "%ROOT%\options" call :option MEM "memory"
if "%MEM%"=="" set "MEM=512mb"
set "SHARP_ROOT=%ROOT%"
set "HONE_HOME=%VDIR%"
set "SHARP_TOOL_MEMORY=%MEM%"
rem (one line, read whole before hone runs: when hone has put another hone.cmd in this one's place, nothing more is read from it.
rem `call` with the doubled percent signs reads hone's result AFTER it ran; a bare `exit /b` gives 0 to whoever ran `cmd /c hone`)
"%VM%" -mem %MEM% "%HONE%" %* & call exit /b %%ERRORLEVEL%%

rem :option <variable> <key regex>: the last `key = value` line of <root>\options (a comment after the value is ignored)
:option
set "RAW="
for /f "usebackq tokens=2 delims==" %%V in (`findstr /r /c:"^[ ]*%~2[ ]*=" "%ROOT%\options"`) do set "RAW=%%V"
if defined RAW for /f "tokens=1 delims=# " %%W in ("%RAW%") do set "%~1=%%W"
exit /b 0

:noversion
echo hone: no Sharp version is selected: run  hone sharp use ^<version^> 1>&2
exit /b 1

:notinstalled
echo hone: version %VER% is not installed (there is no %VDIR%) 1>&2
exit /b 1

:nohone
echo hone: the program is not installed: there is no hone-v* in %VDIR%\hone 1>&2
exit /b 1
