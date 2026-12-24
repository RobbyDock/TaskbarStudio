#include "DesktopCorner.h"
#include "Edges.h"
#include <commctrl.h>
#include <algorithm>

namespace
{
constexpr wchar_t CornerClassName[] = L"TaskbarStudio.DesktopCorner";
constexpr UINT_PTR SubclassId = 0x5453;
constexpr int CornerLength = 12;

// Explorer's command for showing or restoring the desktop.
constexpr WPARAM ToggleDesktopCommand = 407;

// Draws a thin line while the mouse is over the corner.
void Draw(HWND Corner, bool Hover)
{
    RECT Area;
    GetClientRect(Corner, &Area);
    if (Area.right <= 0 || Area.bottom <= 0) return;

    BITMAPINFO Info = {};
    Info.bmiHeader = { sizeof(BITMAPINFOHEADER), Area.right, -Area.bottom, 1, 32, BI_RGB };
    DWORD* Pixels = nullptr;
    HDC Context = CreateCompatibleDC(nullptr);
    HBITMAP Bitmap = CreateDIBSection(Context, &Info, DIB_RGB_COLORS, reinterpret_cast<void**>(&Pixels), nullptr, 0);
    if (Bitmap)
    {
        DWORD Light = 0;
        DWORD Size = sizeof(Light);
        RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &Light, &Size);

        // An almost transparent pixel still receives the mouse.
        std::fill_n(Pixels, static_cast<size_t>(Area.right) * Area.bottom, 0x01000000);
        if (Hover)
        {
            const DWORD Line = Light ? 0x90000000 : 0x90909090;
            const bool Vertical = Area.bottom > Area.right;
            const int Length = Vertical ? Area.bottom : Area.right;
            const int Across = (Vertical ? Area.right : Area.bottom) / 2;
            for (int Along = Length / 4; Along < Length - Length / 4; Along++)
            {
                Pixels[Vertical ? Along * Area.right + Across : Across * Area.right + Along] = Line;
            }
        }
        HGDIOBJ Old = SelectObject(Context, Bitmap);
        POINT Source = {};
        SIZE Extent = { Area.right, Area.bottom };
        BLENDFUNCTION Blend = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        UpdateLayeredWindow(Corner, nullptr, nullptr, &Extent, Context, &Source, 0, &Blend, ULW_ALPHA);
        SelectObject(Context, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Context);
}

void Place(HWND Taskbar, HWND Corner)
{
    RECT Client;
    GetClientRect(Taskbar, &Client);
    const int Length = MulDiv(CornerLength, static_cast<int>(GetDpiForWindow(Taskbar)), 96);
    const RECT Area = GetEndArea(Client, Length, false);
    SetWindowPos(Corner, HWND_TOP, Area.left, Area.top, Area.right - Area.left, Area.bottom - Area.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    Draw(Corner, false);
}

LRESULT CALLBACK CornerProcedure(HWND Corner, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_MOUSEMOVE:
        if (!GetWindowLongPtrW(Corner, GWLP_USERDATA))
        {
            SetWindowLongPtrW(Corner, GWLP_USERDATA, TRUE);
            TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, Corner, 0 };
            TrackMouseEvent(&Track);
            Draw(Corner, true);
        }
        return 0;

    case WM_MOUSELEAVE:
        SetWindowLongPtrW(Corner, GWLP_USERDATA, FALSE);
        Draw(Corner, false);
        return 0;

    case WM_LBUTTONUP:
        PostMessageW(FindWindowW(L"Shell_TrayWnd", nullptr), WM_COMMAND, ToggleDesktopCommand, 0);
        return 0;
    }
    return DefWindowProcW(Corner, Message, WParam, LParam);
}

HWND FindCorner(HWND Taskbar) { return FindWindowExW(Taskbar, nullptr, CornerClassName, nullptr); }

// Keeps the corner at the end when the taskbar changes size.
LRESULT CALLBACK TaskbarProcedure(HWND Taskbar, UINT Message, WPARAM WParam, LPARAM LParam, UINT_PTR, DWORD_PTR)
{
    const LRESULT Result = DefSubclassProc(Taskbar, Message, WParam, LParam);
    if (Message == WM_SIZE)
    {
        if (HWND Corner = FindCorner(Taskbar)) Place(Taskbar, Corner);
    }
    else if (Message == WM_NCDESTROY) RemoveWindowSubclass(Taskbar, TaskbarProcedure, SubclassId);
    return Result;
}
}

void UpdateDesktopCorner(HWND Taskbar, bool Enabled)
{
    HWND Corner = FindCorner(Taskbar);
    if (!Enabled)
    {
        if (Corner) DestroyWindow(Corner);
        return;
    }
    if (!Corner)
    {
        HINSTANCE Instance = nullptr;
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(&UpdateDesktopCorner), &Instance);
        WNDCLASSW Class = {};
        Class.lpfnWndProc = CornerProcedure;
        Class.hInstance = Instance;
        Class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        Class.lpszClassName = CornerClassName;
        RegisterClassW(&Class);
        Corner = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE, CornerClassName, L"Show desktop", WS_CHILD, 0, 0, 0, 0, Taskbar, nullptr, Instance, nullptr);
        if (!Corner) return;
        SetWindowSubclass(Taskbar, TaskbarProcedure, SubclassId, 0);
    }
    Place(Taskbar, Corner);
}
