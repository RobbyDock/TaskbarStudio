#pragma once
#include <windows.h>
#include <vector>

// Actions for the right-click menu and the mouse gestures. The numbers are stored in Settings.ini.
enum Action
{
    ActionNone, ActionDesktop, ActionTaskView, ActionTaskManager, ActionScreenshot, ActionTheme, ActionLockPc,
    ActionGather, ActionOuterEdges, ActionAllBottom, ActionNextEdge, ActionAutoHide, ActionStrip, ActionLight, ActionFocus, ActionLockLayout,
    ActionKeepAwake, ActionMute, ActionMuteMicrophone, ActionClipboard, ActionEmoji, ActionQuickSettings, ActionScreensOff, ActionClearDisplay, ActionSwapDisplays, ActionOnTop,
    ActionHiddenFiles, ActionExtensions, ActionDesktopIcons, ActionDownloads, ActionRecycleBin, ActionRestartExplorer, ActionCount
};

struct ActionInfo
{
    const wchar_t* Glyph;
    const wchar_t* Name;
    const wchar_t* Description;
    // Shows a check mark in the menu.
    bool Toggle;
};

const ActionInfo& GetActionInfo(int Id);

struct ActionGroup
{
    const wchar_t* Name;
    const wchar_t* Description;
    const wchar_t* Glyph;
    std::vector<int> Actions;
};

// Lists the actions for the right-click menu, in the order in which they show there.
const std::vector<ActionGroup>& GetActionGroups();

// Whether something of Windows is on, such as hidden files. Other actions are always off.
bool IsWindowsActionOn(int Id);

// Runs an action of Windows. Returns false for the actions that the app handles.
bool RunWindowsAction(int Id, HMONITOR Monitor);

// Presses these keys together.
void PressKeys(const std::vector<WORD>& Keys);

void SwitchDesktop(int Steps);

// Finds the same relative place on another display.
RECT MoveToDisplay(const RECT& Window, const RECT& From, const RECT& To);

// Puts every taskbar on the edge that is farthest from the center of the desktop.
std::vector<DWORD> GetOuterEdges(const std::vector<RECT>& Monitors);
