#pragma once
#include "WindowPreview.h"
#include <windows.h>

// Lets the user drag windows to a taskbar to put them away. A parked window is only minimized and has no taskbar button,
// so nothing is lost if the app closes. Owner gets ClickMessage with the parked window in WPARAM.
void UpdateShelf(bool Enabled, HWND Owner, UINT ClickMessage);

// Gives the parked windows their taskbar buttons back.
void StopShelf();

// Brings a parked window back to where it was. If it was dropped on another display, it opens there.
void RestoreParkedWindow(HWND Window);

// Finds the parked window at a point on a taskbar.
bool FindParkedWindow(POINT Point, PreviewItem& Item, RECT& Area);
