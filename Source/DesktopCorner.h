#pragma once
#include <windows.h>

// Adds or removes the show desktop corner at the end of a secondary taskbar.
// Call it on the thread of the taskbar.
void UpdateDesktopCorner(HWND Taskbar, bool Enabled);
