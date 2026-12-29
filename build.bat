@echo off
setlocal
cd /d "%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (echo Visual Studio C++ tools not found. & pause & exit /b 1)
if not exist gen\funcs.h (echo The translated game code is missing: run  python tools\setup_game.py "path\to\your\Anthology.iso"  first. & pause & exit /b 1)
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
set "CLANGCL=%VSDIR%\VC\Tools\Llvm\x64\bin\clang-cl.exe"
if not exist "%CLANGCL%" (echo clang-cl not found - add "C++ Clang Compiler for Windows" in the Visual Studio Installer. & pause & exit /b 1)
if exist build if not exist build\build.ninja rmdir /s /q build
rem the project folder was moved or renamed: CMake's cache still points at the old place, start the build fresh
if exist build\CMakeCache.txt findstr /I /C:"CMAKE_HOME_DIRECTORY:INTERNAL=%CD:\=/%" build\CMakeCache.txt >nul || rmdir /s /q build
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_C_COMPILER=%CLANGCL%" "-DCMAKE_CXX_COMPILER=%CLANGCL%"
if errorlevel 1 (pause & exit /b 1)
cmake --build build
if errorlevel 1 (pause & exit /b 1)
copy /y build\sfa2g.exe . >nul
echo.
echo Build finished: sfa2g.exe
pause
