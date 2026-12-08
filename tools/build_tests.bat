@echo off
rem Builds and runs the test suites only, never the plugin
call :main > "%~dp0build_tests.log" 2>&1
exit /b %errorlevel%

:main
call "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if %errorlevel% neq 0 goto :fail
set "VCPKG_ROOT=C:\Users\Maarten\vcpkg"
set "PATH=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja;%PATH%"
set "CMBIN=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
cd /d "%~dp0.."
echo === CONFIGURE START ===
"%CMBIN%\cmake.exe" --preset release -DFR_TESTS=ON
if %errorlevel% neq 0 goto :fail
echo === BUILD START ===
"%CMBIN%\cmake.exe" --build build/release --target FrSuites
if %errorlevel% neq 0 goto :fail
echo === TESTS START ===
"%CMBIN%\ctest.exe" --test-dir build/release --output-on-failure
if %errorlevel% neq 0 goto :fail
echo === ALL_DONE ===
exit /b 0

:fail
echo ***BUILD_FAILED*** errorlevel %errorlevel%
exit /b 1
