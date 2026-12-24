// Draws on the taskbars from a thread of its own. The windows are children of the taskbars,
// so they move, hide and close with them.
#include <winsock2.h>
#include <ws2ipdef.h>
#include "Overlay.h"
#include "DropTarget.h"
#include "TaskbarSpace.h"
#include "TaskbarWindows.h"
#include "Theme.h"
#include "Tray.h"
#include <d2d1.h>
#include <dwrite.h>
#include <iphlpapi.h>
#include <netioapi.h>
#include <windowsx.h>
#include <wrl/client.h>
#include <atomic>
#include <cmath>
#include <map>
#include <memory>
#include <mutex>
#include <thread>

namespace
{
constexpr wchar_t OverlayClassName[] = L"TaskbarStudio.Overlay";
constexpr UINT RefreshMessage = WM_APP;
constexpr UINT_PTR UpdateTimer = 1;
constexpr UINT UpdateInterval = 1000;
// The icons are read often only for a while after the user changes windows.
constexpr DWORD SpaceInterval = 1500;
constexpr DWORD QuietSpaceInterval = 10000;
constexpr ULONGLONG BusyTime = 6000;
constexpr ULONGLONG AdapterTime = 30000;
constexpr int CellWidth = 44;
constexpr int CellHeight = 34;
constexpr int StripMargin = 8;
constexpr int EndMargin = 14;
constexpr int TileLength = 44;
constexpr int TileSize = 24;
constexpr int SmallTileSize = 16;
constexpr int TileMargin = 4;
constexpr int DragDistance = 5;
constexpr int MediaCell = 34;
constexpr int MediaButton = 30;
constexpr int MediaText = 104;
constexpr int MediaCover = 26;
// Sizes measured from the Windows tray.
constexpr int TrayCell = 28;
constexpr int TraySign = 24;
constexpr int TrayArrow = 32;
constexpr int TrayGap = 6;
constexpr int ShelfGap = 9;
constexpr int ShelfLine = 24;
constexpr wchar_t TextFont[] = L"Segoe UI Variable Small";
constexpr wchar_t IconFont[] = L"Segoe Fluent Icons";
constexpr ULONGLONG DropTime = 2000;
constexpr COLORREF AttentionColor = RGB(0xFF, 0x99, 0xA4);
constexpr COLORREF AttentionPlate = RGB(0xEC, 0x6B, 0x79);

struct Reading
{
    std::wstring Label;
    std::wstring Value;
};

struct Metrics
{
    double Cpu = 0;
    double Memory = 0;
    double Down = 0;
    double Up = 0;
    int Battery = -1;
};

struct Overlay
{
    HWND Window;
    std::wstring Drawn;
};

// One folder on one taskbar.
struct Tile
{
    HWND Window;
    FolderTile Folder;
    RECT Area = {};
    std::wstring Drawn;
};

enum class BarKind { Media, Tray, Shelf };

// The media controls, the tray or the shelf on one taskbar.
struct BarTile
{
    HWND Window;
    RECT Area = {};
    BarKind Kind = BarKind::Media;
    bool Vertical = false;
    bool TopOrRight = false;
    int Hover = -1;
    std::wstring Drawn;
    std::shared_ptr<const std::vector<DWORD>> Cover;
    // Only the shelf uses these.
    ShelfTile Shelf = {};
    int Cell = 0;
};

std::mutex Lock;
std::vector<OverlayStyle> Styles;
std::map<HWND, std::vector<std::pair<int, int>>> UsedSpace;
std::map<HWND, int> ButtonLengths;
std::vector<FolderTile> Folders;
int FolderVersion;
HWND FolderOwner;
UINT FolderMessage;
UINT DropMessage;
MediaState Media;
HWND MediaOwner;
UINT MediaMessage;
HWND TrayOwner;
UINT TrayMessage;
std::vector<ShelfTile> Shelves;
HWND ShelfOwner;
UINT ShelfMessage;
std::vector<FolderMark> Marks;
std::map<HWND, std::map<int, RECT>> MarkAreas;
bool MarksHeld;
ULONGLONG TimerStart;
ULONGLONG TimerEnd;

std::thread Worker;
std::thread SpaceWorker;
std::atomic<DWORD> WorkerId;
std::atomic<ULONGLONG> LastWindowChange;
HANDLE StopEvent;
HANDLE SpaceEvent;

// Only the drawing thread uses these.
std::map<HWND, Overlay> Overlays;
std::map<HWND, std::vector<Tile>> Tiles;
std::map<HWND, BarTile> MediaTiles;
std::map<HWND, BarTile> TrayTiles;
std::map<HWND, BarTile> ShelfTiles;
std::unique_ptr<TrayReader> TraySource;
std::wstring TrayGlyphs;
int WheelRemainder;
int ShownVersion;
HWND HoverTile;
HWND DraggedTile;
ULONGLONG DropEnd;
POINT PressPoint;
bool Pressed;
Metrics Current;
HMONITOR ActiveMonitor;

ULONGLONG ToNumber(const FILETIME& Time) { return (static_cast<ULONGLONG>(Time.dwHighDateTime) << 32) | Time.dwLowDateTime; }

void ReadCpu()
{
    static ULONGLONG LastIdle;
    static ULONGLONG LastTotal;
    static ULONGLONG LastTime;
    // The counters are too coarse for short intervals.
    const ULONGLONG Now = GetTickCount64();
    FILETIME Idle, Kernel, User;
    if (Now - LastTime < UpdateInterval / 2 || !GetSystemTimes(&Idle, &Kernel, &User)) return;
    LastTime = Now;
    const ULONGLONG Total = ToNumber(Kernel) + ToNumber(User);
    if (LastTotal && Total > LastTotal) Current.Cpu = std::clamp(1.0 - static_cast<double>(ToNumber(Idle) - LastIdle) / static_cast<double>(Total - LastTotal), 0.0, 1.0);
    LastIdle = ToNumber(Idle);
    LastTotal = Total;
}

std::vector<NET_LUID> FindAdapters()
{
    std::vector<NET_LUID> Found;
    MIB_IF_TABLE2* Table = nullptr;
    if (GetIfTable2(&Table) != NO_ERROR) return Found;
    for (ULONG Index = 0; Index < Table->NumEntries; Index++)
    {
        const MIB_IF_ROW2& Row = Table->Table[Index];
        if (Row.InterfaceAndOperStatusFlags.HardwareInterface && !Row.InterfaceAndOperStatusFlags.FilterInterface && Row.OperStatus == IfOperStatusUp) Found.push_back(Row.InterfaceLuid);
    }
    FreeMibTable(Table);
    return Found;
}

void ReadNetwork()
{
    static ULONGLONG LastIn;
    static ULONGLONG LastOut;
    static ULONGLONG LastTime;
    static ULONGLONG ListTime;
    static std::vector<NET_LUID> Adapters;
    const ULONGLONG Now = GetTickCount64();
    // The full table is slow to read, so only the adapters in use are read every time.
    if (!ListTime || Now - ListTime > AdapterTime)
    {
        const std::vector<NET_LUID> Found = FindAdapters();
        const auto SameAdapter = [](const NET_LUID& First, const NET_LUID& Second) { return First.Value == Second.Value; };
        // The totals of other adapters cannot be compared.
        if (!std::equal(Found.begin(), Found.end(), Adapters.begin(), Adapters.end(), SameAdapter)) LastTime = 0;
        Adapters = Found;
        ListTime = Now;
    }
    ULONGLONG In = 0;
    ULONGLONG Out = 0;
    for (const NET_LUID& Adapter : Adapters)
    {
        MIB_IF_ROW2 Row = {};
        Row.InterfaceLuid = Adapter;
        if (GetIfEntry2(&Row) != NO_ERROR) continue;
        In += Row.InOctets;
        Out += Row.OutOctets;
    }
    const double Seconds = static_cast<double>(Now - LastTime) / 1000;
    if (LastTime && Seconds > 0)
    {
        Current.Down = In >= LastIn ? static_cast<double>(In - LastIn) / Seconds : 0;
        Current.Up = Out >= LastOut ? static_cast<double>(Out - LastOut) / Seconds : 0;
    }
    LastIn = In;
    LastOut = Out;
    LastTime = Now;
}

void ReadMetrics()
{
    bool Network;
    bool TrayUsed;
    {
        const std::lock_guard Guard(Lock);
        Network = std::any_of(Styles.begin(), Styles.end(), [](const OverlayStyle& Style) { return Style.Strip == StripNetwork || Style.Strip == StripAll; });
        TrayUsed = std::any_of(Styles.begin(), Styles.end(), [](const OverlayStyle& Style) { return Style.Tray; });
    }
    if (TrayUsed)
    {
        if (!TraySource) TraySource = std::make_unique<TrayReader>();
        TrayGlyphs = TraySource->Read();
    }
    ReadCpu();
    if (Network) ReadNetwork();
    MEMORYSTATUSEX Memory = { sizeof(Memory) };
    if (GlobalMemoryStatusEx(&Memory)) Current.Memory = Memory.dwMemoryLoad / 100.0;
    SYSTEM_POWER_STATUS Power;
    Current.Battery = GetSystemPowerStatus(&Power) && !(Power.BatteryFlag & 128) && Power.BatteryLifePercent <= 100 ? Power.BatteryLifePercent : -1;
}

std::wstring FormatPercent(double Value) { return std::to_wstring(static_cast<int>(Value * 100 + 0.5)) + L"%"; }

std::vector<Reading> GetReadings(int Strip)
{
    std::vector<Reading> Readings;
    if (Strip == StripLoad || Strip == StripAll)
    {
        Readings.push_back({ L"CPU", FormatPercent(Current.Cpu) });
        Readings.push_back({ L"RAM", FormatPercent(Current.Memory) });
    }
    if (Strip == StripNetwork || Strip == StripAll)
    {
        Readings.push_back({ L"Down", FormatRate(Current.Down) });
        Readings.push_back({ L"Up", FormatRate(Current.Up) });
    }
    if (Strip == StripAll && Current.Battery >= 0) Readings.push_back({ L"Battery", std::to_wstring(Current.Battery) + L"%" });
    return Readings;
}

bool IsTaskbarLight()
{
    DWORD Light = 0;
    DWORD Size = sizeof(Light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &Light, &Size);
    return Light != 0;
}

struct Surface
{
    HDC Context;
    DWORD* Pixels;
    int Width;
    int Height;
    int Dpi;

    int Scale(int Value) const { return MulDiv(Value, Dpi, 96); }
};

// Draws text the same way as the clock of the taskbar.
class TextPainter
{
public:
    bool Begin(const Surface& Target)
    {
        if (!Fonts && FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(Fonts.GetAddressOf())))) return false;
        if (!Canvas)
        {
            Microsoft::WRL::ComPtr<ID2D1Factory> Factory;
            const auto Properties = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96, 96);
            if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, IID_PPV_ARGS(&Factory))) || FAILED(Factory->CreateDCRenderTarget(&Properties, &Canvas))) return false;
            Canvas->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        }
        const RECT Area = { 0, 0, Target.Width, Target.Height };
        if (FAILED(Canvas->BindDC(Target.Context, &Area))) return false;
        Canvas->BeginDraw();
        return true;
    }

    // Trim long text with an ellipsis.
    void Draw(const std::wstring& Text, const RECT& Area, int Size, COLORREF Color, float Opacity, const wchar_t* Font = TextFont, bool AtLeft = false)
    {
        Microsoft::WRL::ComPtr<IDWriteTextFormat> Format;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> Brush;
        if (FAILED(Fonts->CreateTextFormat(Font, nullptr, DWRITE_FONT_WEIGHT_NORMAL, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, static_cast<float>(Size), L"", &Format)) ||
            FAILED(Canvas->CreateSolidColorBrush(D2D1::ColorF(GetRValue(Color) / 255.0f, GetGValue(Color) / 255.0f, GetBValue(Color) / 255.0f, Opacity), &Brush))) return;
        Microsoft::WRL::ComPtr<IDWriteInlineObject> Dots;
        const DWRITE_TRIMMING Trimming = { DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0 };
        if (AtLeft && SUCCEEDED(Fonts->CreateEllipsisTrimmingSign(Format.Get(), &Dots))) Format->SetTrimming(&Trimming, Dots.Get());
        Format->SetTextAlignment(AtLeft ? DWRITE_TEXT_ALIGNMENT_LEADING : DWRITE_TEXT_ALIGNMENT_CENTER);
        Format->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
        Format->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
        Canvas->DrawText(Text.c_str(), static_cast<UINT32>(Text.size()), Format.Get(), D2D1::RectF(static_cast<float>(Area.left), static_cast<float>(Area.top), static_cast<float>(Area.right), static_cast<float>(Area.bottom)), Brush.Get());
    }

    void DrawDashes(const RECT& Area, float Radius, COLORREF Color)
    {
        Microsoft::WRL::ComPtr<ID2D1Factory> Factory;
        Microsoft::WRL::ComPtr<ID2D1StrokeStyle> Dashes;
        Microsoft::WRL::ComPtr<ID2D1SolidColorBrush> Brush;
        Canvas->GetFactory(&Factory);
        const auto Style = D2D1::StrokeStyleProperties(D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_CAP_STYLE_FLAT, D2D1_LINE_JOIN_ROUND, 10, D2D1_DASH_STYLE_DASH);
        if (FAILED(Factory->CreateStrokeStyle(Style, nullptr, 0, &Dashes)) || FAILED(Canvas->CreateSolidColorBrush(D2D1::ColorF(GetRValue(Color) / 255.0f, GetGValue(Color) / 255.0f, GetBValue(Color) / 255.0f), &Brush))) return;
        const auto Border = D2D1::RectF(Area.left + 0.75f, Area.top + 0.75f, Area.right - 0.75f, Area.bottom - 0.75f);
        Canvas->DrawRoundedRectangle(D2D1::RoundedRect(Border, Radius, Radius), Brush.Get(), 1.5f, Dashes.Get());
    }

    void End() { if (Canvas->EndDraw() == D2DERR_RECREATE_TARGET) Canvas.Reset(); }

private:
    Microsoft::WRL::ComPtr<IDWriteFactory> Fonts;
    Microsoft::WRL::ComPtr<ID2D1DCRenderTarget> Canvas;
};

// Used only by the drawing thread, which must release it before it ends. Later the graphics driver can block.
std::unique_ptr<TextPainter> StripPainter;

void DrawStrip(const Surface& Target, const std::vector<Reading>& Readings, int Start, bool Vertical)
{
    if (!StripPainter) StripPainter = std::make_unique<TextPainter>();
    TextPainter& Painter = *StripPainter;
    if (!Painter.Begin(Target)) return;
    const COLORREF Color = IsTaskbarLight() ? RGB(0, 0, 0) : RGB(255, 255, 255);
    const int Step = Target.Scale(Vertical ? CellHeight : CellWidth);
    for (size_t Index = 0; Index < Readings.size(); Index++)
    {
        const int Offset = Start + static_cast<int>(Index) * Step;
        const int Left = Vertical ? 0 : Offset;
        const int Right = Vertical ? Target.Width : Offset + Step;
        const int Middle = Vertical ? Offset + Step / 2 : Target.Height / 2;
        Painter.Draw(Readings[Index].Label, { Left, Middle - Target.Scale(15), Right, Middle - Target.Scale(1) }, Target.Scale(10), Color, 0.62f);
        Painter.Draw(Readings[Index].Value, { Left, Middle - Target.Scale(1), Right, Middle + Target.Scale(15) }, Target.Scale(12), Color, 1);
    }
    Painter.End();
}

void FillRound(const Surface& Target, const RECT& Area, double Radius, COLORREF Color, double Opacity)
{
    const double MiddleX = (Area.left + Area.right) / 2.0;
    const double MiddleY = (Area.top + Area.bottom) / 2.0;
    const double InnerX = (Area.right - Area.left) / 2.0 - Radius;
    const double InnerY = (Area.bottom - Area.top) / 2.0 - Radius;
    for (int Y = std::max(0L, Area.top); Y < std::min<long>(Area.bottom, Target.Height); Y++)
    {
        for (int X = std::max(0L, Area.left); X < std::min<long>(Area.right, Target.Width); X++)
        {
            const double Distance = std::hypot(std::max(0.0, std::abs(X + 0.5 - MiddleX) - InnerX), std::max(0.0, std::abs(Y + 0.5 - MiddleY) - InnerY));
            const double Coverage = std::clamp(Radius + 0.5 - Distance, 0.0, 1.0);
            if (Coverage > 0) Blend(Target.Pixels[Y * Target.Width + X], Color, Coverage * Opacity);
        }
    }
}

// Marks a button the way Windows marks running apps. Side taskbars have the mark at the left of the button.
void DrawMark(const Surface& Target, const RECT& Button, bool Vertical, AppState State)
{
    if (State == AppState::Closed) return;
    const bool Light = IsTaskbarLight();
    const COLORREF Text = Light ? RGB(0, 0, 0) : RGB(255, 255, 255);
    const bool Small = (Vertical ? Button.bottom - Button.top : Button.right - Button.left) < Target.Scale(40);
    const bool Wide = State != AppState::Running;
    if (Wide)
    {
        const int Inset = Target.Scale(Small ? 2 : 4);
        const int Side = Target.Scale(4);
        const RECT Plate = Vertical ? RECT{ Button.left + Side, Button.top + Inset, Button.right - Side, Button.bottom - Inset } : RECT{ Button.left + Inset, Button.top + Side, Button.right - Inset, Button.bottom - Side };
        if (State == AppState::Attention) FillRound(Target, Plate, Target.Scale(4), AttentionPlate, 0.25);
        else FillRound(Target, Plate, Target.Scale(4), Text, Light ? 0.04 : 0.06);
    }
    const int Length = Target.Scale(State == AppState::Attention ? 20 : Wide ? (Small ? 11 : 16) : Small ? 4 : 6);
    const int Thick = Target.Scale(3);
    const int Gap = Target.Scale(5);
    const int Middle = Vertical ? (Button.top + Button.bottom - Length) / 2 : (Button.left + Button.right - Length) / 2;
    const RECT Mark = Vertical ? RECT{ Button.left + Gap, Middle, Button.left + Gap + Thick, Middle + Length } : RECT{ Middle, Button.bottom - Gap - Thick, Middle + Length, Button.bottom - Gap };
    FillRound(Target, Mark, Thick / 2.0, State == AppState::Active ? GetAccentColor(Light) : State == AppState::Attention ? AttentionColor : Text, Wide ? 1 : 0.55);
}

AppState FindState(int Id)
{
    const std::lock_guard Guard(Lock);
    for (const FolderMark& Mark : Marks) if (Mark.Id == Id) return Mark.State;
    return AppState::Closed;
}

std::vector<DWORD> DrawTileIcon(const FolderTile& Folder, int Size)
{
    const bool Light = IsTaskbarLight();
    return Folder.Paint ? Folder.Paint(Size) : DrawFolderIcon(Folder.Icons, Size, { Light ? RGB(0, 0, 0) : RGB(255, 255, 255), 0.2, GetAccentColor(Light) });
}

// Whether a taskbar uses the smaller icons.
bool HasSmallButtons(HWND Taskbar, int Dpi)
{
    const std::lock_guard Guard(Lock);
    const auto Length = ButtonLengths.find(Taskbar);
    return Length != ButtonLengths.end() && Length->second < MulDiv(40, Dpi, 96);
}

void DrawPixels(const Surface& Target, const std::vector<DWORD>& Icon, int Left, int Top, int Size)
{
    for (int Y = std::max(0, -Top); Y < Size && Top + Y < Target.Height; Y++)
    {
        for (int X = std::max(0, -Left); X < Size && Left + X < Target.Width; X++)
        {
            const DWORD Pixel = Icon[static_cast<size_t>(Y) * Size + X];
            DWORD& Below = Target.Pixels[(Top + Y) * Target.Width + Left + X];
            const DWORD Rest = 255 - (Pixel >> 24);
            DWORD Result = 0;
            for (int Shift = 0; Shift < 32; Shift += 8) Result |= std::min(255ul, ((Pixel >> Shift) & 0xFF) + ((Below >> Shift) & 0xFF) * Rest / 255) << Shift;
            Below = Result;
        }
    }
}

void DrawTile(Tile& Entry, int Dpi)
{
    const bool Small = HasSmallButtons(GetParent(Entry.Window), Dpi);
    const int Width = Entry.Area.right - Entry.Area.left;
    const int Height = Entry.Area.bottom - Entry.Area.top;
    const bool Hover = HoverTile == Entry.Window;
    const bool Light = IsTaskbarLight();
    const AppState State = FindState(Entry.Folder.Id);
    const std::wstring Content = std::to_wstring(Width) + L"," + std::to_wstring(Height) + L"," + std::to_wstring(Hover) + std::to_wstring(Light) + std::to_wstring(Small) + std::to_wstring(static_cast<int>(State));
    if (Content == Entry.Drawn) return;

    BITMAPINFO Bits = {};
    Bits.bmiHeader = { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB };
    Surface Target = { CreateCompatibleDC(nullptr), nullptr, Width, Height, Dpi };
    if (HBITMAP Bitmap = CreateDIBSection(Target.Context, &Bits, DIB_RGB_COLORS, reinterpret_cast<void**>(&Target.Pixels), nullptr, 0))
    {
        const int Size = std::min({ Target.Scale(Small ? SmallTileSize : TileSize), Width - 2, Height - 2 });
        const int Left = (Width - Size) / 2;
        const int Top = (Height - Size) / 2;
        // An almost transparent pixel still receives the mouse.
        std::fill_n(Target.Pixels, static_cast<size_t>(Width) * Height, 0x01000000);
        if (Hover) FillRound(Target, { Target.Scale(4), Target.Scale(Small ? 2 : 4), Width - Target.Scale(4), Height - Target.Scale(Small ? 2 : 4) }, Target.Scale(4), Light ? RGB(0, 0, 0) : RGB(255, 255, 255), 0.08);
        const std::vector<DWORD> Icon = DrawTileIcon(Entry.Folder, Size);
        DrawPixels(Target, Icon, Left, Top, Size);
        DrawMark(Target, { 0, 0, Width, Height }, Width > Height, State);
        HGDIOBJ Old = SelectObject(Target.Context, Bitmap);
        POINT Source = {};
        SIZE Extent = { Width, Height };
        BLENDFUNCTION Function = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        if (UpdateLayeredWindow(Entry.Window, nullptr, nullptr, &Extent, Target.Context, &Source, 0, &Function, ULW_ALPHA)) Entry.Drawn = Content;
        SelectObject(Target.Context, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Target.Context);
}

void DrawTile(HWND Window)
{
    for (auto& [Taskbar, Entries] : Tiles) for (Tile& Entry : Entries) if (Entry.Window == Window) DrawTile(Entry, static_cast<int>(GetDpiForWindow(Taskbar)));
}

void SendTileMessage(HWND Window, FolderClick Click)
{
    const std::lock_guard Guard(Lock);
    AllowSetForegroundWindow(GetCurrentProcessId());
    PostMessageW(FolderOwner, FolderMessage, MAKEWPARAM(GetWindowLongPtrW(Window, GWLP_USERDATA), Click), reinterpret_cast<LPARAM>(Window));
}

// The tile follows the mouse along the taskbar, like a button of Windows. Windows pins the folder where the user drops it.
void DragTile(HWND Window)
{
    std::wstring Link;
    RECT Area = {};
    for (const auto& [Parent, Entries] : Tiles)
    {
        for (const Tile& Entry : Entries)
        {
            if (Entry.Window != Window) continue;
            Link = Entry.Folder.Link;
            Area = Entry.Area;
        }
    }
    if (Link.empty()) return;
    HWND Taskbar = GetParent(Window);
    RECT Client;
    GetClientRect(Taskbar, &Client);
    const bool Vertical = Client.bottom > Client.right;
    const POINT Grip = PressPoint;
    const LONG Style = GetWindowLongW(Window, GWL_EXSTYLE);
    DraggedTile = Window;
    // Pass the mouse on to the taskbar below.
    SetWindowLongW(Window, GWL_EXSTYLE, Style | WS_EX_TRANSPARENT);
    SetWindowPos(Window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    const bool Dropped = DragToTaskbar(Link, [&](POINT Cursor)
    {
        ScreenToClient(Taskbar, &Cursor);
        const int Left = Vertical ? 0 : std::clamp<int>(Cursor.x - Grip.x, 0, Client.right - (Area.right - Area.left));
        const int Top = Vertical ? std::clamp<int>(Cursor.y - Grip.y, 0, Client.bottom - (Area.bottom - Area.top)) : 0;
        SetWindowPos(Window, nullptr, Left, Top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    });
    SetWindowLongW(Window, GWL_EXSTYLE, Style);
    DraggedTile = nullptr;
    HoverTile = nullptr;
    // The tile waits at its new place until Windows shows the button.
    DropEnd = Dropped ? GetTickCount64() + DropTime : 0;
    for (auto& [Parent, Entries] : Tiles)
    {
        for (Tile& Entry : Entries) if (Entry.Window == Window) Entry.Area = {};
    }
    PostThreadMessageW(GetCurrentThreadId(), RefreshMessage, 0, 0);
}

LRESULT CALLBACK TileProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    switch (Message)
    {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_LBUTTONDOWN:
        Pressed = true;
        PressPoint = { GET_X_LPARAM(LParam), GET_Y_LPARAM(LParam) };
        SetCapture(Window);
        return 0;

    case WM_MOUSEMOVE:
        if (Pressed && std::max(std::abs(GET_X_LPARAM(LParam) - PressPoint.x), std::abs(GET_Y_LPARAM(LParam) - PressPoint.y)) > DragDistance)
        {
            Pressed = false;
            ReleaseCapture();
            DragTile(Window);
            return 0;
        }
        if (HoverTile != Window)
        {
            HoverTile = Window;
            TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, Window, 0 };
            TrackMouseEvent(&Track);
            DrawTile(Window);
        }
        return 0;

    case WM_MOUSELEAVE:
        if (HoverTile == Window) HoverTile = nullptr;
        DrawTile(Window);
        return 0;

    case WM_LBUTTONUP:
        if (GetCapture() == Window) ReleaseCapture();
        if (Pressed) SendTileMessage(Window, FolderClick::Open);
        Pressed = false;
        return 0;

    case WM_MBUTTONUP:
        SendTileMessage(Window, FolderClick::New);
        return 0;

    case WM_RBUTTONUP:
        SendTileMessage(Window, FolderClick::Menu);
        return 0;

    case WM_DESTROY:
        RevokeDragDrop(Window);
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

// Gets the areas of the cover with the texts, the pause button and the skip button.
std::vector<RECT> GetMediaParts(int Width, int Height, bool Vertical, int Dpi)
{
    if (Vertical)
    {
        const int Cell = Height / 3;
        return { { 0, 0, Width, Cell }, { 0, Cell, Width, 2 * Cell }, { 0, 2 * Cell, Width, Height } };
    }
    const int Button = MulDiv(MediaButton, Dpi, 96);
    return { { 0, 0, Width - 2 * Button, Height }, { Width - 2 * Button, 0, Width - Button, Height }, { Width - Button, 0, Width, Height } };
}

// Draws the cover in a smaller size. Each pixel is the average of the ones below it.
void DrawCover(const Surface& Target, const std::vector<DWORD>& Cover, int Left, int Top, int Size)
{
    std::vector<DWORD> Small(static_cast<size_t>(Size) * Size);
    for (int Y = 0; Y < Size; Y++)
    {
        for (int X = 0; X < Size; X++)
        {
            const int FirstX = X * CoverSize / Size;
            const int FirstY = Y * CoverSize / Size;
            const int LastX = std::max(FirstX + 1, (X + 1) * CoverSize / Size);
            const int LastY = std::max(FirstY + 1, (Y + 1) * CoverSize / Size);
            DWORD Sums[4] = {};
            for (int SourceY = FirstY; SourceY < LastY; SourceY++)
            {
                for (int SourceX = FirstX; SourceX < LastX; SourceX++)
                {
                    for (int Part = 0; Part < 4; Part++) Sums[Part] += (Cover[static_cast<size_t>(SourceY) * CoverSize + SourceX] >> (Part * 8)) & 0xFF;
                }
            }
            const DWORD Count = static_cast<DWORD>((LastX - FirstX) * (LastY - FirstY));
            for (int Part = 0; Part < 4; Part++) Small[static_cast<size_t>(Y) * Size + X] |= Sums[Part] / Count << (Part * 8);
        }
    }
    RoundCorners(Small, Size);
    for (int Y = std::max(0, -Top); Y < Size && Top + Y < Target.Height; Y++)
    {
        for (int X = std::max(0, -Left); X < Size && Left + X < Target.Width; X++)
        {
            const DWORD Pixel = Small[static_cast<size_t>(Y) * Size + X];
            DWORD& Below = Target.Pixels[(Top + Y) * Target.Width + Left + X];
            if (Pixel >> 24) Below = Pixel;
        }
    }
}

// Draws a tile again when its content changed. Paint fills pixels and Write adds text.
template <typename PaintFunction, typename WriteFunction>
void DrawBarTile(BarTile& Entry, int Dpi, std::wstring Content, PaintFunction Paint, WriteFunction Write)
{
    const int Width = Entry.Area.right - Entry.Area.left;
    const int Height = Entry.Area.bottom - Entry.Area.top;
    Content += L"," + std::to_wstring(Width) + L"," + std::to_wstring(Height) + L"," + std::to_wstring(Entry.Hover) + std::to_wstring(IsTaskbarLight());
    if (Width <= 0 || Height <= 0 || Content == Entry.Drawn) return;

    BITMAPINFO Bits = {};
    Bits.bmiHeader = { sizeof(BITMAPINFOHEADER), Width, -Height, 1, 32, BI_RGB };
    Surface Target = { CreateCompatibleDC(nullptr), nullptr, Width, Height, Dpi };
    if (HBITMAP Bitmap = CreateDIBSection(Target.Context, &Bits, DIB_RGB_COLORS, reinterpret_cast<void**>(&Target.Pixels), nullptr, 0))
    {
        // An almost transparent pixel still receives the mouse.
        std::fill_n(Target.Pixels, static_cast<size_t>(Width) * Height, 0x01000000);
        Paint(Target);
        HGDIOBJ Old = SelectObject(Target.Context, Bitmap);
        if (!StripPainter) StripPainter = std::make_unique<TextPainter>();
        if (StripPainter->Begin(Target))
        {
            Write(Target, *StripPainter);
            StripPainter->End();
        }
        POINT Source = {};
        SIZE Extent = { Width, Height };
        BLENDFUNCTION Function = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        if (UpdateLayeredWindow(Entry.Window, nullptr, nullptr, &Extent, Target.Context, &Source, 0, &Function, ULW_ALPHA)) Entry.Drawn = Content;
        SelectObject(Target.Context, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Target.Context);
}

// Gets the part of a tile that shows a plate, without the free edge at its sides.
RECT GetPlate(const BarTile& Entry, const Surface& Target)
{
    const int Gap = Target.Scale(4);
    return Entry.Vertical ? RECT{ Gap, 0, Target.Width - Gap, Target.Height } : RECT{ 0, Gap, Target.Width, Target.Height - Gap };
}

void DrawMedia(BarTile& Entry, int Dpi)
{
    MediaState State;
    {
        const std::lock_guard Guard(Lock);
        State = Media;
    }
    if (State.Cover != Entry.Cover) Entry.Drawn.clear();
    Entry.Cover = State.Cover;
    const bool Light = IsTaskbarLight();
    const COLORREF Color = Light ? RGB(0, 0, 0) : RGB(255, 255, 255);
    const std::vector<RECT> Parts = GetMediaParts(Entry.Area.right - Entry.Area.left, Entry.Area.bottom - Entry.Area.top, Entry.Vertical, Dpi);
    const auto FindCover = [&](const Surface& Target)
    {
        const int Size = std::min({ Target.Scale(MediaCover), Target.Width - 2, Target.Height - 2 });
        const int Left = Entry.Vertical ? (Target.Width - Size) / 2 : Target.Scale(6);
        const int Top = ((Entry.Vertical ? Parts[0].bottom : static_cast<long>(Target.Height)) - Size) / 2;
        return RECT{ Left, Top, Left + Size, Top + Size };
    };
    const std::wstring Content = std::to_wstring(State.Playing) + std::to_wstring(State.CanPause) + std::to_wstring(State.CanGoNext) + State.Title + L"\n" + State.Artist;
    DrawBarTile(Entry, Dpi, Content, [&](const Surface& Target)
    {
        const RECT Plate = GetPlate(Entry, Target);
        FillRound(Target, Plate, Target.Scale(4), Color, Light ? 0.04 : 0.06);
        if (Entry.Hover >= 0)
        {
            RECT Area = Parts[static_cast<size_t>(Entry.Hover)];
            IntersectRect(&Area, &Area, &Plate);
            FillRound(Target, Area, Target.Scale(4), Color, 0.08);
        }
        const RECT Cover = FindCover(Target);
        if (State.Cover) DrawCover(Target, *State.Cover, Cover.left, Cover.top, Cover.right - Cover.left);
    },
    [&](const Surface& Target, TextPainter& Painter)
    {
        const RECT Cover = FindCover(Target);
        if (!State.Cover) Painter.Draw(L"\uE8D6", Cover, Target.Scale(16), Color, 0.8f, IconFont);
        if (!Entry.Vertical)
        {
            const int Left = Cover.right + Target.Scale(8);
            const int Right = Parts[0].right - Target.Scale(2);
            const int Middle = Target.Height / 2;
            const bool Single = State.Artist.empty() || Target.Height < Target.Scale(40);
            Painter.Draw(State.Title, { Left, Middle - Target.Scale(Single ? 8 : 16), Right, Middle + Target.Scale(Single ? 8 : 0) }, Target.Scale(12), Color, 1, TextFont, true);
            if (!Single) Painter.Draw(State.Artist, { Left, Middle, Right, Middle + Target.Scale(15) }, Target.Scale(11), Color, 0.7f, TextFont, true);
        }
        Painter.Draw(State.Playing ? L"\uE769" : L"\uE768", Parts[1], Target.Scale(14), Color, State.CanPause ? 1 : 0.36f, IconFont);
        Painter.Draw(L"\uE893", Parts[2], Target.Scale(14), Color, State.CanGoNext ? 1 : 0.36f, IconFont);
    });
}

// Gets the areas of the arrow and of the signs, which are one button.
std::vector<RECT> GetTrayParts(int Width, int Height, bool Vertical, int Dpi)
{
    const int Split = MulDiv(Vertical ? TrayCell : TrayArrow, Dpi, 96);
    if (Vertical) return { { 0, 0, Width, Split }, { 0, Split, Width, Height } };
    return { { 0, 0, Split, Height }, { Split, 0, Width, Height } };
}

void DrawTray(BarTile& Entry, int Dpi)
{
    const COLORREF Color = IsTaskbarLight() ? RGB(0, 0, 0) : RGB(255, 255, 255);
    const std::vector<RECT> Parts = GetTrayParts(Entry.Area.right - Entry.Area.left, Entry.Area.bottom - Entry.Area.top, Entry.Vertical, Dpi);
    DrawBarTile(Entry, Dpi, TrayGlyphs, [&](const Surface& Target)
    {
        if (Entry.Hover < 0) return;
        RECT Area = Parts[static_cast<size_t>(Entry.Hover)];
        const RECT Plate = GetPlate(Entry, Target);
        IntersectRect(&Area, &Area, &Plate);
        FillRound(Target, Area, Target.Scale(4), Color, 0.08);
    },
    [&](const Surface& Target, TextPainter& Painter)
    {
        // The arrow points away from the edge of the display, like the one of Windows.
        Painter.Draw(Entry.Vertical ? (Entry.TopOrRight ? L"\uE76B" : L"\uE76C") : (Entry.TopOrRight ? L"\uE70D" : L"\uE70E"), Parts[0], Target.Scale(12), Color, 1, IconFont);
        const int Sign = Target.Scale(Entry.Vertical ? TrayCell : TraySign);
        RECT Area = Parts[1];
        if (!Entry.Vertical) Area.left += Target.Scale(4);
        for (const wchar_t Glyph : TrayGlyphs)
        {
            if (Entry.Vertical) Area.bottom = Area.top + Sign;
            else Area.right = Area.left + Sign;
            Painter.Draw(std::wstring(1, Glyph), Area, Target.Scale(16), Color, 1, IconFont);
            OffsetRect(&Area, Entry.Vertical ? 0 : Sign, Entry.Vertical ? Sign : 0);
        }
    });
}

void DrawShelf(BarTile& Entry, int Dpi)
{
    const bool Light = IsTaskbarLight();
    const COLORREF Color = Light ? RGB(0, 0, 0) : RGB(255, 255, 255);
    const COLORREF Accent = GetAccentColor(Light);
    const std::vector<RECT> Parts = GetShelfParts({ Entry.Area.right - Entry.Area.left, Entry.Area.bottom - Entry.Area.top }, Entry.Vertical, Entry.Cell);
    const size_t Count = std::min(Parts.size(), Entry.Shelf.Icons.size());
    const bool Slot = Entry.Shelf.Slot && !Parts.empty();
    const bool Small = Entry.Cell < MulDiv(40, Dpi, 96);
    std::wstring Content = std::to_wstring(Slot) + std::to_wstring(Entry.Shelf.Over) + L"," + std::to_wstring(Accent) + L"," + std::to_wstring(Entry.Cell);
    for (const ShelfIcon& Item : Entry.Shelf.Icons) Content += L"," + std::to_wstring(reinterpret_cast<UINT_PTR>(Item.Window));
    const auto GetSquare = [&](const Surface& Target, RECT Area)
    {
        InflateRect(&Area, -Target.Scale(Entry.Vertical ? 4 : Small ? 1 : 2), -Target.Scale(Entry.Vertical ? (Small ? 1 : 2) : 4));
        return Area;
    };
    const auto GetIconArea = [&](const Surface& Target, const RECT& Area)
    {
        const int Size = std::min<int>({ Target.Scale(Small ? SmallTileSize : TileSize), Target.Width - 2, Target.Height - 2 });
        const long Left = (Area.left + Area.right - Size) / 2;
        const long Top = (Area.top + Area.bottom - Size) / 2;
        return RECT{ Left, Top, Left + Size, Top + Size };
    };
    std::vector<size_t> Missing;
    DrawBarTile(Entry, Dpi, Content, [&](const Surface& Target)
    {
        const int Line = Target.Scale(ShelfLine);
        const int Middle = Target.Scale(ShelfGap) / 2;
        const int Thick = std::max(1, Target.Scale(1));
        const int Start = ((Entry.Vertical ? Target.Width : Target.Height) - Line) / 2;
        FillRound(Target, Entry.Vertical ? RECT{ Start, Middle, Start + Line, Middle + Thick } : RECT{ Middle, Start, Middle + Thick, Start + Line }, 0, Color, 0.2);
        for (size_t Index = 0; Index < Count; Index++)
        {
            const RECT Place = GetIconArea(Target, Parts[Index]);
            const int Size = Place.right - Place.left;
            FillRound(Target, GetSquare(Target, Parts[Index]), Target.Scale(4), Color, Entry.Hover == static_cast<int>(Index) ? 0.14 : Light ? 0.04 : 0.06);
            const std::vector<DWORD> Icon = Entry.Shelf.Icons[Index].Paint(Size);
            if (Icon.size() == static_cast<size_t>(Size) * Size) DrawPixels(Target, Icon, Place.left, Place.top, Size);
            else Missing.push_back(Index);
        }
        if (Slot) FillRound(Target, GetSquare(Target, Parts.back()), Target.Scale(4), Accent, Entry.Shelf.Over ? 0.45 : 0.2);
    },
    [&](const Surface& Target, TextPainter& Painter)
    {
        for (const size_t Index : Missing) Painter.Draw(L"\uE737", Parts[Index], Target.Scale(16), Color, 1, IconFont);
        if (!Slot) return;
        Painter.DrawDashes(GetSquare(Target, Parts.back()), static_cast<float>(Target.Scale(4)), Accent);
        Painter.Draw(L"\uE710", Parts.back(), Target.Scale(14), Accent, 1, IconFont);
    });
}

void DrawTile(BarTile& Entry, int Dpi)
{
    switch (Entry.Kind)
    {
    case BarKind::Media: DrawMedia(Entry, Dpi); break;
    case BarKind::Tray: DrawTray(Entry, Dpi); break;
    case BarKind::Shelf: DrawShelf(Entry, Dpi); break;
    }
}

LRESULT CALLBACK BarTileProcedure(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
    const auto IsHere = [&](const auto& Item) { return Item.second.Window == Window; };
    std::pair<const HWND, BarTile>* Found = nullptr;
    for (auto* All : { &MediaTiles, &TrayTiles, &ShelfTiles }) if (const auto Item = std::find_if(All->begin(), All->end(), IsHere); Item != All->end()) Found = &*Item;
    if (!Found) return DefWindowProcW(Window, Message, WParam, LParam);
    BarTile& Entry = Found->second;
    const int Dpi = static_cast<int>(GetDpiForWindow(Found->first));
    const auto FindPart = [&]
    {
        const POINT Point = { GET_X_LPARAM(LParam), GET_Y_LPARAM(LParam) };
        const SIZE Size = { Entry.Area.right - Entry.Area.left, Entry.Area.bottom - Entry.Area.top };
        const std::vector<RECT> Parts = Entry.Kind == BarKind::Shelf ? GetShelfParts(Size, Entry.Vertical, Entry.Cell) : (Entry.Kind == BarKind::Tray ? GetTrayParts : GetMediaParts)(Size.cx, Size.cy, Entry.Vertical, Dpi);
        for (size_t Index = 0; Index < Parts.size(); Index++) if (PtInRect(&Parts[Index], Point)) return static_cast<int>(Index);
        return -1;
    };
    const auto Send = [&](WPARAM Value)
    {
        const std::lock_guard Guard(Lock);
        const std::pair<HWND, UINT> Targets[] = { { MediaOwner, MediaMessage }, { TrayOwner, TrayMessage }, { ShelfOwner, ShelfMessage } };
        const auto [Owner, OwnMessage] = Targets[static_cast<size_t>(Entry.Kind)];
        PostMessageW(Owner, OwnMessage, Value, reinterpret_cast<LPARAM>(Window));
    };
    switch (Message)
    {
    case WM_MOUSEACTIVATE:
        return MA_NOACTIVATE;

    case WM_MOUSEMOVE:
        if (const int Part = FindPart(); Part != Entry.Hover)
        {
            Entry.Hover = Part;
            TRACKMOUSEEVENT Track = { sizeof(Track), TME_LEAVE, Window, 0 };
            TrackMouseEvent(&Track);
            DrawTile(Entry, Dpi);
        }
        return 0;

    case WM_MOUSELEAVE:
        Entry.Hover = -1;
        DrawTile(Entry, Dpi);
        return 0;

    case WM_LBUTTONUP:
        if (const int Part = FindPart(); Part >= 0)
        {
            AllowSetForegroundWindow(GetCurrentProcessId());
            if (Entry.Kind != BarKind::Shelf) Send(static_cast<WPARAM>(Part));
            else if (static_cast<size_t>(Part) < Entry.Shelf.Icons.size()) Send(reinterpret_cast<WPARAM>(Entry.Shelf.Icons[static_cast<size_t>(Part)].Window));
        }
        return 0;

    case WM_MOUSEWHEEL:
        if (Entry.Kind != BarKind::Tray) break;
        // Touchpads send small parts of a wheel step.
        WheelRemainder += GET_WHEEL_DELTA_WPARAM(WParam);
        if (const int Steps = WheelRemainder / WHEEL_DELTA)
        {
            WheelRemainder %= WHEEL_DELTA;
            Send(MAKEWPARAM(TrayPart::Scroll, Steps));
        }
        return 0;
    }
    return DefWindowProcW(Window, Message, WParam, LParam);
}

// Gets the filled part of the light, or -1 when it is off.
double GetLightLevel(const OverlayStyle& Style, HMONITOR Monitor, ULONGLONG Start, ULONGLONG End)
{
    const ULONGLONG Now = GetTickCount64();
    if (End > Start) return Now < End ? static_cast<double>(End - Now) / static_cast<double>(End - Start) : 0;
    SYSTEMTIME Time;
    switch (Style.Light)
    {
    case LightActive: return Monitor == ActiveMonitor ? 1 : -1;
    case LightCpu: return Current.Cpu;
    case LightMemory: return Current.Memory;
    case LightDay:
        GetLocalTime(&Time);
        return (Time.wHour * 60 + Time.wMinute) / 1440.0;
    default: return -1;
    }
}

// Finds room for the folders, right after the icons, and for the status strip at the other end.
std::pair<int, int> FindSpace(HWND Taskbar, int Length, int Needed, int Dpi)
{
    const std::lock_guard Guard(Lock);
    const auto Entry = UsedSpace.find(Taskbar);
    if (Entry == UsedSpace.end()) return { -1, -1 };
    auto Used = Entry->second;
    Used.push_back({ Length - MulDiv(EndMargin, Dpi, 96), Length });
    return FindFreeSpace(Used, Length, Needed);
}

void RemoveTiles(HWND Taskbar)
{
    for (const Tile& Entry : Tiles[Taskbar]) DestroyWindow(Entry.Window);
    Tiles.erase(Taskbar);
}

bool HasSameTiles(const std::vector<Tile>& Entries, const std::vector<FolderTile>& Wanted)
{
    return std::equal(Entries.begin(), Entries.end(), Wanted.begin(), Wanted.end(), [](const Tile& Entry, const FolderTile& Folder)
    {
        return Entry.Folder.Id == Folder.Id && Entry.Folder.Name == Folder.Name && !Entry.Folder.Paint == !Folder.Paint;
    });
}

// Returns the length that the folders use.
int UpdateTiles(HWND Taskbar, const std::vector<FolderTile>& Wanted, bool Vertical, const RECT& Client, int Dpi)
{
    if (Wanted.empty())
    {
        if (Tiles.count(Taskbar)) RemoveTiles(Taskbar);
        return 0;
    }
    int Step = MulDiv(TileLength, Dpi, 96);
    {
        // The tiles are as long as the buttons of Windows.
        const std::lock_guard Guard(Lock);
        if (const auto Known = ButtonLengths.find(Taskbar); Known != ButtonLengths.end()) Step = Known->second;
    }
    const int Margin = MulDiv(TileMargin, Dpi, 96);
    const int Length = Vertical ? Client.bottom : Client.right;
    const int Total = static_cast<int>(Wanted.size()) * Step + 2 * Margin;
    const int Start = FindSpace(Taskbar, Length, Total, Dpi).first;
    auto& Entries = Tiles[Taskbar];
    if (Entries.empty())
    {
        for (const FolderTile& Folder : Wanted)
        {
            HWND Window = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY, FolderTileClass, Folder.Name.c_str(), WS_CHILD, 0, 0, 0, 0, Taskbar, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!Window) continue;
            SetWindowLongPtrW(Window, GWLP_USERDATA, Folder.Id);
            Entries.push_back({ Window, Folder });
            if (!Folder.Paint) AcceptDrops(Window, [Name = Folder.Name] { return L"Add to " + Name; }, [Id = Folder.Id](const std::vector<std::wstring>& Steps)
            {
                auto Copy = std::make_unique<std::vector<std::wstring>>(Steps);
                const std::lock_guard Guard(Lock);
                if (PostMessageW(FolderOwner, DropMessage, static_cast<WPARAM>(Id), reinterpret_cast<LPARAM>(Copy.get()))) Copy.release();
            });
        }
    }
    for (size_t Index = 0; Index < Entries.size(); Index++)
    {
        Tile& Entry = Entries[Index];
        if (Start < 0)
        {
            ShowWindow(Entry.Window, SW_HIDE);
            continue;
        }
        const int Offset = Start + Margin + static_cast<int>(Index) * Step;
        const RECT Area = Vertical ? RECT{ 0, Offset, Client.right, Offset + Step } : RECT{ Offset, 0, Offset + Step, Client.bottom };
        if (!EqualRect(&Area, &Entry.Area) || !(GetWindowLongW(Entry.Window, GWL_STYLE) & WS_VISIBLE))
        {
            Entry.Area = Area;
            SetWindowPos(Entry.Window, HWND_TOP, Area.left, Area.top, Area.right - Area.left, Area.bottom - Area.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
        DrawTile(Entry, Dpi);
    }
    return Start < 0 ? 0 : Total;
}

void RemoveBarTile(std::map<HWND, BarTile>& All, HWND Taskbar)
{
    const auto Found = All.find(Taskbar);
    if (Found == All.end()) return;
    HWND Window = Found->second.Window;
    All.erase(Found);
    DestroyWindow(Window);
}

BarTile* AddBarTile(std::map<HWND, BarTile>& All, HWND Taskbar, BarKind Kind)
{
    if (const auto Known = All.find(Taskbar); Known != All.end()) return &Known->second;
    const std::pair<const wchar_t*, const wchar_t*> Names[] = { { MediaTileClass, L"Media controls" }, { TrayTileClass, L"Tray" }, { ShelfTileClass, L"Window shelf" } };
    const auto [Class, Name] = Names[static_cast<size_t>(Kind)];
    HWND Window = CreateWindowExW(WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY, Class, Name, WS_CHILD, 0, 0, 0, 0, Taskbar, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!Window) return nullptr;
    BarTile& Entry = All[Taskbar];
    Entry.Window = Window;
    Entry.Kind = Kind;
    return &Entry;
}

void PlaceBarTile(BarTile& Entry, const RECT& Area, bool Vertical, bool TopOrRight, int Dpi)
{
    if (!EqualRect(&Area, &Entry.Area) || Entry.TopOrRight != TopOrRight)
    {
        Entry.Area = Area;
        Entry.Vertical = Vertical;
        Entry.TopOrRight = TopOrRight;
        Entry.Drawn.clear();
        SetWindowPos(Entry.Window, HWND_TOP, Area.left, Area.top, Area.right - Area.left, Area.bottom - Area.top, SWP_NOACTIVATE | SWP_SHOWWINDOW);
    }
    DrawTile(Entry, Dpi);
}

// Shows the parked windows after the folders. Returns the length that they use.
int UpdateShelfTile(HWND Taskbar, ShelfTile Wanted, bool Vertical, bool TopOrRight, const RECT& Client, int Dpi, int FolderLength)
{
    int Cell = MulDiv(TileLength, Dpi, 96);
    {
        const std::lock_guard Guard(Lock);
        if (const auto Known = ButtonLengths.find(Taskbar); Known != ButtonLengths.end()) Cell = Known->second;
    }
    const int Gap = MulDiv(ShelfGap, Dpi, 96);
    int Count = static_cast<int>(Wanted.Icons.size()) + Wanted.Slot;
    int Start = -1;
    // Without enough room, the slot goes first.
    for (; Count > 0; Count--)
    {
        Start = FindSpace(Taskbar, Vertical ? Client.bottom : Client.right, FolderLength + Gap + Count * Cell, Dpi).first;
        if (Start >= 0) break;
    }
    BarTile* Entry = Count > 0 ? AddBarTile(ShelfTiles, Taskbar, BarKind::Shelf) : nullptr;
    if (!Entry)
    {
        RemoveBarTile(ShelfTiles, Taskbar);
        return 0;
    }
    Wanted.Slot = Count > static_cast<int>(Wanted.Icons.size());
    Entry->Shelf = std::move(Wanted);
    Entry->Cell = Cell;
    // Other threads read the parts from here.
    SetWindowLongPtrW(Entry->Window, GWLP_USERDATA, MAKELONG(Cell, Entry->Shelf.Slot));
    const int Needed = Gap + Count * Cell;
    Start += FolderLength;
    PlaceBarTile(*Entry, Vertical ? RECT{ 0, Start, Client.right, Start + Needed } : RECT{ Start, 0, Start + Needed, Client.bottom }, Vertical, TopOrRight, Dpi);
    return Needed;
}

// Shows a tile at the end of the free space, before the Taken part. Returns the length that it uses.
int UpdateBarTile(std::map<HWND, BarTile>& All, HWND Taskbar, BarKind Kind, int Needed, bool Vertical, bool TopOrRight, const RECT& Client, int Dpi, int FolderLength, int Taken)
{
    const int Margin = MulDiv(StripMargin, Dpi, 96);
    const int End = Needed ? FindSpace(Taskbar, Vertical ? Client.bottom : Client.right, Needed + 2 * Margin + FolderLength + Taken, Dpi).second : -1;
    if (End < 0)
    {
        RemoveBarTile(All, Taskbar);
        return 0;
    }
    BarTile* Entry = AddBarTile(All, Taskbar, Kind);
    if (!Entry) return 0;
    // The tray sits as close to the clock as the one of Windows.
    const int Gap = Kind == BarKind::Tray ? MulDiv(TrayGap, Dpi, 96) : Margin;
    const int Start = End - Taken - Gap - Needed;
    PlaceBarTile(*Entry, Vertical ? RECT{ 0, Start, Client.right, Start + Needed } : RECT{ Start, 0, Start + Needed, Client.bottom }, Vertical, TopOrRight, Dpi);
    return Needed + Gap;
}

int GetMediaLength(bool Wanted, bool Vertical, int Dpi)
{
    const std::lock_guard Guard(Lock);
    return Wanted && Media.Active ? MulDiv(Vertical ? 3 * MediaCell : MediaCover + 16 + MediaText + 2 * MediaButton, Dpi, 96) : 0;
}

int GetTrayLength(bool Wanted, bool Vertical, int Dpi)
{
    const int Signs = static_cast<int>(TrayGlyphs.size());
    return Wanted && Signs ? MulDiv(Vertical ? (Signs + 1) * TrayCell : TrayArrow + Signs * TraySign + 8, Dpi, 96) : 0;
}

bool IsOwnWindow(HWND Window)
{
    DWORD Process = 0;
    GetWindowThreadProcessId(Window, &Process);
    return Process == GetCurrentProcessId();
}

void Draw(HWND Taskbar, Overlay& Entry, const OverlayStyle& Style, HMONITOR Monitor, ULONGLONG Start, ULONGLONG End, int FolderLength, int BarLength)
{
    RECT Client;
    RECT Area;
    MONITORINFO Info = { sizeof(Info) };
    if (!GetClientRect(Taskbar, &Client) || !GetWindowRect(Taskbar, &Area) || !GetMonitorInfoW(Monitor, &Info) || Client.right <= 0 || Client.bottom <= 0) return;
    const DWORD Edge = GetTaskbarEdge(Info.rcMonitor, Area);
    const bool Vertical = Edge == 0 || Edge == 2;
    const int Dpi = static_cast<int>(GetDpiForWindow(Taskbar));
    const int Length = Vertical ? Client.bottom : Client.right;

    const std::vector<Reading> Readings = GetReadings(Style.Strip);
    const int Needed = static_cast<int>(Readings.size()) * MulDiv(Vertical ? CellHeight : CellWidth, Dpi, 96);
    const int Margin = MulDiv(StripMargin, Dpi, 96);
    const int SpaceEnd = Readings.empty() ? -1 : FindSpace(Taskbar, Length, Needed + 2 * Margin + FolderLength + BarLength, Dpi).second;
    const int StripStart = SpaceEnd < 0 ? -1 : SpaceEnd - BarLength - Needed - Margin;
    const double Level = GetLightLevel(Style, Monitor, Start, End);
    const COLORREF Accent = GetAccentColor(false);
    const LightStyle& Look = Style.Look;
    const COLORREF TintColor = Style.Tint == TintCustom ? Style.TintColor : GetTintColor(Style.Tint);

    // Finds the pinned folders with running apps.
    std::vector<std::pair<RECT, AppState>> Buttons;
    {
        const std::lock_guard Guard(Lock);
        const auto Known = MarkAreas.find(Taskbar);
        for (const FolderMark& Mark : Marks)
        {
            if (MarksHeld || Mark.State == AppState::Closed || Known == MarkAreas.end()) continue;
            if (const auto Button = Known->second.find(Mark.Id); Button != Known->second.end()) Buttons.push_back({ Button->second, Mark.State });
        }
    }

    std::wstring Content = std::to_wstring(Client.right) + L"," + std::to_wstring(Client.bottom) + L"," + std::to_wstring(Edge) + L"," + std::to_wstring(Style.Tint) + L"," +
        std::to_wstring(Accent) + L"," + std::to_wstring(IsTaskbarLight()) + L"," + std::to_wstring(static_cast<int>(Level * Length)) + L"," + std::to_wstring(StripStart);
    for (const int Value : { Look.Paint, Look.Intensity, Look.Side, static_cast<int>(Look.Custom), static_cast<int>(TintColor) }) Content += L"," + std::to_wstring(Value);
    if (StripStart >= 0) for (const Reading& Item : Readings) Content += L"," + Item.Value;
    for (const auto& [Button, State] : Buttons)
    {
        for (const long Value : { Button.left, Button.top, Button.right, Button.bottom, static_cast<long>(State) }) Content += L"," + std::to_wstring(Value);
    }
    if (Content == Entry.Drawn) return;

    BITMAPINFO Bits = {};
    Bits.bmiHeader = { sizeof(BITMAPINFOHEADER), Client.right, -Client.bottom, 1, 32, BI_RGB };
    Surface Target = { CreateCompatibleDC(nullptr), nullptr, Client.right, Client.bottom, Dpi };
    HBITMAP Bitmap = CreateDIBSection(Target.Context, &Bits, DIB_RGB_COLORS, reinterpret_cast<void**>(&Target.Pixels), nullptr, 0);
    if (Bitmap)
    {
        if (Style.Tint != TintOff) for (int Index = 0; Index < Target.Width * Target.Height; Index++) Blend(Target.Pixels[Index], TintColor, 0.22);
        if (Level >= 0) DrawLight({ Target.Pixels, Target.Width, Target.Height, Dpi / 96.0, Edge }, Level, Look);
        for (const auto& [Button, State] : Buttons) DrawMark(Target, Button, Vertical, State);
        HGDIOBJ Old = SelectObject(Target.Context, Bitmap);
        if (StripStart >= 0) DrawStrip(Target, Readings, StripStart, Vertical);
        SetWindowPos(Entry.Window, HWND_TOP, 0, 0, Client.right, Client.bottom, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        POINT Source = {};
        SIZE Extent = { Client.right, Client.bottom };
        BLENDFUNCTION Function = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        if (UpdateLayeredWindow(Entry.Window, nullptr, nullptr, &Extent, Target.Context, &Source, 0, &Function, ULW_ALPHA)) Entry.Drawn = Content;
        SelectObject(Target.Context, Old);
        DeleteObject(Bitmap);
    }
    DeleteDC(Target.Context);
}

void UpdateActiveMonitor()
{
    HWND Window = GetForegroundWindow();
    if (Window && !IsTaskbar(Window)) ActiveMonitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
}

// Whether a pinned folder has running apps. Needs the lock.
bool HasMarks() { return std::any_of(Marks.begin(), Marks.end(), [](const FolderMark& Mark) { return !Mark.AppId.empty() && Mark.State != AppState::Closed; }); }

void UpdateOverlays()
{
    std::vector<OverlayStyle> Wanted;
    std::vector<FolderTile> WantedFolders;
    std::vector<ShelfTile> WantedShelves;
    int Version;
    bool Marked;
    ULONGLONG Start, End;
    {
        const std::lock_guard Guard(Lock);
        Wanted = Styles;
        WantedFolders = Folders;
        WantedShelves = Shelves;
        Version = FolderVersion;
        Marked = HasMarks();
        Start = TimerStart;
        End = TimerEnd;
    }
    // A tile stays where the user holds or dropped it.
    if (DraggedTile || (Version == ShownVersion && GetTickCount64() < DropEnd)) return;
    UpdateActiveMonitor();

    for (auto Entry = Overlays.begin(); Entry != Overlays.end();)
    {
        if (IsWindow(Entry->second.Window)) ++Entry;
        else Entry = Overlays.erase(Entry);
    }
    for (auto Entry = Tiles.begin(); Entry != Tiles.end();)
    {
        if (IsWindow(Entry->first) && IsTaskbar(Entry->first)) ++Entry;
        else Entry = Tiles.erase(Entry);
    }
    for (auto* All : { &MediaTiles, &TrayTiles, &ShelfTiles }) std::erase_if(*All, [](const auto& Item) { return !IsWindow(Item.second.Window) || !IsTaskbar(Item.first); });
    if (Version != ShownVersion)
    {
        // Tiles that stay only get their new look, so that they do not flicker.
        const bool Same = std::all_of(Tiles.begin(), Tiles.end(), [&](const auto& Item) { return HasSameTiles(Item.second, WantedFolders); });
        for (auto& [Taskbar, Entries] : Tiles)
        {
            for (size_t Index = 0; Same && Index < Entries.size(); Index++)
            {
                Entries[Index].Folder = WantedFolders[Index];
                Entries[Index].Drawn.clear();
            }
        }
        while (!Same && !Tiles.empty()) RemoveTiles(Tiles.begin()->first);
    }
    ShownVersion = Version;

    for (HWND Taskbar : FindTaskbars())
    {
        RECT Client = {};
        RECT Area = {};
        MONITORINFO Info = { sizeof(Info) };
        HMONITOR Monitor = MonitorFromWindow(Taskbar, MONITOR_DEFAULTTONEAREST);
        const auto Style = std::find_if(Wanted.begin(), Wanted.end(), [&](const OverlayStyle& Item) { return Item.Monitor == Monitor; });
        const OverlayStyle Used = Style == Wanted.end() ? OverlayStyle{ Monitor } : *Style;
        if (!GetClientRect(Taskbar, &Client) || !GetWindowRect(Taskbar, &Area) || !GetMonitorInfoW(Monitor, &Info)) continue;
        HWND First = GetWindow(Taskbar, GW_CHILD);
        const bool Covered = First && !IsOwnWindow(First);
        const DWORD Edge = GetTaskbarEdge(Info.rcMonitor, Area);
        const bool Vertical = Edge % 2 == 0;
        const int Dpi = static_cast<int>(GetDpiForWindow(Taskbar));
        const int OnlyFolders = UpdateTiles(Taskbar, Used.Folders ? WantedFolders : std::vector<FolderTile>(), Vertical, Client, Dpi);
        const auto Shelf = std::find_if(WantedShelves.begin(), WantedShelves.end(), [&](const ShelfTile& Item) { return Item.Monitor == Monitor; });
        const int FolderLength = OnlyFolders + UpdateShelfTile(Taskbar, Shelf == WantedShelves.end() ? ShelfTile{ Monitor } : *Shelf, Vertical, Edge == 1 || Edge == 2, Client, Dpi, OnlyFolders);
        const int TrayLength = UpdateBarTile(TrayTiles, Taskbar, BarKind::Tray, GetTrayLength(Used.Tray, Vertical, Dpi), Vertical, Edge == 1 || Edge == 2, Client, Dpi, FolderLength, 0);
        const int BarLength = TrayLength + UpdateBarTile(MediaTiles, Taskbar, BarKind::Media, GetMediaLength(Used.Media, Vertical, Dpi), Vertical, Edge == 1 || Edge == 2, Client, Dpi, FolderLength, TrayLength);
        if (Covered) for (auto* All : { &MediaTiles, &TrayTiles, &ShelfTiles }) if (const auto Entry = All->find(Taskbar); Entry != All->end()) SetWindowPos(Entry->second.Window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        if (Covered && OnlyFolders) for (const Tile& Entry : Tiles[Taskbar]) SetWindowPos(Entry.Window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        const auto Found = Overlays.find(Taskbar);
        if (!Used.Light && !Used.Tint && !Used.Strip && !Marked && End <= Start)
        {
            if (Found != Overlays.end())
            {
                DestroyWindow(Found->second.Window);
                Overlays.erase(Found);
            }
            continue;
        }
        if (Found == Overlays.end())
        {
            HWND Window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_NOACTIVATE | WS_EX_NOPARENTNOTIFY, OverlayClassName, L"", WS_CHILD | WS_DISABLED, 0, 0, 0, 0, Taskbar, nullptr, GetModuleHandleW(nullptr), nullptr);
            if (!Window) continue;
            Overlays[Taskbar] = { Window, L"" };
        }
        Overlay& Entry = Overlays[Taskbar];
        if (GetWindow(Taskbar, GW_CHILD) != Entry.Window) SetWindowPos(Entry.Window, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
        Draw(Taskbar, Entry, Used, Monitor, Start, End, FolderLength, BarLength);
    }
}

void CALLBACK OnActiveWindowChanged(HWINEVENTHOOK, DWORD, HWND, LONG, LONG, DWORD, DWORD)
{
    LastWindowChange = GetTickCount64();
    SetEvent(SpaceEvent);
    UpdateOverlays();
}

void RunOverlays()
{
    MSG Message;
    PeekMessageW(&Message, nullptr, 0, 0, PM_NOREMOVE);
    WorkerId = GetCurrentThreadId();
    const bool HasOle = SUCCEEDED(OleInitialize(nullptr));

    WNDCLASSW Class = {};
    Class.lpfnWndProc = DefWindowProcW;
    Class.hInstance = GetModuleHandleW(nullptr);
    Class.lpszClassName = OverlayClassName;
    RegisterClassW(&Class);
    Class.lpfnWndProc = TileProcedure;
    Class.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    Class.lpszClassName = FolderTileClass;
    RegisterClassW(&Class);
    Class.lpfnWndProc = BarTileProcedure;
    for (const wchar_t* Name : { MediaTileClass, TrayTileClass, ShelfTileClass })
    {
        Class.lpszClassName = Name;
        RegisterClassW(&Class);
    }
    HWINEVENTHOOK Foreground = SetWinEventHook(EVENT_SYSTEM_FOREGROUND, EVENT_SYSTEM_FOREGROUND, nullptr, OnActiveWindowChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    HWINEVENTHOOK Moved = SetWinEventHook(EVENT_SYSTEM_MOVESIZEEND, EVENT_SYSTEM_MOVESIZEEND, nullptr, OnActiveWindowChanged, 0, 0, WINEVENT_OUTOFCONTEXT);
    SetTimer(nullptr, UpdateTimer, UpdateInterval, nullptr);
    ReadMetrics();
    UpdateOverlays();
    while (GetMessageW(&Message, nullptr, 0, 0) > 0)
    {
        if (Message.message == WM_TIMER && !Message.hwnd)
        {
            ReadMetrics();
            UpdateOverlays();
        }
        else if (Message.message == RefreshMessage && !Message.hwnd) UpdateOverlays();
        else DispatchMessageW(&Message);
    }
    if (Foreground) UnhookWinEvent(Foreground);
    if (Moved) UnhookWinEvent(Moved);
    for (const auto& [Taskbar, Entry] : Overlays) DestroyWindow(Entry.Window);
    Overlays.clear();
    while (!Tiles.empty()) RemoveTiles(Tiles.begin()->first);
    for (auto* All : { &MediaTiles, &TrayTiles, &ShelfTiles }) while (!All->empty()) RemoveBarTile(*All, All->begin()->first);
    StripPainter.reset();
    TraySource.reset();
    if (HasOle) OleUninitialize();
}

RECT GetBarArea(HWND Tile)
{
    RECT Area = {};
    GetWindowRect(GetAncestor(Tile, GA_ROOT), &Area);
    return Area;
}

bool NeedsSpace() { return HasMarks() || std::any_of(Styles.begin(), Styles.end(), [](const OverlayStyle& Style) { return Style.Strip != StripOff || (Style.Media && Media.Active) || Style.Tray || Style.Shelf || (Style.Folders && !Folders.empty()); }); }

// Returns false when the overlays stop.
bool WaitForSpace()
{
    const HANDLE Events[] = { StopEvent, SpaceEvent };
    const bool Busy = GetTickCount64() - LastWindowChange < BusyTime;
    return WaitForMultipleObjects(ARRAYSIZE(Events), Events, FALSE, Busy ? SpaceInterval : QuietSpaceInterval) != WAIT_OBJECT_0;
}

bool IsSameAreas(const std::map<HWND, std::map<int, RECT>>& First, const std::map<HWND, std::map<int, RECT>>& Second)
{
    const auto SameButton = [](const auto& Left, const auto& Right) { return Left.first == Right.first && EqualRect(&Left.second, &Right.second); };
    const auto SameTaskbar = [&](const auto& Left, const auto& Right) { return Left.first == Right.first && std::equal(Left.second.begin(), Left.second.end(), Right.second.begin(), Right.second.end(), SameButton); };
    return std::equal(First.begin(), First.end(), Second.begin(), Second.end(), SameTaskbar);
}

// Reads where the icons are, so that nothing covers them.
void WatchSpace()
{
    if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return;
    {
        const auto Reader = CreateTaskbarReader();
        do
        {
            bool Needed;
            {
                const std::lock_guard Guard(Lock);
                Needed = NeedsSpace();
            }
            if (!Needed) continue;
            std::map<HWND, std::vector<std::pair<int, int>>> Next;
            std::map<HWND, std::map<int, RECT>> NextAreas;
            std::map<HWND, int> NextLengths;
            std::vector<FolderMark> Wanted;
            {
                const std::lock_guard Guard(Lock);
                Wanted = Marks;
            }
            for (HWND Taskbar : FindTaskbars())
            {
                RECT Area;
                std::vector<RECT> Controls;
                if (!GetWindowRect(Taskbar, &Area)) continue;
                const bool Vertical = Area.bottom - Area.top > Area.right - Area.left;
                const int Origin = Vertical ? Area.top : Area.left;
                for (const FolderMark& Mark : Wanted)
                {
                    RECT Button;
                    if (Mark.AppId.empty() || Mark.State == AppState::Closed || !FindTaskbarButton(Reader.Get(), Taskbar, Mark.AppId, Button)) continue;
                    OffsetRect(&Button, -Area.left, -Area.top);
                    NextAreas[Taskbar][Mark.Id] = Button;
                }
                const int Length = Vertical ? Area.bottom - Area.top : Area.right - Area.left;
                if (!IsWindowVisible(Taskbar) || !ReadTaskbarControls(Reader.Get(), Taskbar, Controls))
                {
                    const std::lock_guard Guard(Lock);
                    const auto Known = UsedSpace.find(Taskbar);
                    if (Known != UsedSpace.end()) Next[Taskbar] = Known->second;
                    continue;
                }
                auto& Used = Next[Taskbar];
                std::map<int, int> Lengths;
                for (const RECT& Control : Controls)
                {
                    const int First = (Vertical ? Control.top : Control.left) - Origin;
                    const int Last = (Vertical ? Control.bottom : Control.right) - Origin;
                    // App buttons are as wide as the taskbar, and most of them have the same length.
                    if ((Vertical ? Control.right - Control.left : Control.bottom - Control.top) >= (Vertical ? Area.right - Area.left : Area.bottom - Area.top)) Lengths[Last - First]++;
                    // Longer controls are only containers.
                    if (Last > First && Last - First < Length * 6 / 10) Used.push_back({ First, Last });
                }
                const auto Usual = std::max_element(Lengths.begin(), Lengths.end(), [](const auto& One, const auto& Other) { return One.second < Other.second; });
                if (Usual != Lengths.end() && Usual->second > 1) NextLengths[Taskbar] = Usual->first;
            }
            {
                const std::lock_guard Guard(Lock);
                if (Next == UsedSpace && NextLengths == ButtonLengths && IsSameAreas(NextAreas, MarkAreas)) continue;
                ButtonLengths = std::move(NextLengths);
                UsedSpace = std::move(Next);
                MarkAreas = std::move(NextAreas);
            }
            if (WorkerId) PostThreadMessageW(WorkerId, RefreshMessage, 0, 0);
        } while (WaitForSpace());
    }
    CoUninitialize();
}

void Refresh()
{
    bool Needed;
    {
        const std::lock_guard Guard(Lock);
        Needed = TimerEnd > TimerStart || std::any_of(Styles.begin(), Styles.end(), [](const OverlayStyle& Style) { return Style.Light || Style.Tint; }) || NeedsSpace();
    }
    if (!Worker.joinable())
    {
        if (!Needed) return;
        StopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
        SpaceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        LastWindowChange = GetTickCount64();
        Worker = std::thread(RunOverlays);
        SpaceWorker = std::thread(WatchSpace);
    }
    else if (!Needed) StopOverlays();
    else if (WorkerId) PostThreadMessageW(WorkerId, RefreshMessage, 0, 0);
}
}

std::wstring FormatRate(double BytesPerSecond)
{
    wchar_t Text[16];
    const double Kilo = BytesPerSecond / 1024;
    const double Mega = Kilo / 1024;
    if (Mega >= 9.95) swprintf_s(Text, L"%.0fM", Mega);
    else if (Kilo >= 999.5) swprintf_s(Text, L"%.1fM", Mega);
    else swprintf_s(Text, L"%.0fK", Kilo);
    return Text;
}

void SetOverlays(const std::vector<OverlayStyle>& NewStyles)
{
    {
        const std::lock_guard Guard(Lock);
        Styles = NewStyles;
    }
    Refresh();
}

void SetFolderTiles(const std::vector<FolderTile>& NewTiles, HWND Owner, UINT ClickMessage, UINT StepsMessage)
{
    {
        const std::lock_guard Guard(Lock);
        Folders = NewTiles;
        FolderVersion++;
        FolderOwner = Owner;
        FolderMessage = ClickMessage;
        DropMessage = StepsMessage;
    }
    Refresh();
}

void SetOverlayMedia(const MediaState& State, HWND Owner, UINT Message)
{
    bool Started;
    {
        const std::lock_guard Guard(Lock);
        Started = State.Active && !Media.Active;
        Media = State;
        MediaOwner = Owner;
        MediaMessage = Message;
    }
    Refresh();
    // The free space may not be known yet.
    if (Started && SpaceEvent) SetEvent(SpaceEvent);
}

RECT GetTrayArrow(const RECT& Tile, bool Vertical, int Dpi)
{
    RECT Arrow = GetTrayParts(Tile.right - Tile.left, Tile.bottom - Tile.top, Vertical, Dpi)[0];
    OffsetRect(&Arrow, Tile.left, Tile.top);
    return Arrow;
}

void SetOverlayTray(HWND Owner, UINT Message)
{
    const std::lock_guard Guard(Lock);
    TrayOwner = Owner;
    TrayMessage = Message;
}

void SetOverlayShelf(const std::vector<ShelfTile>& NewTiles, HWND Owner, UINT Message)
{
    {
        const std::lock_guard Guard(Lock);
        Shelves = NewTiles;
        ShelfOwner = Owner;
        ShelfMessage = Message;
    }
    Refresh();
}

bool FindShelfWindow(POINT Point, HWND& Window, RECT& Area)
{
    HWND Tile = WindowFromPoint(Point);
    wchar_t Name[64] = L"";
    RECT Whole;
    GetClassNameW(Tile, Name, ARRAYSIZE(Name));
    if (wcscmp(Name, ShelfTileClass) != 0 || !GetWindowRect(Tile, &Whole)) return false;
    const SIZE Size = { Whole.right - Whole.left, Whole.bottom - Whole.top };
    const RECT Bar = GetBarArea(Tile);
    const std::vector<RECT> Parts = GetShelfParts(Size, Bar.bottom - Bar.top > Bar.right - Bar.left, LOWORD(GetWindowLongPtrW(Tile, GWLP_USERDATA)));
    const HMONITOR Monitor = MonitorFromWindow(Tile, MONITOR_DEFAULTTONEAREST);
    const std::lock_guard Guard(Lock);
    const auto Shelf = std::find_if(Shelves.begin(), Shelves.end(), [&](const ShelfTile& Item) { return Item.Monitor == Monitor; });
    if (Shelf == Shelves.end()) return false;
    for (size_t Index = 0; Index < std::min(Parts.size(), Shelf->Icons.size()); Index++)
    {
        Area = Parts[Index];
        OffsetRect(&Area, Whole.left, Whole.top);
        Window = Shelf->Icons[Index].Window;
        if (PtInRect(&Area, Point)) return true;
    }
    return false;
}

bool FindShelfSlot(HWND Taskbar, RECT& Area)
{
    HWND Tile = FindWindowExW(Taskbar, nullptr, ShelfTileClass, nullptr);
    if (!Tile || !IsWindowVisible(Tile) || !GetWindowRect(Tile, &Area)) return false;
    const LONG_PTR Value = GetWindowLongPtrW(Tile, GWLP_USERDATA);
    const int Cell = LOWORD(Value);
    if (!HIWORD(Value)) return false;
    const RECT Bar = GetBarArea(Tile);
    const bool Vertical = Bar.bottom - Bar.top > Bar.right - Bar.left;
    // Half a button more on both sides makes the slot easier to hit.
    if (Vertical) Area = { Area.left, Area.bottom - Cell * 3 / 2, Area.right, Area.bottom + Cell / 2 };
    else Area = { Area.right - Cell * 3 / 2, Area.top, Area.right + Cell / 2, Area.bottom };
    return true;
}

void SetFolderMarks(const std::vector<FolderMark>& NewMarks)
{
    {
        const std::lock_guard Guard(Lock);
        if (Marks == NewMarks) return;
        Marks = NewMarks;
    }
    Refresh();
    if (SpaceEvent) SetEvent(SpaceEvent);
}

bool FindFolderAt(POINT Point, HWND Taskbar, int& Id, RECT& Area)
{
    HWND Window = WindowFromPoint(Point);
    wchar_t Name[64] = L"";
    GetClassNameW(Window, Name, ARRAYSIZE(Name));
    if (wcscmp(Name, FolderTileClass) == 0)
    {
        Id = static_cast<int>(GetWindowLongPtrW(Window, GWLP_USERDATA));
        return GetWindowRect(Window, &Area) != FALSE;
    }
    RECT Bar;
    if (!GetWindowRect(Taskbar, &Bar)) return false;
    const std::lock_guard Guard(Lock);
    const auto Known = MarkAreas.find(Taskbar);
    if (Known == MarkAreas.end() || MarksHeld) return false;
    for (const auto& [Folder, Button] : Known->second)
    {
        Area = Button;
        OffsetRect(&Area, Bar.left, Bar.top);
        Id = Folder;
        if (PtInRect(&Area, Point)) return true;
    }
    return false;
}

void HoldFolderMarks(bool Hold)
{
    {
        const std::lock_guard Guard(Lock);
        if (MarksHeld == Hold) return;
        MarksHeld = Hold;
        // The buttons have moved, so their places must be read again.
        if (!Hold) MarkAreas.clear();
    }
    Refresh();
    if (SpaceEvent) SetEvent(SpaceEvent);
}

void SetOverlayTimer(ULONGLONG Start, ULONGLONG End)
{
    {
        const std::lock_guard Guard(Lock);
        TimerStart = Start;
        TimerEnd = End;
    }
    Refresh();
}

void StopOverlays()
{
    if (!Worker.joinable()) return;
    SetEvent(StopEvent);
    // The thread may not have a message queue yet.
    while (!WorkerId || !PostThreadMessageW(WorkerId, WM_QUIT, 0, 0)) Sleep(1);
    Worker.join();
    SpaceWorker.join();
    WorkerId = 0;
    CloseHandle(StopEvent);
    CloseHandle(SpaceEvent);
    StopEvent = nullptr;
    SpaceEvent = nullptr;
}
