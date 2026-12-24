#pragma once
#include <windows.h>
#include <functional>

enum class TaskbarGesture { MiddleClick, DoubleClick, Scroll };

// Handlers for the mouse on an empty part of a taskbar. An empty handler turns that input off.
struct TaskbarMouseHandlers
{
    std::function<void(HMONITOR Monitor, DWORD Edge)> Drop;
    // Steps is above 0 when the wheel turns away from the user, and 0 for clicks.
    std::function<void(HMONITOR Monitor, TaskbarGesture Gesture, int Steps)> Gesture;
    // The mouse moved. This comes for every move, so it must be fast.
    std::function<void()> Move;
};

// The owner window must pass its WM_INPUT messages to HandleTaskbarMouseInput.
bool StartTaskbarMouse(HINSTANCE Instance, HWND Owner, TaskbarMouseHandlers Handlers);
void StopTaskbarMouse();
void HandleTaskbarMouseInput(LPARAM Input);
