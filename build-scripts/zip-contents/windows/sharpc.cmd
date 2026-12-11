@echo off
rem sharpc: the Sharp compiler.
rem
rem     sharpc main.sharp -o app          compile          (then:  sharp app)
rem     sharpc --unoptimized ...          use the compiler that was built without the optimizer
rem                                       (the same compiler; for when the optimized one misbehaves)
rem     sharpc --debug ...                the debug compiler: also prints how the compile went, stage by
rem                                       stage, and has -Oreport, -Otrace, -ir, -listing, -timings ...
rem
rem THIS FILE NEVER CHANGES BETWEEN VERSIONS of Sharp: it finds the version in use (the text of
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
if not exist "%VDIR%\sharp.exe" goto notinstalled
set "KIND=sharpc-v"
if "%~1"=="--unoptimized" set "KIND=sharpc-unoptimized-v"
if "%~1"=="--debug" set "KIND=sharpc-debug-v"
set "COMPILER="
for %%F in ("%VDIR%\compiler\%KIND%*") do set "COMPILER=%%~fF"
if "%COMPILER%"=="" goto nocompiler
set "SHARP_ROOT=%ROOT%"
"%VDIR%\sharp.exe" "%COMPILER%" -installed-stdlib "%VDIR%\lib" %*
exit /b %ERRORLEVEL%

:noversion
echo sharpc: no Sharp version is selected: run  hone sharp use ^<version^> 1>&2
exit /b 1

:notinstalled
echo sharpc: version %VER% is not installed (there is no %VDIR%): run  hone sharp install %VER%  or  hone sharp use ^<another version^> 1>&2
exit /b 1

:nocompiler
echo sharpc: Sharp %VER% has no compiler of that kind in %VDIR%\compiler 1>&2
exit /b 1
