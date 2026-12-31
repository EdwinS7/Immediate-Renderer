@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
set NINJA="C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"
cmake -S "%~dp0." -B "%~dp0build" -G "Ninja Multi-Config" -DCMAKE_MAKE_PROGRAM=%NINJA% -DBACKEND_DX11=ON -DBACKEND_DX9=OFF -DBACKEND_DX12=OFF -DBACKEND_OPENGL=OFF -DBACKEND_VULKAN=OFF
if errorlevel 1 exit /b 1
cmake --build "%~dp0build" --config Release
if errorlevel 1 exit /b 1
cmake --build "%~dp0build" --config Debug
