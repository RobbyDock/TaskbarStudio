#pragma once
#include <windows.h>
#include <shellapi.h>
#undef GetCurrentTime
#include <winrt/Windows.UI.Xaml.h>

struct StartPlacement
{
    winrt::Windows::UI::Xaml::HorizontalAlignment Horizontal;
    winrt::Windows::UI::Xaml::VerticalAlignment Vertical;
    winrt::Windows::UI::Xaml::Thickness Margin;
};

// Moves Start from the place Windows chose to a taskbar on another edge.
// A mirrored layout is one that reads from right to left.
inline StartPlacement PlaceStartAtEdge(const StartPlacement& Windows, DWORD Edge, bool CenteredIcons, bool Mirrored)
{
    using namespace winrt::Windows::UI::Xaml;
    const double Sides = Windows.Margin.Left + Windows.Margin.Right;
    const double Ends = Windows.Margin.Top + Windows.Margin.Bottom;
    StartPlacement Target = { HorizontalAlignment::Left, VerticalAlignment::Top, { 0, 0, 0, 0 } };
    if (Edge == ABE_LEFT || Edge == ABE_RIGHT)
    {
        if (Edge == ABE_RIGHT) Target.Horizontal = HorizontalAlignment::Right;
        Target.Margin.Bottom = Ends;
    }
    else
    {
        if (CenteredIcons) Target.Horizontal = HorizontalAlignment::Center;
        else Target.Margin.Right = Sides;
        if (Edge == ABE_BOTTOM) Target.Vertical = VerticalAlignment::Bottom;
    }
    if (Mirrored)
    {
        if (Target.Horizontal == HorizontalAlignment::Left) Target.Horizontal = HorizontalAlignment::Right;
        else if (Target.Horizontal == HorizontalAlignment::Right) Target.Horizontal = HorizontalAlignment::Left;
    }
    return Target;
}
