#pragma once
#include <windows.h>
#include <inspectable.h>
#undef GetCurrentTime
#include <winrt/Windows.Foundation.h>
#include <winrt/Windows.UI.Xaml.h>
#include <winrt/Windows.UI.Xaml.Hosting.h>
#include <windows.ui.xaml.hosting.desktopwindowxamlsource.h>

// Part of Windows, but not in the SDK. Removes the black layer behind the XAML content.
struct __declspec(uuid("06636C29-5A17-458D-8EA2-2422D997A922")) IWindowPrivate : ::IInspectable
{
    virtual HRESULT __stdcall get_TransparentBackground(boolean* Value) = 0;
    virtual HRESULT __stdcall put_TransparentBackground(boolean Value) = 0;
};

// Prepares XAML for this thread. It stays loaded, because XAML does not support an early shutdown.
inline void PrepareXaml()
{
    struct Runtime { winrt::Windows::UI::Xaml::Hosting::WindowsXamlManager Manager{ nullptr }; };
    static Runtime* Framework;
    if (!Framework) Framework = new Runtime{ winrt::Windows::UI::Xaml::Hosting::WindowsXamlManager::InitializeForCurrentThread() };
}

// Lets the window material show through the page. Call it after a source is attached.
inline bool RemoveBlackLayer()
{
    const auto Host = winrt::Windows::UI::Xaml::Window::Current();
    winrt::com_ptr<IWindowPrivate> Private;
    return Host && SUCCEEDED(winrt::get_unknown(Host)->QueryInterface(__uuidof(IWindowPrivate), Private.put_void())) && SUCCEEDED(Private->put_TransparentBackground(true));
}

// Gives keyboard messages to the controls. Returns true when the message was used.
inline bool TranslateXamlMessage(const winrt::Windows::UI::Xaml::Hosting::DesktopWindowXamlSource& Source, MSG& Message)
{
    const auto Native = Source ? Source.try_as<IDesktopWindowXamlSourceNative2>() : nullptr;
    BOOL Handled = FALSE;
    return Native && SUCCEEDED(Native->PreTranslateMessage(&Message, &Handled)) && Handled;
}
