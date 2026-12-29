@echo off
rem build.bat [Release|Debug] [target]: codlui.dll, codlui.lib, codlui_static.lib and the tests into build\ (Debug: build-debug\).
setlocal
set CONFIG=%~1
if "%CONFIG%"=="" set CONFIG=Release
set OUT=build
if /i "%CONFIG%"=="Debug" set OUT=build-debug
set TARGET=%~2
if "%TARGET%"=="" set TARGET=all
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -property installationPath`) do set VS=%%i
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
cd /d %~dp0
set CM="%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
%CM% -S . -B %OUT% -G Ninja -DCMAKE_BUILD_TYPE=%CONFIG% -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl "-DCMAKE_MAKE_PROGRAM=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe" >%OUT%.log 2>&1 || (type %OUT%.log & exit /b 1)
%CM% --build %OUT% --target %TARGET%
