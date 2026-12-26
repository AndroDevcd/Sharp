@echo off
rem sharpc: the Sharp compiler.
rem
rem     sharpc main.sharp -o app          compile          (then:  sharp app)
rem     sharpc --unoptimized ...          use the compiler that was built without the optimizer
rem                                       (the same compiler; for when the optimized one misbehaves)
rem     sharpc --debug ...                the debug compiler: also prints how the compile went, stage by
rem                                       stage, and has -Oreport, -Otrace, -ir, --bytecode, -timings ...
rem
rem EACH VERSION CARRIES ITS OWN COPY of this file (versions<v>starters; `hone sharp use` puts it in bin): it finds the version in use (the text of
rem <install folder>\current, or the environment variable SHARP_VERSION for one run) and starts that
rem version's compiler, which is a Sharp program: the VM runs it, and is told which standard library
rem sits beside it (-installed-stdlib; a -stdlib of your own on the line wins).
rem It says so BEFORE your arguments: after them, an option that had lost its value took it.
rem
rem The arguments go on as they were typed (%*): taking them apart one by one lost an empty
rem one ("") with everything after it, and broke on a quote inside one. So --unoptimized and
rem --debug are the FIRST word, as on Linux, and stay on the line - the compiler skips them.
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
set "KIND=sharpc-v"
if "%~1"=="--unoptimized" set "KIND=sharpc-unoptimized-v"
if "%~1"=="--debug" set "KIND=sharpc-debug-v"
set "COMPILER="
for %%F in ("%VDIR%\compiler\%KIND%*") do set "COMPILER=%%~fF"
if "%COMPILER%"=="" goto nocompiler
rem The memory the compiler may use: `sharpc.memory = 1gb` in <root>\options (`hone config set sharpc.memory 1gb`),
rem else `memory = ...` there, else 512 MB. A compile that needs more says so and how to give it more.
set "MEM="
if exist "%ROOT%\options" call :option MEM "sharpc\.memory"
if "%MEM%"=="" if exist "%ROOT%\options" call :option MEM "memory"
if "%MEM%"=="" set "MEM=512mb"
set "SHARP_ROOT=%ROOT%"
set "SHARP_TOOL_MEMORY=%MEM%"
"%VM%" -mem %MEM% "%COMPILER%" -installed-stdlib "%VDIR%\lib" %*
exit /b %ERRORLEVEL%

rem :option <variable> <key regex>: the last `key = value` line of <root>\options (a comment after the value is ignored)
:option
set "RAW="
for /f "usebackq tokens=2 delims==" %%V in (`findstr /r /c:"^[ ]*%~2[ ]*=" "%ROOT%\options"`) do set "RAW=%%V"
if defined RAW for /f "tokens=1 delims=# " %%W in ("%RAW%") do set "%~1=%%W"
exit /b 0

:noversion
echo sharpc: no Sharp version is selected: run  hone sharp use ^<version^> 1>&2
exit /b 1

:notinstalled
echo sharpc: version %VER% is not installed (there is no %VDIR%): run  hone sharp install %VER%  or  hone sharp use ^<another version^> 1>&2
exit /b 1

:nocompiler
echo sharpc: Sharp %VER% has no compiler of that kind in %VDIR%\compiler 1>&2
exit /b 1
