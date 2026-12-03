@echo off
rem Installs the vcpkg dependencies (vcpkg.json) into build\vcpkg_installed.
call "%~dp0build_env.cmd"
"%VCPKG_ROOT%\vcpkg.exe" install --triplet x64-windows --x-install-root="%~dp0build\vcpkg_installed" --x-manifest-root="%~dp0."
