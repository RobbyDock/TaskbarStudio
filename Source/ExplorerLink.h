#pragma once
#include "Shared.h"
#include <string>

struct TaskbarModules
{
    std::wstring Taskbar;
    std::wstring View;
};

// Finds the taskbar files, also when Explorer is not running yet.
TaskbarModules FindTaskbarModules();

// Loads the DLL into the running Explorer and applies the shared state.
HookStatus SendToExplorer(HMODULE Module, HWND Taskbar, SharedState& Shared);

// Loads the DLL into each new Explorer before it creates its taskbars.
// Posts Message to Owner with WPARAM 0 when Explorer closes and 1 when a new one has its taskbars.
void WatchExplorer(HMODULE Module, HWND Owner, UINT Message);
