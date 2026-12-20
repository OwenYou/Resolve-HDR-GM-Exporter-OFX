@echo off
setlocal EnableExtensions

:: Ensure UTF-8 console code page and English MSVC diagnostics (when installed)
:: so Ninja's /showIncludes dependency tracking matches cl.exe output reliably.
chcp 65001 >nul 2>&1
set "VSLANG=1033"

set "SCRIPT_DIR=%~dp0"
for %%I in ("%SCRIPT_DIR%..") do set "ROOT=%%~fI"

set "VCVARS=C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VCVARS%" (
    set "VCVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
)
if not exist "%VCVARS%" (
    echo ERROR: vcvars64.bat not found. Run from a Visual Studio x64 Native Tools Command Prompt.
    exit /b 1
)

call "%VCVARS%" >nul 2>&1
if errorlevel 1 (
    echo ERROR: Failed to initialize MSVC x64 environment.
    exit /b 1
)

set "CMAKE_BIN=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\CMake\bin"
if exist "%CMAKE_BIN%\cmake.exe" set "PATH=%CMAKE_BIN%;%PATH%"
set "NINJA_BIN=C:\Program Files\Microsoft Visual Studio\18\Community\Common7\IDE\CommonExtensions\Microsoft\CMake\Ninja"
if exist "%NINJA_BIN%\ninja.exe" set "PATH=%NINJA_BIN%;%PATH%"

set "JPEG_ARG="
set "CLEAN_FLAG="
for %%A in (%*) do (
    if /I "%%~A"=="--clean" (
        set "CLEAN_FLAG=--clean-first"
    ) else (
        set "JPEG_ARG=-DJPEG_ROOT=%%~A"
    )
)

set "BUILD_DIR=%ROOT%\build-win64"

echo === Configuring HDRGainMapExporter OFX (Windows x64 Release) ===
cmake -G Ninja ^
      -DCMAKE_BUILD_TYPE=Release ^
      -DCMAKE_POLICY_DEFAULT_CMP0141=NEW ^
      -DCMAKE_MSVC_DEBUG_INFORMATION_FORMAT=Embedded ^
      %JPEG_ARG% ^
      -S "%ROOT%" ^
      -B "%BUILD_DIR%"
if errorlevel 1 exit /b 1

echo === Building ===
cmake --build "%BUILD_DIR%" --config Release %CLEAN_FLAG%
if errorlevel 1 exit /b 1

echo === Running C++ self-tests ===
"%BUILD_DIR%\test_pipeline.exe"
if errorlevel 1 exit /b 1

echo === Build complete ===
echo Bundles (can be installed individually or side-by-side):
echo   English: %BUILD_DIR%\HDRGainMapExporter.ofx.bundle
echo   Chinese: %BUILD_DIR%\HDRGainMapExporter_ZH.ofx.bundle
echo To install for DaVinci Resolve, copy either or both .ofx.bundle folders to:
echo   C:\Program Files\Common Files\OFX\Plugins\
