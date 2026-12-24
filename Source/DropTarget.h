#pragma once
#include <windows.h>
#include <functional>
#include <string>
#include <vector>

using DropHandler = std::function<void(const std::vector<std::wstring>& Steps)>;

// Lets a window take apps, files, folders and web links. The label shows next to the mouse, such as "Add to Tools".
// The thread must use OleInitialize first.
bool AcceptDrops(HWND Window, std::function<std::wstring()> Label, DropHandler Drop);

// Lets the user drag a file to a taskbar without a picture or text at the mouse. Move gets every new position.
// Returns after the user let go. The result is true when a taskbar took the file.
bool DragToTaskbar(const std::wstring& Path, std::function<void(POINT Cursor)> Move);
