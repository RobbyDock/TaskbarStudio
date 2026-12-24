#pragma once
#include <windows.h>
#include <vector>

// Decides when a taskbar shows. Times are in milliseconds.
class HideTimer
{
public:
    // Call it often. Returns true while the taskbar must be visible.
    bool Update(bool AtEdge, bool InUse, unsigned long long Now)
    {
        if (!Started)
        {
            Started = true;
            LastUse = Now;
        }
        if (!AtEdge) EdgeSince = 0;
        else if (!EdgeSince) EdgeSince = Now;
        if (!Visible && AtEdge && Now - EdgeSince >= ShowDelay) Visible = true;
        if (Visible && (AtEdge || InUse)) LastUse = Now;
        if (Visible && Now - LastUse >= HideDelay) Visible = false;
        return Visible;
    }

    void Show(unsigned long long Now)
    {
        Visible = true;
        LastUse = Now;
    }

private:
    static constexpr unsigned long long ShowDelay = 100;
    static constexpr unsigned long long HideDelay = 700;
    bool Started = false;
    bool Visible = true;
    unsigned long long EdgeSince = 0;
    unsigned long long LastUse = 0;
};

// Moves the side of the work area where a taskbar is. The other sides keep their place.
RECT ChangeTaskbarSpace(const RECT& Work, const RECT& Monitor, const RECT& Taskbar, bool Reserve);

// Fits a maximized window to a work area that changed on one edge.
RECT FitMaximizedArea(const RECT& Window, const RECT& Work, DWORD Edge);

constexpr UINT AutoHideInterval = 50;

// Hides the taskbars of these displays until the mouse touches their edge.
// The caller must call UpdateAutoHide at every interval while there are displays.
void SetAutoHideMonitors(const std::vector<HMONITOR>& Monitors);
void UpdateAutoHide();
