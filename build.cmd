@echo off
rem Helper: run cmake/ninja inside the MSVC x64 dev environment.
rem Extra arguments are passed to ninja (e.g. build.cmd demo).
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
set NINJA=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe
if not exist build\CMakeCache.txt (
    cmake -S . -B build -G "Ninja Multi-Config" -DCMAKE_CONFIGURATION_TYPES="Debug;Release" || exit /b 1
)
cmake -S . -B build >nul || exit /b 1
"%NINJA%" -C build -f build-Release.ninja %*