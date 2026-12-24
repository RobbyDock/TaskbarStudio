#pragma once
#include "Shortcuts.h"
#include <windows.h>
#include <string>
#include <vector>

// Loads the icon of an app, file or folder as rows of premultiplied BGRA pixels.
// Returns nothing for steps without an icon. The icon of a website can arrive later.
std::vector<DWORD> LoadStepIcon(const std::wstring& Step, int Size);

// Makes the next call of LoadStepIcon ask Windows again.
void ForgetStepIcons();

// Gets the icon that the user chose for a shortcut, or the one of the first thing that it opens.
std::vector<DWORD> LoadShortcutIcon(const Shortcut& Item, int Size);
