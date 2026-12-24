#pragma once
#include "Shared.h"

// Adds a position submenu to the right-click menu of the taskbars.
// Needs an initialized MinHook. Returns true when the menu is active.
bool InstallTaskbarMenu(const ModuleOffsets& Offsets, bool (*ReadEdge)(HMONITOR Monitor, DWORD& Edge));
