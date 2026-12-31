@echo off
REM ============================================================================
REM  buildweb.cmd - build the WebGL smoke test (WebglSmoke) for Emscripten/wasm.
REM
REM  Prerequisites:
REM    * emsdk installed at C:\Users\lofty\emsdk with the 'latest' SDK activated:
REM        git clone https://github.com/emscripten-core/emsdk.git C:\Users\lofty\emsdk
REM        cd C:\Users\lofty\emsdk
REM        emsdk install latest
REM        emsdk activate latest
REM    * A ninja binary (emsdk does not bundle one); we use the one shipped with
REM      Visual Studio. Edit NINJA below if your layout differs.
REM
REM  Output: build-web\web\WebglSmoke.html (+ .js / .wasm).
REM ============================================================================

setlocal
REM Clear any MSYS/Git-Bash markers so emsdk_env.bat emits Windows-style paths
REM even when this script is invoked from an MSYS shell.
set "MSYSTEM="
set "EMSDK_QUIET=1"
set "EMSDK_DIR=C:\Users\lofty\emsdk"
set "NINJA=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja\ninja.exe"

if not exist "%EMSDK_DIR%\emsdk_env.bat" (
    echo [buildweb] emsdk not found at %EMSDK_DIR%.
    echo [buildweb] See the header of this script for install instructions.
    exit /b 1
)
if not exist "%NINJA%" (
    echo [buildweb] ninja.exe not found at:
    echo [buildweb]   %NINJA%
    echo [buildweb] Edit the NINJA variable in this script.
    exit /b 1
)

call "%EMSDK_DIR%\emsdk_env.bat" >nul || exit /b 1
cd /d "%~dp0"

REM Only the WebGL backend is enabled; the other backends are Windows-only and
REM would fail to configure under Emscripten.
emcmake cmake -S . -B build-web -G Ninja ^
    -DBACKEND_WEBGL=ON ^
    -DBACKEND_DX9=OFF -DBACKEND_DX10=OFF -DBACKEND_DX11=OFF -DBACKEND_DX12=OFF ^
    -DBACKEND_OPENGL=OFF -DBACKEND_VULKAN=OFF -DBACKEND_METAL=OFF -DBACKEND_GLFW=OFF ^
    -DCMAKE_MAKE_PROGRAM="%NINJA%" || exit /b 1

cmake --build build-web --target WebglSmoke || exit /b 1

echo.
echo [buildweb] Built build-web\web\WebglSmoke.html
echo [buildweb] Serve the folder over HTTP and open it in a browser:
echo [buildweb]   python -m http.server 8080 --bind 127.0.0.1 --directory build-web\web
echo [buildweb]   chrome --headless=new --enable-unsafe-swiftshader http://127.0.0.1:8080/WebglSmoke.html
endlocal