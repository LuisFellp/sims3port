@echo off
rem Configure + build (Release by default; pass Debug as %1). Output: build\<config>\sims3port.exe
setlocal
call "%~dp0build_env.cmd"
set CFG=%1
if "%CFG%"=="" set CFG=RelWithDebInfo
cmake -S "%~dp0." -B "%~dp0build\%CFG%" -G Ninja -DCMAKE_BUILD_TYPE=%CFG% ^
  -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%\scripts\buildsystems\vcpkg.cmake" ^
  -DVCPKG_INSTALLED_DIR="%~dp0build\vcpkg_installed" -DVCPKG_TARGET_TRIPLET=x64-windows || exit /b 1
cmake --build "%~dp0build\%CFG%" || exit /b 1
