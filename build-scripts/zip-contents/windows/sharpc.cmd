@echo off
rem sharpc: the Sharp compiler.
rem
rem     sharpc main.sharp -o app          compile          (then:  sharp app)
rem     sharpc --unoptimized ...          use the compiler that was built without the optimizer
rem                                       (the same compiler; for when the optimized one misbehaves)
rem     sharpc --debug ...                the debug compiler: also prints how the compile went, stage by
rem                                       stage, and has -Oreport, -Otrace, -ir, -listing, -timings ...
rem
rem The compiler is itself a Sharp program: this starts the VM on it, and says which standard
rem library was installed beside it (-installed-stdlib; a -stdlib of your own on the line wins).
rem It says so BEFORE your arguments: after them, an option that had lost its value took it.
rem
rem The arguments go on as they were typed (%*): taking them apart one by one lost an empty
rem one ("") with everything after it, and broke on a quote inside one. So --unoptimized and
rem --debug are the FIRST word, as on Linux, and stay on the line - the compiler skips them.
setlocal
set "BIN=%~dp0"
for %%I in ("%BIN%..") do set "ROOT=%%~fI"
set "COMPILER=%ROOT%\compiler\sharpc-v@VERSION@"
if "%~1"=="--unoptimized" set "COMPILER=%ROOT%\compiler\sharpc-unoptimized-v@VERSION@"
if "%~1"=="--debug" set "COMPILER=%ROOT%\compiler\sharpc-debug-v@VERSION@"
"%BIN%sharp.exe" "%COMPILER%" -installed-stdlib "%ROOT%\lib" %*
exit /b %ERRORLEVEL%
