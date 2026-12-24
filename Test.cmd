@echo off
setlocal
rem Builds and runs the tests.
set "VsWhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%I in (`"%VsWhere%" -all -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VsPath=%%I"
if not defined VsPath (echo Visual C++ Build Tools were not found. & exit /b 1)
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
call "%VsPath%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1

cd /d "%~dp0"
if not exist Build\Objects\Tests mkdir Build\Objects\Tests
cl /nologo /MP /std:c++20 /Od /Zi /W4 /WX /EHsc /MT /DUNICODE /D_UNICODE /DNOMINMAX /D_WIN32_WINNT=0x0A00 /FoBuild\Objects\Tests\ /FdBuild\Objects\Tests\ /FeBuild\Tests.exe ^
  Tests\Tests.cpp Source\Actions.cpp Source\AutoHide.cpp Source\Backup.cpp Source\Edges.cpp Source\FolderIcon.cpp Source\FolderLinks.cpp Source\Light.cpp Source\MediaTime.cpp Source\SettingsStore.cpp Source\Shortcuts.cpp Source\SiteIcons.cpp Source\Sound.cpp Source\Symbols.cpp Source\SystemPanels.cpp Source\Tray.cpp Source\WindowsVersion.cpp ^
  /link /DEBUG:FULL /INCREMENTAL:NO user32.lib gdi32.lib shlwapi.lib windowscodecs.lib advapi32.lib shell32.lib ole32.lib dwmapi.lib uuid.lib winhttp.lib dbghelp.lib propsys.lib windowsapp.lib || exit /b 1
Build\Tests.exe
