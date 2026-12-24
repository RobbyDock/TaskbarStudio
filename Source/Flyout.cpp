#include "Flyout.h"
#include "FolderPlacement.h"
#include "SliderLook.h"
#include "TaskbarWindows.h"
#include "Theme.h"
#include <dwmapi.h>
#include <algorithm>
#include <winrt/Windows.Foundation.Collections.h>
#include <winrt/Windows.System.h>
#include <winrt/Windows.UI.Text.h>
#include <winrt/Windows.UI.Xaml.Automation.h>
#include <winrt/Windows.UI.Xaml.Controls.Primitives.h>
#include <winrt/Windows.UI.Xaml.Input.h>
#include <winrt/Windows.UI.Xaml.Markup.h>
#include <winrt/Windows.UI.Xaml.Media.h>

using namespace winrt::Windows::UI::Xaml;
using namespace winrt::Windows::UI::Xaml::Controls;
using winrt::Windows::UI::Color;

namespace
{
constexpr wchar_t FlyoutClass[] = L"TaskbarStudio.Flyout";
constexpr UINT SlideMessage = WM_APP;
constexpr UINT CloseMessage = WM_APP + 1;
constexpr UINT FocusMessage = WM_APP + 2;
constexpr int Distance = 12;
constexpr ULONGLONG ReopenDelay = 1500;

// Gives a window that never gets the focus the material of the taskbar previews. The usual material stays gray there.
bool ApplyClearMaterial(HWND Window)
{
    // Part of Windows, but not in the SDK.
    struct AccentPolicy { int State; int Flags; DWORD Tint; int Animation; };
    struct CompositionAttribute { int Kind; void* Data; ULONG Size; };
    using SetAttribute = BOOL(WINAPI*)(HWND Window, CompositionAttribute* Attribute);
    constexpr int AcrylicState = 4;
    constexpr int UseTint = 2;
    constexpr int AccentKind = 19;
    static const auto Set = reinterpret_cast<SetAttribute>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetWindowCompositionAttribute"));
    AccentPolicy Policy = { AcrylicState, UseTint, IsLightTheme() ? 0x20F9F9F9u : 0x202C2C2Cu, 0 };
    CompositionAttribute Attribute = { AccentKind, &Policy, sizeof(Policy) };
    return Set && !IsHighContrast() && Set(Window, &Attribute);
}

void ApplyMaterial(HWND Window, bool IsClear)
{
    const BOOL Dark = !IsLightTheme();
    const DWM_WINDOW_CORNER_PREFERENCE Corners = DWMWCP_ROUND;
    const DWM_SYSTEMBACKDROP_TYPE Backdrop = IsClear || IsHighContrast() ? DWMSBT_NONE : DWMSBT_TRANSIENTWINDOW;
    const MARGINS Frame = { -1, -1, -1, -1 };
    DwmSetWindowAttribute(Window, DWMWA_USE_IMMERSIVE_DARK_MODE, &Dark, sizeof(Dark));
    DwmSetWindowAttribute(Window, DWMWA_WINDOW_CORNER_PREFERENCE, &Corners, sizeof(Corners));
    DwmSetWindowAttribute(Window, DWMWA_SYSTEMBACKDROP_TYPE, &Backdrop, sizeof(Backdrop));
    if (!IsClear) DwmExtendFrameIntoClientArea(Window, &Frame);
}

// XAML controls take the focus on their own. This stops them in panels that only show something.
LRESULT CALLBACK KeepFocus(int Code, WPARAM WParam, LPARAM LParam)
{
    if (Code == HCBT_ACTIVATE)
    {
        HWND Window = reinterpret_cast<HWND>(WParam);
        wchar_t Name[32] = L"";
        GetClassNameW(Window, Name, ARRAYSIZE(Name));
        if ((GetWindowLongPtrW(Window, GWL_EXSTYLE) & WS_EX_NOACTIVATE) && wcscmp(Name, FlyoutClass) == 0) return 1;
    }
    return CallNextHookEx(nullptr, Code, WParam, LParam);
}

Color FromColorRef(COLORREF Value) { return { 255, GetRValue(Value), GetGValue(Value), GetBValue(Value) }; }
}

bool TakeFocusBack(HWND Window)
{
    HWND Front = GetForegroundWindow();
    if (!Front || IsTaskbar(Front)) SetForegroundWindow(Window);
    return GetForegroundWindow() == Window;
}

LRESULT CALLBACK TaskbarFlyout::Procedure(HWND Handle, UINT Input, WPARAM WParam, LPARAM LParam)
{
    if (Input == WM_NCCREATE) SetWindowLongPtrW(Handle, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(reinterpret_cast<CREATESTRUCTW*>(LParam)->lpCreateParams));
    const auto Owner = reinterpret_cast<TaskbarFlyout*>(GetWindowLongPtrW(Handle, GWLP_USERDATA));
    return Owner ? Owner->Handle(Handle, Input, WParam, LParam) : DefWindowProcW(Handle, Input, WParam, LParam);
}

LRESULT TaskbarFlyout::Handle(HWND Handle, UINT Input, WPARAM WParam, LPARAM LParam)
{
    switch (Input)
    {
    case SlideMessage:
        Slide.Continue(static_cast<int>(WParam));
        return 0;

    case FocusMessage:
        if (Shown && !TakeFocusBack(Window)) Close();
        return 0;

    case CloseMessage:
    case WM_CLOSE:
    case WM_DISPLAYCHANGE:
        Close();
        return 0;

    case WM_WINDOWPOSCHANGING:
        Slide.KeepBehind(*reinterpret_cast<WINDOWPOS*>(LParam));
        return 0;

    case WM_DPICHANGED:
        return 0;

    case WM_MOUSEACTIVATE:
        if (!Focused) return MA_NOACTIVATE;
        break;

    case WM_ACTIVATE:
        if (LOWORD(WParam) == WA_INACTIVE && Focused && Shown)
        {
            // A press on the button of the panel closes it here. The click must not open it again.
            POINT Cursor;
            GetCursorPos(&Cursor);
            const bool Pressed = GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_RBUTTON : VK_LBUTTON) & 0x8000;
            if (!Pressed && GetTickCount64() - OpenTime < SettleTime)
            {
                PostMessageW(Handle, FocusMessage, 0, 0);
                return 0;
            }
            CloseTime = Pressed && PtInRect(&Place.Tile, Cursor) ? GetTickCount64() : 0;
            Close();
        }
        return 0;

    case WM_SETFOCUS:
        if (Island) SetFocus(Island);
        return 0;

    case WM_ERASEBKGND:
        return 1;
    }
    return DefWindowProcW(Handle, Input, WParam, LParam);
}

bool TaskbarFlyout::Create(HINSTANCE Instance)
{
    if (Window) return true;
    WNDCLASSW Class = {};
    Class.lpfnWndProc = Procedure;
    Class.hInstance = Instance;
    Class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    Class.lpszClassName = FlyoutClass;
    RegisterClassW(&Class);
    HWND Created = CreateWindowExW(WS_EX_NOREDIRECTIONBITMAP | WS_EX_TOOLWINDOW | WS_EX_TOPMOST, FlyoutClass, L"", WS_POPUP, 0, 0, 100, 100, nullptr, nullptr, Instance, this);
    if (!Created) return false;
    try
    {
        PrepareXaml();
        Source = Hosting::DesktopWindowXamlSource();
        const auto Native = Source.as<IDesktopWindowXamlSourceNative>();
        winrt::check_hresult(Native->AttachToWindow(Created));
        winrt::check_hresult(Native->get_WindowHandle(&Island));
        RemoveBlackLayer();
    }
    catch (const winrt::hresult_error&)
    {
        DestroyWindow(Created);
        return false;
    }
    Window = Created;
    Slide.Attach(Window, SlideMessage);
    static const HHOOK Hook = SetWindowsHookExW(WH_CBT, KeepFocus, nullptr, GetCurrentThreadId());
    static_cast<void>(Hook);
    return true;
}

bool TaskbarFlyout::Open(HINSTANCE Instance, const FolderPlace& Beside, SIZE Size, bool Focus, const std::function<UIElement()>& CreateContent, bool Slides)
{
    if (!Create(Instance)) return false;
    const bool WasShown = Shown;
    Slide.End();
    Place = Beside;
    Focused = Focus;
    Sliding = Slides;
    const SIZE Scaled = { MulDiv(Size.cx, Place.Dpi, 96), MulDiv(Size.cy, Place.Dpi, 96) };
    const RECT Area = PlaceBesideTile(Place.Tile, Place.Monitor, Place.Edge, Scaled, MulDiv(Distance, Place.Dpi, 96));
    const bool IsClear = Clear && ApplyClearMaterial(Window);
    ApplyMaterial(Window, IsClear);
    const LONG_PTR Style = GetWindowLongPtrW(Window, GWL_EXSTYLE);
    SetWindowLongPtrW(Window, GWL_EXSTYLE, Focus ? Style & ~WS_EX_NOACTIVATE : Style | WS_EX_NOACTIVATE);
    // Moving the window first gives the content the scale of the display.
    SetWindowPos(Window, HWND_TOPMOST, Area.left, Area.top, Scaled.cx, Scaled.cy, SWP_NOACTIVATE);
    SetWindowPos(Island, nullptr, 0, 0, Scaled.cx, Scaled.cy, SWP_NOZORDER | SWP_SHOWWINDOW);
    try
    {
        Border Page;
        Page.RequestedTheme(IsLightTheme() ? ElementTheme::Light : ElementTheme::Dark);
        // The tint gives the material the same shade as the menus of Windows.
        Page.Background(FlyoutParts::Fill(IsHighContrast() ? FromColorRef(GetSysColor(COLOR_WINDOW)) : IsClear ? Color{ 0, 0, 0, 0 } : IsLightTheme() ? Color{ 0xB0, 0xF9, 0xF9, 0xF9 } : Color{ 0xD0, 0x24, 0x24, 0x24 }));
        Page.Child(CreateContent());
        Page.KeyDown([this](const auto&, const Input::KeyRoutedEventArgs& Event)
        {
            if (Event.Key() != winrt::Windows::System::VirtualKey::Escape) return;
            Event.Handled(true);
            PostMessageW(Window, CloseMessage, 0, 0);
        });
        Source.Content(Page);
        // The first frame must be complete before it shows.
        Page.UpdateLayout();
    }
    catch (const winrt::hresult_error&)
    {
        return false;
    }
    Shown = true;
    OpenTime = GetTickCount64();
    if (Sliding && !WasShown) Slide.Start(Place, false);
    ShowWindow(Window, Focus ? SW_SHOW : SW_SHOWNOACTIVATE);
    if (Focus) SetForegroundWindow(Window);
    return true;
}

void TaskbarFlyout::Close()
{
    if (!Shown) return;
    Shown = false;
    if (Sliding) Slide.Start(Place, true);
    else ShowWindow(Window, SW_HIDE);
}

bool TaskbarFlyout::WasClosedByClick()
{
    const bool Closed = CloseTime && GetTickCount64() - CloseTime < ReopenDelay;
    CloseTime = 0;
    return Closed;
}

namespace FlyoutParts
{
Color GetTextColor(uint8_t Opacity)
{
    if (IsHighContrast()) return FromColorRef(GetSysColor(COLOR_WINDOWTEXT));
    return IsLightTheme() ? Color{ Opacity, 0, 0, 0 } : Color{ Opacity, 255, 255, 255 };
}

Color GetAccent() { return FromColorRef(IsHighContrast() ? GetSysColor(COLOR_HIGHLIGHT) : GetAccentColor(IsLightTheme())); }

Color GetOnAccent()
{
    if (IsHighContrast()) return FromColorRef(GetSysColor(COLOR_HIGHLIGHTTEXT));
    const Color Accent = GetAccent();
    const double Luminance = (0.2126 * Accent.R + 0.7152 * Accent.G + 0.0722 * Accent.B) / 255;
    return Luminance > 0.45 ? Color{ 255, 0, 0, 0 } : Color{ 255, 255, 255, 255 };
}

Media::SolidColorBrush Fill(const Color& Value) { return Media::SolidColorBrush(Value); }

TextBlock CreateText(const std::wstring& Text, double Size, uint8_t Opacity, bool Strong)
{
    TextBlock Block;
    Block.Text(Text);
    Block.FontFamily(Media::FontFamily(Size <= 12 ? L"Segoe UI Variable Small, Segoe UI" : L"Segoe UI Variable Text, Segoe UI"));
    Block.FontSize(Size);
    if (Strong) Block.FontWeight(winrt::Windows::UI::Text::FontWeights::SemiBold());
    Block.Foreground(Fill(GetTextColor(Opacity)));
    Block.TextTrimming(TextTrimming::CharacterEllipsis);
    return Block;
}

FontIcon CreateGlyph(const wchar_t* Glyph, double Size, const Color& Foreground)
{
    FontIcon Icon;
    Icon.FontFamily(Media::FontFamily(L"Segoe Fluent Icons"));
    Icon.Glyph(Glyph);
    Icon.FontSize(Size);
    Icon.Foreground(Fill(Foreground));
    return Icon;
}

Style CreateSliderStyle()
{
    std::wstring Text = std::wstring(LR"(<Style xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml" )") + SliderLook;
    const std::pair<const wchar_t*, Color> Names[] = { { L"{SwitchBorder}", GetTextColor(0x99) }, { L"{ControlBorder}", GetTextColor(0x18) }, { L"{Accent}", GetAccent() },
        { L"{Knob}", IsHighContrast() ? FromColorRef(GetSysColor(COLOR_WINDOW)) : IsLightTheme() ? Color{ 255, 255, 255, 255 } : Color{ 255, 0x45, 0x45, 0x45 } } };
    for (const auto& [Name, Value] : Names)
    {
        wchar_t Hex[10];
        swprintf_s(Hex, L"#%02X%02X%02X%02X", Value.A, Value.R, Value.G, Value.B);
        for (size_t At = Text.find(Name); At != std::wstring::npos; At = Text.find(Name, At)) Text.replace(At, wcslen(Name), Hex);
    }
    return Markup::XamlReader::Load(Text).as<Style>();
}

void SetName(const DependencyObject& Control, const std::wstring& Name) { Automation::AutomationProperties::SetName(Control, Name); }

Button CreateButton(const wchar_t* Glyph, const std::wstring& Name, double Size, bool Main, std::function<void()> Click)
{
    static constexpr wchar_t Look[] = LR"(<Style xmlns="http://schemas.microsoft.com/winfx/2006/xaml/presentation" xmlns:x="http://schemas.microsoft.com/winfx/2006/xaml" TargetType="Button"><Setter Property="UseSystemFocusVisuals" Value="True"/>
 <Setter Property="Template"><Setter.Value><ControlTemplate TargetType="Button"><Grid Background="Transparent">
  <VisualStateManager.VisualStateGroups><VisualStateGroup x:Name="CommonStates"><VisualState x:Name="Normal"/>
   <VisualState x:Name="PointerOver"><VisualState.Setters><Setter Target="Over.Opacity" Value="0.09"/></VisualState.Setters></VisualState>
   <VisualState x:Name="Pressed"><VisualState.Setters><Setter Target="Over.Opacity" Value="0.05"/><Setter Target="Content.Opacity" Value="0.7"/></VisualState.Setters></VisualState>
   <VisualState x:Name="Disabled"><VisualState.Setters><Setter Target="Content.Opacity" Value="0.36"/></VisualState.Setters></VisualState>
  </VisualStateGroup></VisualStateManager.VisualStateGroups>
  <Border Background="{TemplateBinding Background}" CornerRadius="{TemplateBinding CornerRadius}"/>
  <Border x:Name="Over" CornerRadius="{TemplateBinding CornerRadius}" Opacity="0" Background="{TemplateBinding Foreground}"/>
  <ContentPresenter x:Name="Content" Content="{TemplateBinding Content}" HorizontalAlignment="Center" VerticalAlignment="Center"/>
 </Grid></ControlTemplate></Setter.Value></Setter></Style>)";
    Button Item;
    Item.Style(Markup::XamlReader::Load(Look).as<Style>());
    Item.Width(Size);
    Item.Height(Size);
    const double Radius = Main ? Size / 2 : 4;
    Item.CornerRadius({ Radius, Radius, Radius, Radius });
    Item.Background(Fill(Main ? GetAccent() : Color{ 0, 0, 0, 0 }));
    Item.Foreground(Fill(Main ? GetOnAccent() : GetTextColor(0xFF)));
    Item.Content(CreateGlyph(Glyph, 16, Main ? GetOnAccent() : GetTextColor(0xE4)));
    SetName(Item, Name);
    ToolTipService::SetToolTip(Item, winrt::box_value(Name));
    Item.Click([Click = std::move(Click)](const auto&, const auto&) { Click(); });
    return Item;
}
}
