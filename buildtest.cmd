@echo off
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cd /d "%~dp0"
if not exist build-test (
    cmake -S . -B build-test -G "Ninja Multi-Config" -DBACKEND_DX9=ON -DBACKEND_DX10=ON -DBACKEND_DX11=ON -DBACKEND_DX12=ON -DBACKEND_OPENGL=ON -DBACKEND_VULKAN=ON -DBACKEND_GLFW=ON -DIMMEDIATE_GUI=ON
) || exit /b 1
cmake -S . -B build-test -DBACKEND_DX9=ON -DBACKEND_DX10=ON -DBACKEND_DX11=ON -DBACKEND_DX12=ON -DBACKEND_OPENGL=ON -DBACKEND_VULKAN=ON -DBACKEND_GLFW=ON -DIMMEDIATE_GUI=ON >nul || exit /b 1
"C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe" -C build-test -f build-Release.ninja %*
