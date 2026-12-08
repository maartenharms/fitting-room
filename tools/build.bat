@echo off
rem Builds the plugin and runs every test suite. The DLL only ever lands in build\deploy, and tools\redeploy.ps1
rem is what puts it in the game. FR_BODY_STUDIO is passed every time, as a cached option would otherwise keep
rem whatever an earlier configure set
call :main > "%~dp0build.log" 2>&1
exit /b %errorlevel%

:main
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if %errorlevel% neq 0 goto :fail
set "VCPKG_ROOT=C:\Users\Maarten\vcpkg"
set "PATH=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "CMBIN=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
cd /d "%~dp0.."
echo === CONFIGURE START ===
"%CMBIN%\cmake.exe" --preset release -DOUTPUT_FOLDER="%~dp0..\build\deploy" -DFR_BODY_STUDIO=ON -DFR_TESTS=ON
if %errorlevel% neq 0 goto :fail
echo === BUILD START ===
"%CMBIN%\cmake.exe" --build build/release
if %errorlevel% neq 0 goto :fail
echo === TESTS START ===
"%CMBIN%\ctest.exe" --test-dir build/release --output-on-failure
if %errorlevel% neq 0 goto :fail
echo === ALL_DONE ===
exit /b 0

:fail
echo ***BUILD_FAILED*** errorlevel %errorlevel%
exit /b 1
