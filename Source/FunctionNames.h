#pragma once
#include <vector>

// The Explorer functions the hook DLL replaces, in the order of TaskbarFunction.
inline std::vector<const wchar_t*> TaskbarFunctionNames()
{
    return {
        L"?_LoadSettings@CSecondaryTray@@AEAAJXZ",
        L"??0TaskbarSettings@implementation@Shell@UI@WindowsUdk@winrt@@QEAA@PEAUITrayComponentHost@@PEAUITaskListWndSite@@@Z",
        L"?Location@TaskbarSettings@implementation@Shell@UI@WindowsUdk@winrt@@QEAA?AW4TaskbarLocation@3456@XZ",
        L"?Alignment@TaskbarSettings@implementation@Shell@UI@WindowsUdk@winrt@@QEAA?AW4TaskbarAlignment@3456@XZ",
        L"?Size@TaskbarSettings@implementation@Shell@UI@WindowsUdk@winrt@@QEAA?AW4TaskbarSize@3456@XZ",
        L"?IconSizePreference@TaskbarSettings@implementation@Shell@UI@WindowsUdk@winrt@@QEAA?AW4TaskbarItemIconSizePreference@3456@XZ",
        L"?SearchMode@TaskbarSettings@implementation@Shell@UI@WindowsUdk@winrt@@QEAA?AW4TaskbarSearchMode@3456@XZ",
        L"?ShowTaskView@TaskbarSettings@implementation@Shell@UI@WindowsUdk@winrt@@QEAA_NXZ",
        L"?ShowBadges@TaskbarSettings@implementation@Shell@UI@WindowsUdk@winrt@@QEAA_NXZ",
        L"?ShowFlashing@TaskbarSettings@implementation@Shell@UI@WindowsUdk@winrt@@QEAA_NXZ",
        L"?ShowShareAnyWindow@TaskbarSettings@implementation@Shell@UI@WindowsUdk@winrt@@QEAA_NXZ",
    };
}

// The optional function for the right-click menu, in the order of ViewFunction.
inline std::vector<const wchar_t*> ViewFunctionNames()
{
    return {
        L"?ShowTaskbarSettingsContextMenu@ContextMenus@implementation@Taskbar@winrt@@YAXAEBUFrameworkElement@Xaml@UI@Windows@4@AEBUTaskbarSettings@Shell@7WindowsUdk@4@AEBUContextRequestedEventArgs@Input@6784@_K@Z",
    };
}
