#include "Slide.h"
#include "FolderPlacement.h"
#include "TaskbarWindows.h"
#include <dwmapi.h>
#include <cmath>
#include <thread>

namespace
{
constexpr double SlideOutTime = 280;
constexpr double SlideBackTime = 160;

struct OverlapSearch
{
    RECT Own;
    RECT Area;
    bool Found;
};

BOOL CALLBACK FindOverlap(HMONITOR, HDC, LPRECT Monitor, LPARAM Context)
{
    auto Search = reinterpret_cast<OverlapSearch*>(Context);
    RECT Shared;
    if (!EqualRect(Monitor, &Search->Own) && IntersectRect(&Shared, Monitor, &Search->Area)) Search->Found = true;
    return TRUE;
}
}

POINT SlidingWindow::FindStart(const RECT& Area) const
{
    RECT Taskbar;
    if (!GetWindowRect(Place.Taskbar, &Taskbar)) return { Area.left, Area.top };
    // The start must not show on another display.
    const POINT Start = GetSlideStart(Area, Taskbar, Place.Monitor, Place.Edge, true);
    OverlapSearch Search = { Place.Monitor, { Start.x, Start.y, Start.x + Area.right - Area.left, Start.y + Area.bottom - Area.top }, false };
    EnumDisplayMonitors(nullptr, nullptr, FindOverlap, reinterpret_cast<LPARAM>(&Search));
    return GetSlideStart(Area, Taskbar, Place.Monitor, Place.Edge, !Search.Found);
}

void SlidingWindow::Move(POINT Position) const { SetWindowPos(Window, nullptr, Position.x, Position.y, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); }

void SlidingWindow::End()
{
    if (!Sliding) return;
    Id++;
    Sliding = false;
    if (Closing) ShowWindow(Window, SW_HIDE);
    else Move(To);
}

// Moves the window once for every frame of the display.
void SlidingWindow::Start(const FolderPlace& Beside, bool ToClose)
{
    RECT Area;
    BOOL Animate = TRUE;
    Place = Beside;
    GetWindowRect(Window, &Area);
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &Animate, 0);
    const POINT Here = { Area.left, Area.top };
    // Closing during the opening slide reverses it.
    if (Sliding && !Closing) OffsetRect(&Area, To.x - Area.left, To.y - Area.top);
    const int Current = ++Id;
    Sliding = true;
    Closing = ToClose;
    Begin = {};
    From = Closing ? Here : FindStart(Area);
    To = Closing ? FindStart(Area) : Here;
    if (!Animate)
    {
        End();
        return;
    }
    if (!Closing) Move(From);
    Waiting = false;
    std::thread([this, Current]
    {
        while (Id == Current)
        {
            if (FAILED(DwmFlush())) Sleep(8);
            if (!Waiting.exchange(true)) PostMessageW(Window, Message, static_cast<WPARAM>(Current), 0);
        }
    }).detach();
}

void SlidingWindow::Continue(int Slide)
{
    Waiting = false;
    if (Slide != Id || !Sliding) return;
    LARGE_INTEGER Now;
    LARGE_INTEGER Frequency;
    QueryPerformanceCounter(&Now);
    QueryPerformanceFrequency(&Frequency);
    if (!Begin.QuadPart) Begin = Now;
    const double Time = static_cast<double>(Now.QuadPart - Begin.QuadPart) * 1000 / static_cast<double>(Frequency.QuadPart) / (Closing ? SlideBackTime : SlideOutTime);
    if (Time >= 1)
    {
        End();
        return;
    }
    const double Progress = GetSlideProgress(Time, Closing);
    Move({ From.x + std::lround((To.x - From.x) * Progress), From.y + std::lround((To.y - From.y) * Progress) });
}

void SlidingWindow::KeepBehind(WINDOWPOS& Change) const
{
    // Also when the window gets the focus. Behind a taskbar that is not on top it would end up under the apps.
    if (!Sliding || !IsWindow(Place.Taskbar) || !IsOnTop(Place.Taskbar)) return;
    Change.hwndInsertAfter = Place.Taskbar;
    Change.flags &= ~SWP_NOZORDER;
}
