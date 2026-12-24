#pragma once
#include <windows.h>

// Loads the Start menu DLL into the Start process. Posts ExitMessage to Owner
// when that process ends. Returns false when Start is not running yet.
bool ConnectStartMenu(HMODULE Module, HWND Owner, UINT ExitMessage);
