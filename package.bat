@echo off
rem package.bat: a clean Release build, the test, then dist\CodLui-<version>.zip.
setlocal
cd /d %~dp0
for /f "tokens=3" %%v in ('findstr /b /c:"project(CodLui VERSION" CMakeLists.txt') do set VER=%%v
if "%VER%"=="" (echo no version in CMakeLists.txt & exit /b 1)
for /f "usebackq delims=" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -property installationPath`) do set VS=%%i
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>nul || exit /b 1
set CM="%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin\cmake.exe"
if exist build-package rmdir /s /q build-package
%CM% -S . -B build-package -G Ninja -DCMAKE_BUILD_TYPE=Release -DCODLUI_SYMBOLS=OFF -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl "-DCMAKE_MAKE_PROGRAM=%VS%\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe" >build-package.log 2>&1 || (type build-package.log & exit /b 1)
%CM% --build build-package >>build-package.log 2>&1 || (type build-package.log & exit /b 1)
build-package\apitest.exe || exit /b 1

set NAME=CodLui-%VER%
set OUT=dist\%NAME%
if exist %OUT% rmdir /s /q %OUT%
mkdir %OUT%\bin %OUT%\lib %OUT%\include %OUT%\src\core %OUT%\docs %OUT%\example %OUT%\third_party\lua %OUT%\third_party\freetype || exit /b 1
copy /y build-package\codlui.dll %OUT%\bin >nul || exit /b 1
copy /y build-package\codlui.lib %OUT%\lib >nul || exit /b 1
copy /y build-package\codlui_static.lib %OUT%\lib >nul || exit /b 1
copy /y include\*.* %OUT%\include >nul || exit /b 1
copy /y src\core\*.h %OUT%\src\core >nul || exit /b 1
copy /y docs\*.md %OUT%\docs >nul || exit /b 1
copy /y tests\example.cpp %OUT%\example >nul || exit /b 1
copy /y third_party\lua\COPYRIGHT %OUT%\third_party\lua >nul || exit /b 1
copy /y third_party\freetype\FTL.TXT %OUT%\third_party\freetype >nul || exit /b 1
for %%f in (README.md LICENSE THIRD_PARTY.md) do copy /y %%f %OUT% >nul || exit /b 1

findstr /s /m /i /c:"\Users\%USERNAME%" %OUT%\*.* && (echo a file above holds a folder of this machine & exit /b 1)
pushd dist
if exist %NAME%.zip del %NAME%.zip
%CM% -E tar cf %NAME%.zip --format=zip %NAME% || exit /b 1
popd
echo dist\%NAME%.zip
