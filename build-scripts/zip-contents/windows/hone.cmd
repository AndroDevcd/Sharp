@echo off
rem hone: the package manager of Sharp.
rem
rem     hone install github.com/owner/repo          add a package to the project and download it
rem     hone help                                   everything it does
rem
rem hone is itself a Sharp program: this starts the VM on it. THIS FILE NEVER CHANGES BETWEEN VERSIONS:
rem it finds the version in use (the text of <install folder>\current, or SHARP_VERSION for one run) and
rem runs that version's hone, <install folder>\versions\<version>\hone\hone-v<its own version number>.
rem It tells hone where it is:
rem     SHARP_ROOT   the install folder (bin, versions, current, packages)
rem     HONE_HOME    the folder of the version in use (its VERSION.txt says which Sharp this is)
setlocal
set "BIN=%~dp0"
for %%I in ("%BIN%..") do set "ROOT=%%~fI"
if not "%SHARP_INSTALL_ROOT%"=="" set "ROOT=%SHARP_INSTALL_ROOT%"
set "VER=%SHARP_VERSION%"
if "%VER%"=="" if exist "%ROOT%\current" set /p VER=<"%ROOT%\current"
if "%VER%"=="" goto noversion
set "VDIR=%ROOT%\versions\%VER%"
if not exist "%VDIR%\sharp.exe" goto notinstalled
set "HONE="
for %%F in ("%VDIR%\hone\hone-v*") do set "HONE=%%~fF"
if "%HONE%"=="" goto nohone
set "SHARP_ROOT=%ROOT%"
set "HONE_HOME=%VDIR%"
"%VDIR%\sharp.exe" "%HONE%" %*
exit /b %ERRORLEVEL%

:noversion
echo hone: no Sharp version is selected: run  hone sharp use ^<version^> 1>&2
exit /b 1

:notinstalled
echo hone: version %VER% is not installed (there is no %VDIR%) 1>&2
exit /b 1

:nohone
echo hone: the program is not installed: there is no hone-v* in %VDIR%\hone 1>&2
exit /b 1
