#pragma once
#include "FolderWindow.h"
#include <atomic>

// Slides a window out from behind its taskbar and back, like Start.
class SlidingWindow
{
public:
    // The window must pass Message to Continue and WM_WINDOWPOSCHANGING to KeepBehind.
    void Attach(HWND NewWindow, UINT NewMessage) { Window = NewWindow; Message = NewMessage; }

    // Closing hides the window at the end.
    void Start(const FolderPlace& Beside, bool ToClose);
    void Continue(int Slide);
    void End();
    void KeepBehind(WINDOWPOS& Change) const;

private:
    POINT FindStart(const RECT& Area) const;
    void Move(POINT Position) const;

    HWND Window = nullptr;
    UINT Message = 0;
    FolderPlace Place = {};
    // Each slide has its own number.
    std::atomic<int> Id;
    std::atomic<bool> Waiting;
    bool Sliding = false;
    bool Closing = false;
    LARGE_INTEGER Begin = {};
    POINT From = {};
    POINT To = {};
};
