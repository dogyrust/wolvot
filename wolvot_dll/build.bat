@echo off
REM ============================================================
REM build.bat — Build Wolvot DLL
REM 
REM Requirements:
REM   - Visual Studio 2019+ with C++ workload
REM   - CMake 3.16+
REM
REM Run from "x64 Native Tools Command Prompt for VS"
REM or from Developer PowerShell for VS
REM ============================================================

echo === Building Wolvot DLL ===

if not exist build mkdir build
cd build

cmake .. -G "Visual Studio 17 2022" -A x64
if %ERRORLEVEL% neq 0 (
    echo CMake configure failed. Trying VS 2019...
    cmake .. -G "Visual Studio 16 2019" -A x64
)

cmake --build . --config Release
if %ERRORLEVEL% neq 0 (
    echo Build FAILED
    pause
    exit /b 1
)

echo.
echo === Build Successful ===
if exist bin\Release\wolvot.dll (
    echo Output: bin\Release\wolvot.dll
    for %%A in (bin\Release\wolvot.dll) do echo Size: %%~zA bytes
) else if exist Release\wolvot.dll (
    echo Output: Release\wolvot.dll
) else (
    dir /s /b wolvot.dll 2>nul
)

echo.
echo Remember to place wolvot_weights.bin next to the DLL!
pause
