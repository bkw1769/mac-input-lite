@echo off
rem Builds gesturebtn.exe with Visual Studio (Build Tools) C++.
setlocal
cd /d "%~dp0"
where cl >nul 2>nul
if not errorlevel 1 goto build
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto novs
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS goto novs
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
:build
cl /nologo /O1 /utf-8 /EHsc /W3 /DUNICODE /D_UNICODE gesturebtn.cpp /Fe:gesturebtn.exe /link /SUBSYSTEM:WINDOWS || exit /b 1
del gesturebtn.obj 2>nul
echo Built: %~dp0gesturebtn.exe
exit /b 0
:novs
echo Visual Studio Build Tools (Desktop development with C++) not found.
echo Install: winget install Microsoft.VisualStudio.2022.BuildTools --override "--quiet --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended"
echo Or download gesturebtn.exe from the GitHub release "windows-latest" into this folder.
exit /b 1
