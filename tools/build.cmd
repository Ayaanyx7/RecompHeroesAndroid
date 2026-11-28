@echo off
rem Builds targets in build\main. Usage: build.cmd [target...]
setlocal
call "%~dp0vsenv.cmd" || exit /b 3
set "ROOT=%~dp0.."
cmake --build "%ROOT%\build\main" --target %* || exit /b 1
exit /b 0
