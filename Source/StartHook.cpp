// Runs inside the Start menu process and opens Start next to the taskbar of its display.
#include "Shared.h"
#include "StartPlacement.h"
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Core.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Media.h>
#include <optional>

using namespace winrt::Windows::UI::Xaml;

namespace
{
HWND StartWindow;
bool Watching;
bool Placing;
std::optional<StartPlacement> WindowsPlacement;
winrt::weak_ref<FrameworkElement> WatchedFrame;

FrameworkElement FindByName(const DependencyObject& Node, std::wstring_view Name, int Depth = 0)
{
    if (auto Element = Node.try_as<FrameworkElement>(); Element && Element.Name() == Name) return Element;
    if (Depth >= 8) return nullptr;
    for (int Index = 0; Index < Media::VisualTreeHelper::GetChildrenCount(Node); Index++)
    {
        if (auto Match = FindByName(Media::VisualTreeHelper::GetChild(Node, Index), Name, Depth + 1)) return Match;
    }
    return nullptr;
}

DWORD ReadWindowsEdge()
{
    DWORD Edge = ABE_BOTTOM;
    DWORD Size = sizeof(Edge);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"TaskbarLocation", RRF_RT_REG_DWORD, nullptr, &Edge, &Size);
    return Edge <= ABE_BOTTOM ? Edge : ABE_BOTTOM;
}

bool AreIconsCentered()
{
    DWORD Centered = 1;
    DWORD Size = sizeof(Centered);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Advanced", L"TaskbarAl", RRF_RT_REG_DWORD, nullptr, &Centered, &Size);
    return Centered != 0;
}

void SetPlacement(const FrameworkElement& Frame, const StartPlacement& Target)
{
    Placing = true;
    Frame.HorizontalAlignment(Target.Horizontal);
    Frame.VerticalAlignment(Target.Vertical);
    Frame.Margin(Target.Margin);
    Placing = false;
}

void PlaceStart()
{
    auto Content = Window::Current().Content();
    if (!Content) return;
    FrameworkElement Frame = FindByName(Content, L"FrameRoot");
    if (!Frame) return;

    // Windows can change its own placement at any time, so watch for it.
    if (WatchedFrame.get() != Frame)
    {
        WindowsPlacement.reset();
        WatchedFrame = Frame;
        const auto Changed = [](const DependencyObject&, const DependencyProperty&)
        {
            if (Placing) return;
            WindowsPlacement.reset();
            try { PlaceStart(); } catch (...) { Placing = false; }
        };
        Frame.RegisterPropertyChangedCallback(FrameworkElement::HorizontalAlignmentProperty(), Changed);
        Frame.RegisterPropertyChangedCallback(FrameworkElement::VerticalAlignmentProperty(), Changed);
        Frame.RegisterPropertyChangedCallback(FrameworkElement::MarginProperty(), Changed);
    }

    const DWORD WindowsEdge = ReadWindowsEdge();
    DWORD Edge = WindowsEdge;
    ReadSharedEdge(MonitorFromWindow(StartWindow, MONITOR_DEFAULTTONEAREST), Edge);
    if (Edge == WindowsEdge)
    {
        if (WindowsPlacement) SetPlacement(Frame, *WindowsPlacement);
        WindowsPlacement.reset();
        return;
    }

    if (!WindowsPlacement) WindowsPlacement = StartPlacement{ Frame.HorizontalAlignment(), Frame.VerticalAlignment(), Frame.Margin() };
    const auto Parent = Media::VisualTreeHelper::GetParent(Frame).try_as<FrameworkElement>();
    const bool Mirrored = Parent && Parent.FlowDirection() == FlowDirection::RightToLeft;
    SetPlacement(Frame, PlaceStartAtEdge(*WindowsPlacement, Edge, AreIconsCentered(), Mirrored));
}

void Watch(HWND Window)
{
    StartWindow = Window;
    if (Watching)
    {
        PlaceStart();
        return;
    }
    auto Current = Window::Current();
    if (!Current) return;

    HMODULE Pinned;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_PIN | GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&Watch), &Pinned);
    Current.VisibilityChanged([](const auto&, const winrt::Windows::UI::Core::VisibilityChangedEventArgs& Arguments)
    {
        if (!Arguments.Visible()) return;
        try { PlaceStart(); } catch (...) { Placing = false; }
    });
    Watching = true;
    PlaceStart();
}
}

// Handles commands on the Start menu thread.
extern "C" __declspec(dllexport) LRESULT CALLBACK StartHookProc(int Code, WPARAM WParam, LPARAM LParam)
{
    static const UINT CommandMessage = RegisterWindowMessageW(CommandMessageName);
    if (Code == HC_ACTION)
    {
        auto Message = reinterpret_cast<const CWPSTRUCT*>(LParam);
        if (CommandMessage && Message->message == CommandMessage)
        {
            try { Watch(Message->hwnd); } catch (...) { Placing = false; }
        }
    }
    return CallNextHookEx(nullptr, Code, WParam, LParam);
}
