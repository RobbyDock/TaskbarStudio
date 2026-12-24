@echo off
setlocal
rem Builds the app and its installer into the Build folder.
set "VsWhere=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
for /f "usebackq delims=" %%I in (`"%VsWhere%" -all -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VsPath=%%I"
if not defined VsPath (echo Visual C++ Build Tools were not found. & exit /b 1)
set "PATH=%PATH%;%ProgramFiles(x86)%\Microsoft Visual Studio\Installer"
call "%VsPath%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1

cd /d "%~dp0"
if not exist Build\Objects\MinHook mkdir Build\Objects\MinHook
set "Flags=/nologo /MP /std:c++20 /O2 /W4 /WX /EHsc /MT /guard:cf /DUNICODE /D_UNICODE /DNOMINMAX /D_WIN32_WINNT=0x0A00 /IThirdParty\MinHook\include"
set "LinkFlags=/link /guard:cf /DYNAMICBASE /NXCOMPAT"

cl /nologo /c /O2 /MT /guard:cf /IThirdParty\MinHook\include /FoBuild\Objects\MinHook\ ^
  ThirdParty\MinHook\src\buffer.c ThirdParty\MinHook\src\hook.c ThirdParty\MinHook\src\trampoline.c ThirdParty\MinHook\src\hde\hde64.c || exit /b 1

cl %Flags% /LD /FoBuild\Objects\ /FeBuild\TaskbarStudioHook.dll Source\Hook.cpp Source\TaskbarMenu.cpp Source\DesktopCorner.cpp Source\Edges.cpp ^
  Build\Objects\MinHook\buffer.obj Build\Objects\MinHook\hook.obj Build\Objects\MinHook\trampoline.obj Build\Objects\MinHook\hde64.obj ^
  %LinkFlags% user32.lib gdi32.lib comctl32.lib advapi32.lib shell32.lib ole32.lib uuid.lib windowsapp.lib || exit /b 1

cl %Flags% /LD /FoBuild\Objects\ /FeBuild\TaskbarStudioLoader.dll Source\Loader.cpp ^
  %LinkFlags% /DEF:Source\Loader.def user32.lib ole32.lib || exit /b 1

cl %Flags% /LD /FoBuild\Objects\ /FeBuild\TaskbarStudioStart.dll Source\StartHook.cpp Source\PanelHook.cpp Source\Edges.cpp ^
  Build\Objects\MinHook\buffer.obj Build\Objects\MinHook\hook.obj Build\Objects\MinHook\trampoline.obj Build\Objects\MinHook\hde64.obj ^
  %LinkFlags% user32.lib advapi32.lib ole32.lib dwmapi.lib windowsapp.lib || exit /b 1

rc /nologo /foBuild\Objects\AppResources.res Source\App.rc || exit /b 1
cl %Flags% /FoBuild\Objects\ /FeBuild\TaskbarStudio.exe Source\App.cpp Source\Actions.cpp Source\AutoHide.cpp Source\Backup.cpp Source\DropTarget.cpp Source\Edges.cpp Source\ExplorerLink.cpp Source\Flyout.cpp Source\FolderApps.cpp Source\FolderIcon.cpp Source\FolderLinks.cpp Source\FolderWindow.cpp Source\Light.cpp Source\Media.cpp Source\MediaCard.cpp Source\MediaTime.cpp Source\Overlay.cpp Source\PanelLink.cpp Source\SettingsStore.cpp Source\SettingsWindow.cpp Source\Shelf.cpp Source\Shortcuts.cpp Source\SiteIcons.cpp Source\Slide.cpp Source\Sound.cpp Source\StartMenuLink.cpp Source\StepIcon.cpp Source\Symbols.cpp Source\SystemPanels.cpp Source\TaskbarDrag.cpp Source\Tray.cpp Source\VolumeMeter.cpp Source\WindowPreview.cpp Source\WindowsVersion.cpp Build\Objects\AppResources.res ^
  %LinkFlags% /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTINPUT:Source\App.manifest user32.lib gdi32.lib shell32.lib advapi32.lib ole32.lib oleaut32.lib winhttp.lib dbghelp.lib dwmapi.lib shcore.lib winmm.lib iphlpapi.lib propsys.lib shlwapi.lib windowscodecs.lib d2d1.lib dwrite.lib windowsapp.lib || exit /b 1

rem The installer holds the files above, so it comes last.
rc /nologo /foBuild\Objects\SetupResources.res Source\Setup.rc || exit /b 1
cl %Flags% /FoBuild\Objects\ /FeBuild\TaskbarStudioSetup.exe Source\Setup.cpp Build\Objects\SetupResources.res ^
  %LinkFlags% /SUBSYSTEM:WINDOWS /MANIFEST:EMBED /MANIFESTUAC:NO /MANIFESTINPUT:Source\Setup.manifest user32.lib shell32.lib advapi32.lib ole32.lib shlwapi.lib rstrtmgr.lib || exit /b 1

echo Build complete.
