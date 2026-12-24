#pragma once
#include "FolderWindow.h"

// Finds where a tall panel of Windows goes, at the corner with the clock.
RECT PlacePanelAtCorner(SIZE Size, const RECT& Monitor, const RECT& Taskbar, DWORD Edge);

// Opens the quick settings of Windows beside another taskbar, or closes them there.
void ToggleQuickSettings(const FolderPlace& Place);

// Closes the quick settings when the user goes on to something else on a taskbar. Windows does that only for its own buttons.
void CloseQuickSettings();

// Opens the hidden icons of Windows beside another taskbar, or closes them there.
void ToggleHiddenIcons(const FolderPlace& Place);
