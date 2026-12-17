@echo off
rem One-command build for FingerKeys. Uses Visual Studio 2022's bundled CMake + Ninja.
setlocal
set "ROOT=%~dp0"
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo ERROR: vswhere.exe not found. Install Visual Studio 2022 with the C++ desktop workload.
  exit /b 1
)
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR (
  echo ERROR: no Visual Studio install with MSVC x64 tools found.
  exit /b 1
)
rem vcvars64 prints a harmless "vswhere.exe is not recognized" line; hide its output.
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1
where cl >nul 2>&1 || (echo ERROR: vcvars64.bat did not set up MSVC. & exit /b 1)

set "CONFIG=Release"
if /i "%~1"=="debug" set "CONFIG=Debug"

cmake -S "%ROOT%." -B "%ROOT%build\%CONFIG%" -G Ninja -DCMAKE_BUILD_TYPE=%CONFIG% || exit /b 1
cmake --build "%ROOT%build\%CONFIG%" || exit /b 1

if exist "%ROOT%build\%CONFIG%\fk_tests.exe" (
  "%ROOT%build\%CONFIG%\fk_tests.exe" || exit /b 1
)
echo.
echo Build OK: %ROOT%build\%CONFIG%
