@echo off
rem Builds Dawn (WebGPU) for Windows with three swapchain buffers in every present mode
rem (tools\dawn\dawn-3-buffers.patch) and a lost Vulkan surface reported as Lost instead of losing the
rem device (tools\dawn\dawn-surface-lost.patch) into res\dawn\win\webgpu_dawn.dll, which
rem tools\package.ps1 ships instead of the prebuilt one. Same source and settings as the prebuilt: DAWN_REF is AURORA_DAWN_REF
rem (lib\GXRuntime\graphics\aurora\CMakeLists.txt), tools\dawn\ci.cmake the release workflow's settings.
rem Usage: tools\build_dawn.cmd [work folder]. Short path (C:\dw by default): DXC's sources go past
rem the Windows path length limit in a long one.
setlocal
set "DAWN_REF=266c1cf8de969a364afa4fa49311631fc99a881e"
set "W=%~1"
if "%W%"=="" set "W=C:\dw"
set "REPO=%~dp0.."
call "%~dp0vsenv.cmd" || exit /b 3
if not exist "%W%\src\.git" (
  git init -q "%W%\src" || exit /b 1
  git -C "%W%\src" remote add origin https://github.com/encounter/dawn.git || exit /b 1
)
git -C "%W%\src" fetch -q --depth 1 origin %DAWN_REF% || exit /b 1
git -C "%W%\src" checkout -q -f FETCH_HEAD || exit /b 1
git -C "%W%\src" apply "%REPO%\tools\dawn\dawn-3-buffers.patch" || exit /b 1
git -C "%W%\src" apply "%REPO%\tools\dawn\dawn-surface-lost.patch" || exit /b 1
cmake -S "%W%\src" -B "%W%\build" -G Ninja -C "%REPO%\tools\dawn\ci.cmake" -DCMAKE_BUILD_TYPE=Release || exit /b 1
cmake --build "%W%\build" --target webgpu_dawn || exit /b 1
if not exist "%REPO%\res\dawn\win" mkdir "%REPO%\res\dawn\win"
copy /y "%W%\build\webgpu_dawn.dll" "%REPO%\res\dawn\win\" >nul || exit /b 1
copy /y "%W%\src\LICENSE" "%REPO%\res\dawn\LICENSE" >nul || exit /b 1
echo res\dawn\win\webgpu_dawn.dll
exit /b 0
