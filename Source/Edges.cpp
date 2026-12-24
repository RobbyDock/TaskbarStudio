#include "Edges.h"
#include <shellapi.h>
#include <algorithm>

DWORD FindNearestEdge(const RECT& Monitor, POINT Point)
{
    const double Width = std::max(1L, Monitor.right - Monitor.left);
    const double Height = std::max(1L, Monitor.bottom - Monitor.top);
    const double X = std::clamp((Point.x - Monitor.left) / Width, 0.0, 1.0);
    const double Y = std::clamp((Point.y - Monitor.top) / Height, 0.0, 1.0);
    const double Distances[] = { X, Y, 1 - X, 1 - Y };
    return static_cast<DWORD>(std::min_element(Distances, Distances + 4) - Distances);
}

RECT GetEdgeArea(const RECT& Monitor, DWORD Edge, int Thickness)
{
    RECT Area = Monitor;
    switch (Edge)
    {
    case ABE_LEFT: Area.right = Area.left + Thickness; break;
    case ABE_TOP: Area.bottom = Area.top + Thickness; break;
    case ABE_RIGHT: Area.left = Area.right - Thickness; break;
    default: Area.top = Area.bottom - Thickness; break;
    }
    return Area;
}

RECT GetEndArea(const RECT& Taskbar, int Length, bool Mirrored)
{
    const bool Vertical = Taskbar.bottom - Taskbar.top > Taskbar.right - Taskbar.left;
    return GetEdgeArea(Taskbar, Vertical ? ABE_BOTTOM : Mirrored ? ABE_LEFT : ABE_RIGHT, Length);
}
