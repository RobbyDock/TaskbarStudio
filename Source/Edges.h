#pragma once
#include <windows.h>

// Edges use the ABE_* values: left 0, top 1, right 2, bottom 3.

// Finds the edge of the monitor that is nearest to a point.
DWORD FindNearestEdge(const RECT& Monitor, POINT Point);

// The strip that a taskbar covers on an edge.
RECT GetEdgeArea(const RECT& Monitor, DWORD Edge, int Thickness);

// The far end of a taskbar, where the show desktop corner is.
RECT GetEndArea(const RECT& Taskbar, int Length, bool Mirrored);
