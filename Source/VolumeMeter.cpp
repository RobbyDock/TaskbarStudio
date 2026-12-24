#include "Flyout.h"
#include "VolumeMeter.h"
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.UI.Xaml.Media.h>

using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;

namespace
{
constexpr int MeterWidth = 236;
constexpr int MeterHeight = 68;
constexpr double LineWidth = 136;
constexpr UINT ShowTime = 1600;

// Never deleted, because XAML can't shut down early.
struct MeterView
{
    TaskbarFlyout Panel;
    TextBlock Name{ nullptr };
    FontIcon Icon{ nullptr };
    Border Line{ nullptr };
    TextBlock Number{ nullptr };
};
MeterView* View;
UINT_PTR Timer;
HWND ShownTaskbar;

void CALLBACK HideMeter(HWND, UINT, UINT_PTR, DWORD)
{
    KillTimer(nullptr, Timer);
    Timer = 0;
    View->Panel.Close();
}

void Update(const SoundLevel& Level)
{
    View->Name.Text(Level.Name);
    View->Icon.Glyph(GetVolumeGlyph(Level.Percent, Level.Muted));
    View->Line.Width(LineWidth * Level.Percent / 100);
    View->Line.Opacity(Level.Muted ? 0.4 : 1);
    View->Number.Text(std::to_wstring(Level.Percent));
}

UIElement CreateContent()
{
    using namespace FlyoutParts;
    View->Name = CreateText(L"", 12, 0xC5);
    View->Name.Margin({ 16, 9, 16, 0 });
    View->Name.VerticalAlignment(VerticalAlignment::Top);
    View->Icon = CreateGlyph(L"", 16, GetTextColor(0xFF));
    View->Icon.HorizontalAlignment(HorizontalAlignment::Left);
    View->Icon.VerticalAlignment(VerticalAlignment::Bottom);
    View->Icon.Margin({ 16, 0, 0, 15 });
    const auto CreateLine = [](const winrt::Windows::UI::Color& Color)
    {
        Border Line;
        Line.Width(LineWidth);
        Line.Height(4);
        Line.CornerRadius({ 2, 2, 2, 2 });
        Line.Background(Fill(Color));
        Line.HorizontalAlignment(HorizontalAlignment::Left);
        Line.VerticalAlignment(VerticalAlignment::Bottom);
        Line.Margin({ 46, 0, 0, 21 });
        return Line;
    };
    View->Line = CreateLine(GetAccent());
    View->Number = CreateText(L"", 14, 0xFF);
    View->Number.HorizontalAlignment(HorizontalAlignment::Right);
    View->Number.VerticalAlignment(VerticalAlignment::Bottom);
    View->Number.Margin({ 0, 0, 16, 13 });
    Grid Content;
    Content.Children().Append(View->Name);
    Content.Children().Append(View->Icon);
    Content.Children().Append(CreateLine(GetTextColor(0x50)));
    Content.Children().Append(View->Line);
    Content.Children().Append(View->Number);
    return Content;
}
}

void ShowVolumeMeter(HINSTANCE Instance, const FolderPlace& Place, const SoundLevel& Level)
{
    if (!View) View = new MeterView();
    if (!View->Panel.IsOpen() || ShownTaskbar != Place.Taskbar)
    {
        ShownTaskbar = Place.Taskbar;
        if (!View->Panel.Open(Instance, Place, { MeterWidth, MeterHeight }, false, [&] { const UIElement Content = CreateContent(); Update(Level); return Content; })) return;
    }
    else Update(Level);
    Timer = SetTimer(nullptr, Timer, ShowTime, HideMeter);
}
