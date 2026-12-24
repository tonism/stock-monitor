@echo off
setlocal
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" (
  echo Visual Studio Installer vswhere.exe was not found.
  exit /b 1
)
set "VS="
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS (
  echo MSVC x64 build tools were not found.
  exit /b 1
)
call "%VS%\VC\Auxiliary\Build\vcvars64.bat"
if errorlevel 1 exit /b 1

cmake -S "%~dp0." -B "%~dp0build" -A x64 -DBUILD_TESTING=ON
if errorlevel 1 exit /b 1
cmake --build "%~dp0build" --config Release
if errorlevel 1 exit /b 1
ctest --test-dir "%~dp0build" -C Release --output-on-failure --no-tests=error
if errorlevel 1 exit /b 1

echo Built "%~dp0build\stock-monitor.exe"
endlocal
