#pragma once
#include "XamlHost.h"
#include "Slide.h"
#include <functional>
#include <string>
#include <winrt/Windows.UI.h>
#include <winrt/Windows.UI.Xaml.Controls.h>

// Another panel that closes can give the focus to the taskbar in this time.
constexpr ULONGLONG SettleTime = 600;

// Takes the focus back from a taskbar. Returns false when the user went on to another window.
bool TakeFocusBack(HWND Window);

// A small panel beside a taskbar, with the material and controls of the panels of Windows.
class TaskbarFlyout
{
public:
    // Size is without scaling. A panel that takes the focus closes when it loses it. Any other one does not disturb the user.
    // Slides makes it come out from behind the taskbar.
    bool Open(HINSTANCE Instance, const FolderPlace& Beside, SIZE Size, bool Focus, const std::function<winrt::Windows::UI::Xaml::UIElement()>& Create, bool Slides = true);
    void Close();
    // Creates the window without showing it.
    bool Create(HINSTANCE Instance);
    bool IsOpen() const { return Shown; }

    // Whether the last click on the panel's button already closed it.
    bool WasClosedByClick();

    bool Translate(MSG& Input) { return Shown && TranslateXamlMessage(Source, Input); }

    HWND GetWindow() const { return Window; }

    // Shows more of what is behind the panel, like the previews of the taskbar.
    bool Clear = false;

private:
    static LRESULT CALLBACK Procedure(HWND Handle, UINT Input, WPARAM WParam, LPARAM LParam);
    LRESULT Handle(HWND Handle, UINT Input, WPARAM WParam, LPARAM LParam);

    HWND Window = nullptr;
    HWND Island = nullptr;
    winrt::Windows::UI::Xaml::Hosting::DesktopWindowXamlSource Source{ nullptr };
    FolderPlace Place = {};
    SlidingWindow Slide;
    bool Shown = false;
    bool Focused = false;
    bool Sliding = true;
    ULONGLONG CloseTime = 0;
    ULONGLONG OpenTime = 0;
};

namespace FlyoutParts
{
winrt::Windows::UI::Color GetTextColor(uint8_t Opacity);
winrt::Windows::UI::Color GetAccent();
// Black or white, whichever reads better on the accent color.
winrt::Windows::UI::Color GetOnAccent();
winrt::Windows::UI::Xaml::Media::SolidColorBrush Fill(const winrt::Windows::UI::Color& Value);
winrt::Windows::UI::Xaml::Controls::TextBlock CreateText(const std::wstring& Text, double Size, uint8_t Opacity, bool Strong = false);
winrt::Windows::UI::Xaml::Controls::FontIcon CreateGlyph(const wchar_t* Glyph, double Size, const winrt::Windows::UI::Color& Foreground);
// Main gives the button the accent color.
winrt::Windows::UI::Xaml::Controls::Button CreateButton(const wchar_t* Glyph, const std::wstring& Name, double Size, bool Main, std::function<void()> Click);
// Makes a horizontal slider look like the ones in Windows 11.
winrt::Windows::UI::Xaml::Style CreateSliderStyle();
void SetName(const winrt::Windows::UI::Xaml::DependencyObject& Control, const std::wstring& Name);
}
