#include "FolderIcon.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr int IconSizes[] = { 16, 20, 24, 32, 40, 48, 64, 72, 96 };

// A gray that works on light and dark taskbars.
constexpr COLORREF NeutralPlate = RGB(128, 128, 128);
constexpr double NeutralOpacity = 0.42;

#pragma pack(push, 2)
struct IconEntry
{
    BYTE Width;
    BYTE Height;
    BYTE Colors;
    BYTE Reserved;
    WORD Planes;
    WORD BitCount;
    DWORD Length;
    DWORD Offset;
};
#pragma pack(pop)

// How much of a pixel lies inside a rounded square.
double GetRoundCoverage(int X, int Y, int Size, double Radius)
{
    const double Half = Size / 2.0;
    const double DistanceX = std::max(0.0, std::abs(X + 0.5 - Half) - (Half - Radius));
    const double DistanceY = std::max(0.0, std::abs(Y + 0.5 - Half) - (Half - Radius));
    return std::clamp(Radius + 0.5 - std::sqrt(DistanceX * DistanceX + DistanceY * DistanceY), 0.0, 1.0);
}

// Draws a small copy of an icon. Each pixel is the average of the area it covers.
void DrawSmallIcon(std::vector<DWORD>& Target, int Width, const std::vector<DWORD>& Icon, int Left, int Top, int Size)
{
    const double Scale = static_cast<double>(ItemIconSize) / Size;
    const auto GetOverlap = [&](int Source, int Index) { return std::min(Source + 1.0, (Index + 1) * Scale) - std::max(static_cast<double>(Source), Index * Scale); };
    for (int Y = 0; Y < Size; Y++)
    {
        for (int X = 0; X < Size; X++)
        {
            double Sum[4] = {};
            for (int SourceY = static_cast<int>(Y * Scale); SourceY < std::min<double>(ItemIconSize, (Y + 1) * Scale); SourceY++)
            {
                for (int SourceX = static_cast<int>(X * Scale); SourceX < std::min<double>(ItemIconSize, (X + 1) * Scale); SourceX++)
                {
                    const DWORD Pixel = Icon[static_cast<size_t>(SourceY) * ItemIconSize + SourceX];
                    const double Weight = std::max(0.0, GetOverlap(SourceX, X)) * std::max(0.0, GetOverlap(SourceY, Y)) / (Scale * Scale);
                    for (int Channel = 0; Channel < 4; Channel++) Sum[Channel] += ((Pixel >> (Channel * 8)) & 0xFF) * Weight;
                }
            }
            DWORD& Below = Target[static_cast<size_t>(Top + Y) * Width + Left + X];
            DWORD Result = 0;
            for (int Channel = 0; Channel < 4; Channel++)
            {
                const double Under = (Below >> (Channel * 8)) & 0xFF;
                Result |= static_cast<DWORD>(std::clamp(Sum[Channel] + Under * (1 - Sum[3] / 255) + 0.5, 0.0, 255.0)) << (Channel * 8);
            }
            Below = Result;
        }
    }
}

// Icon files keep the colors without the opacity applied.
DWORD RemoveOpacity(DWORD Pixel)
{
    const DWORD Opacity = Pixel >> 24;
    if (!Opacity) return 0;
    const auto Restore = [&](int Shift) { return std::min(255ul, ((Pixel >> Shift) & 0xFF) * 255 / Opacity) << Shift; };
    return Opacity << 24 | Restore(16) | Restore(8) | Restore(0);
}
}

void PrepareIcon(std::vector<DWORD>& Pixels)
{
    // Old icons have no alpha channel.
    if (std::none_of(Pixels.begin(), Pixels.end(), [](DWORD Pixel) { return Pixel >> 24; }))
    {
        for (DWORD& Pixel : Pixels) Pixel |= 0xFF000000;
        return;
    }
    const auto IsHigher = [](DWORD Pixel) { return std::max({ (Pixel >> 16) & 0xFF, (Pixel >> 8) & 0xFF, Pixel & 0xFF }) > (Pixel >> 24) + 1; };
    if (std::none_of(Pixels.begin(), Pixels.end(), IsHigher)) return;
    for (DWORD& Pixel : Pixels)
    {
        const DWORD Opacity = Pixel >> 24;
        const auto Apply = [&](int Shift) { return (((Pixel >> Shift) & 0xFF) * Opacity + 127) / 255 << Shift; };
        Pixel = Opacity << 24 | Apply(16) | Apply(8) | Apply(0);
    }
}

void Blend(DWORD& Pixel, COLORREF Color, double Opacity)
{
    const auto Mix = [&](int Shift, double Value)
    {
        const double Below = (Pixel >> Shift) & 0xFF;
        return static_cast<DWORD>(std::clamp(Value * Opacity + Below * (1 - Opacity), 0.0, 255.0)) << Shift;
    };
    Pixel = Mix(24, 255) | Mix(16, GetRValue(Color)) | Mix(8, GetGValue(Color)) | Mix(0, GetBValue(Color));
}

std::vector<DWORD> DrawFolderIcon(const ItemIcons& Icons, int Size, const FolderIconStyle& Style)
{
    std::vector<DWORD> Pixels(static_cast<size_t>(Size) * Size);
    for (int Y = 0; Y < Size; Y++)
    {
        for (int X = 0; X < Size; X++) Blend(Pixels[static_cast<size_t>(Y) * Size + X], Style.Plate, Style.Opacity * GetRoundCoverage(X, Y, Size, Size * 7 / 32.0));
    }
    const int Gap = std::max(1, Size / 16);
    // Two items have room for larger icons that overlap a little.
    const bool Pair = Icons.size() == 2;
    const int Small = Pair ? Size * 9 / 16 : (Size - std::max(3, Size / 5) - Gap) / 2;
    const int Start = (Size - 2 * Small - Gap) / 2;
    for (size_t Index = 0; Index < MaxFolderIcons; Index++)
    {
        const bool Missing = Index >= Icons.size();
        // An empty folder shows faint places for its items.
        if (Missing && !Icons.empty()) break;
        const int Corner = Index ? Size - Gap - Small : Gap;
        const int Left = Pair ? Corner : Start + static_cast<int>(Index % 2) * (Small + Gap);
        const int Top = Pair ? Corner : Start + static_cast<int>(Index / 2) * (Small + Gap);
        if (!Missing && !Icons[Index].empty())
        {
            DrawSmallIcon(Pixels, Size, Icons[Index], Left, Top, Small);
            continue;
        }
        const int Dot = std::max(2, Small * 3 / 4);
        const int Inset = (Small - Dot) / 2;
        for (int Y = 0; Y < Dot; Y++)
        {
            for (int X = 0; X < Dot; X++)
            {
                Blend(Pixels[static_cast<size_t>(Top + Inset + Y) * Size + Left + Inset + X], Missing ? RGB(255, 255, 255) : Style.Dot, (Missing ? 0.4 : 1.0) * GetRoundCoverage(X, Y, Dot, Dot / 2.0));
            }
        }
    }
    return Pixels;
}

std::vector<DWORD> DrawPinnedFolder(const ItemIcons& Icons, int Size, COLORREF Dot) { return DrawFolderIcon(Icons, Size, { NeutralPlate, NeutralOpacity, Dot }); }

std::vector<DWORD> DrawSymbolIcon(const wchar_t* Glyph, int Size, COLORREF Plate)
{
    std::vector<DWORD> Pixels(static_cast<size_t>(Size) * Size);
    for (int Y = 0; Y < Size; Y++)
    {
        for (int X = 0; X < Size; X++) Blend(Pixels[static_cast<size_t>(Y) * Size + X], Plate, GetRoundCoverage(X, Y, Size, Size * 7 / 32.0));
    }
    // GDI does not write opacity. A large white symbol on black serves as the mask and gives smooth edges.
    constexpr int Detail = 4;
    const int Large = Size * Detail;
    BITMAPINFO Info = {};
    Info.bmiHeader = { sizeof(BITMAPINFOHEADER), Large, -Large, 1, 32, BI_RGB };
    DWORD* Mask = nullptr;
    HDC Context = CreateCompatibleDC(nullptr);
    if (HBITMAP Bitmap = CreateDIBSection(Context, &Info, DIB_RGB_COLORS, reinterpret_cast<void**>(&Mask), nullptr, 0))
    {
        HFONT Font = CreateFontW(-Large * 5 / 8, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe Fluent Icons");
        HGDIOBJ OldBitmap = SelectObject(Context, Bitmap);
        HGDIOBJ OldFont = SelectObject(Context, Font);
        RECT Area = { 0, 0, Large, Large };
        SetBkMode(Context, TRANSPARENT);
        SetTextColor(Context, RGB(255, 255, 255));
        DrawTextW(Context, Glyph, -1, &Area, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        GdiFlush();
        const bool Dark = GetRValue(Plate) * 299 + GetGValue(Plate) * 587 + GetBValue(Plate) * 114 > 150000;
        for (int Y = 0; Y < Size; Y++)
        {
            for (int X = 0; X < Size; X++)
            {
                DWORD Sum = 0;
                for (int Part = 0; Part < Detail * Detail; Part++) Sum += Mask[static_cast<size_t>(Y * Detail + Part / Detail) * Large + X * Detail + Part % Detail] & 0xFF;
                if (Sum) Blend(Pixels[static_cast<size_t>(Y) * Size + X], Dark ? RGB(0, 0, 0) : RGB(255, 255, 255), Sum / (255.0 * Detail * Detail));
            }
        }
        SelectObject(Context, OldFont);
        SelectObject(Context, OldBitmap);
        DeleteObject(Font);
        DeleteObject(Bitmap);
    }
    DeleteDC(Context);
    return Pixels;
}

void RoundCorners(std::vector<DWORD>& Pixels, int Size)
{
    if (Pixels.empty()) return;
    const size_t Last = Pixels.size() - 1;
    const size_t Row = static_cast<size_t>(Size) - 1;
    for (const size_t Corner : { static_cast<size_t>(0), Row, Last - Row, Last }) if (Pixels[Corner] >> 24 < 250) return;
    for (int Y = 0; Y < Size; Y++)
    {
        for (int X = 0; X < Size; X++)
        {
            const double Coverage = GetRoundCoverage(X, Y, Size, Size * 7 / 32.0);
            if (Coverage >= 1) continue;
            DWORD& Pixel = Pixels[static_cast<size_t>(Y) * Size + X];
            DWORD Result = 0;
            for (int Shift = 0; Shift < 32; Shift += 8) Result |= static_cast<DWORD>(((Pixel >> Shift) & 0xFF) * Coverage + 0.5) << Shift;
            Pixel = Result;
        }
    }
}

bool SaveIcon(const std::wstring& Path, const IconPainter& Paint)
{
    std::vector<BYTE> File;
    const auto Write = [&](const void* Data, size_t Length) { File.insert(File.end(), static_cast<const BYTE*>(Data), static_cast<const BYTE*>(Data) + Length); };
    const WORD Header[] = { 0, 1, static_cast<WORD>(ARRAYSIZE(IconSizes)) };
    Write(Header, sizeof(Header));
    DWORD Offset = static_cast<DWORD>(sizeof(Header) + sizeof(IconEntry) * ARRAYSIZE(IconSizes));
    const auto MaskLength = [](int Size) { return static_cast<DWORD>((Size + 31) / 32 * 4 * Size); };
    for (const int Size : IconSizes)
    {
        const DWORD Length = static_cast<DWORD>(sizeof(BITMAPINFOHEADER) + static_cast<size_t>(Size) * Size * sizeof(DWORD)) + MaskLength(Size);
        const IconEntry Entry = { static_cast<BYTE>(Size), static_cast<BYTE>(Size), 0, 0, 1, 32, Length, Offset };
        Write(&Entry, sizeof(Entry));
        Offset += Length;
    }
    for (const int Size : IconSizes)
    {
        const std::vector<DWORD> Pixels = Paint(Size);
        if (Pixels.size() != static_cast<size_t>(Size) * Size) return false;
        // The height counts the colors and the mask.
        const BITMAPINFOHEADER Info = { sizeof(Info), Size, Size * 2, 1, 32, BI_RGB };
        Write(&Info, sizeof(Info));
        for (int Y = Size - 1; Y >= 0; Y--)
        {
            for (int X = 0; X < Size; X++)
            {
                const DWORD Pixel = RemoveOpacity(Pixels[static_cast<size_t>(Y) * Size + X]);
                Write(&Pixel, sizeof(Pixel));
            }
        }
        File.resize(File.size() + MaskLength(Size));
    }
    HANDLE Handle = CreateFileW(Path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (Handle == INVALID_HANDLE_VALUE) return false;
    DWORD Written = 0;
    const bool Saved = WriteFile(Handle, File.data(), static_cast<DWORD>(File.size()), &Written, nullptr) && Written == File.size();
    CloseHandle(Handle);
    return Saved;
}
