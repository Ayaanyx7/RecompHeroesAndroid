@echo off
rem Configures the native build (clang-cl, Ninja, Release). Usage: configure.cmd [ppc_dir]
setlocal
call "%~dp0vsenv.cmd" || exit /b 3
set "ROOT=%~dp0.."
set "PPC=%~1"
if "%PPC%"=="" set "PPC=%ROOT%\ppc"
cmake -S "%ROOT%" -B "%ROOT%\build\main" -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
  -DSH_PPC_DIR="%PPC%" || exit /b 1
exit /b 0
