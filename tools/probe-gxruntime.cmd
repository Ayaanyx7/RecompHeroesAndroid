@echo off
rem Probe: configure + build GXRuntime with the Aurora backend on Windows/MSVC.
setlocal
set "ROOT=%~dp0.."
call "%~dp0vsenv.cmd" || exit /b 1
cmake -S "%ROOT%\lib\GXRuntime" -B "%ROOT%\build\gxruntime-probe" -G Ninja ^
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl ^
  -DBUILD_TESTING=OFF ^
  -DAURORA_DAWN_PROVIDER=package -DAURORA_NOD_PROVIDER=package ^
  -DAURORA_SDL3_PROVIDER=vendor -DFETCHCONTENT_SOURCE_DIR_SDL="%ROOT%\lib\SDL" || exit /b 1
cmake --build "%ROOT%\build\gxruntime-probe" -- -k 0 || exit /b 1
echo PROBE OK
