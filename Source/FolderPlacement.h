#pragma once
#include <windows.h>
#include <algorithm>
#include <vector>

// Gets the columns and rows of a folder. It has 3 to 5 columns and stays as square as possible.
inline SIZE GetFolderGrid(size_t Count, long MostColumns = 5)
{
    const long Items = std::max(1L, static_cast<long>(Count));
    long Columns = std::clamp(MostColumns, 1L, 3L);
    while (Columns < std::min(MostColumns, 5L) && Columns * Columns < Items) Columns++;
    return { Columns, (Items + Columns - 1) / Columns };
}

// Finds where a folder starts to slide from, behind the inner side of the taskbar.
// Without room outside the display, such as next to another display, it starts at the border instead.
inline POINT GetSlideStart(const RECT& Area, const RECT& Taskbar, const RECT& Monitor, DWORD Edge, bool Room)
{
    const long Width = Area.right - Area.left;
    const long Height = Area.bottom - Area.top;
    switch (Edge)
    {
    case 0: return { Room ? Taskbar.right - Width : Monitor.left, Area.top };
    case 1: return { Area.left, Room ? Taskbar.bottom - Height : Monitor.top };
    case 2: return { Room ? Taskbar.left : Monitor.right - Width, Area.top };
    default: return { Area.left, Room ? Taskbar.top : Monitor.bottom - Height };
    }
}

// Gets the part of the way that a sliding folder has covered. It opens fast and settles gently, like Start.
inline double GetSlideProgress(double Time, bool Closing)
{
    const double Rest = 1 - std::clamp(Time, 0.0, 1.0);
    return Closing ? (1 - Rest) * (1 - Rest) : 1 - Rest * Rest * Rest * Rest;
}

// Gets the room for a window beside a taskbar. It leaves the distance free on every side.
inline SIZE GetRoomBesideTaskbar(const RECT& Taskbar, const RECT& Monitor, DWORD Edge, int Distance)
{
    const bool Side = Edge % 2 == 0;
    return { Monitor.right - Monitor.left - (Side ? Taskbar.right - Taskbar.left : 0) - 2 * Distance, Monitor.bottom - Monitor.top - (Side ? 0 : Taskbar.bottom - Taskbar.top) - 2 * Distance };
}

// Finds the place for a window beside a tile. It stays on the display.
inline RECT PlaceBesideTile(const RECT& Tile, const RECT& Monitor, DWORD Edge, SIZE Size, int Distance)
{
    long Left = (Tile.left + Tile.right - Size.cx) / 2;
    long Top = (Tile.top + Tile.bottom - Size.cy) / 2;
    switch (Edge)
    {
    case 0: Left = Tile.right + Distance; break;
    case 1: Top = Tile.bottom + Distance; break;
    case 2: Left = Tile.left - Distance - Size.cx; break;
    default: Top = Tile.top - Distance - Size.cy; break;
    }
    Left = std::max(Monitor.left + Distance, std::min(Left, Monitor.right - Distance - Size.cx));
    Top = std::max(Monitor.top + Distance, std::min(Top, Monitor.bottom - Distance - Size.cy));
    return { Left, Top, Left + Size.cx, Top + Size.cy };
}

// Finds where the picture of a window goes. It keeps its shape and is never larger than the window.
inline RECT FitPicture(SIZE Source, const RECT& Room)
{
    const double Width = Room.right - Room.left;
    const double Height = Room.bottom - Room.top;
    if (Source.cx <= 0 || Source.cy <= 0) return Room;
    const double Scale = std::min({ 1.0, Width / Source.cx, Height / Source.cy });
    const long Wide = std::max(1L, static_cast<long>(Source.cx * Scale));
    const long High = std::max(1L, static_cast<long>(Source.cy * Scale));
    const long Left = Room.left + (static_cast<long>(Width) - Wide) / 2;
    const long Top = Room.top + (static_cast<long>(Height) - High) / 2;
    return { Left, Top, Left + Wide, Top + High };
}

// The places of the windows in a preview, with the measures of the taskbar in Windows 11. Pictures is empty when there is only room for the titles.
struct PreviewLayout
{
    SIZE Panel = {};
    std::vector<RECT> Cards;
    std::vector<RECT> Pictures;
};

inline PreviewLayout LayoutPreview(const std::vector<SIZE>& Windows, bool Vertical, int Room)
{
    constexpr long MaxWidth = 200;
    constexpr long MaxHeight = 110;
    constexpr long Margin = 8;
    constexpr long Title = 40;
    constexpr long Narrowest = 100;
    std::vector<SIZE> Sizes;
    SIZE Widest = { Narrowest, 0 };
    long Length = 0;
    for (const SIZE& Window : Windows)
    {
        const RECT Fit = FitPicture(Window, { 0, 0, MaxWidth, MaxHeight });
        Sizes.push_back({ Fit.right - Fit.left, Fit.bottom - Fit.top });
        Widest = { std::max(Widest.cx, Sizes.back().cx + 2 * Margin), std::max(Widest.cy, Sizes.back().cy) };
        Length += Vertical ? Title + Sizes.back().cy + Margin : std::max(Narrowest, Sizes.back().cx + 2 * Margin);
    }
    PreviewLayout Result;
    if (Length > Room)
    {
        const long Lines = std::min(static_cast<long>(Windows.size()), std::max(1L, (Vertical ? Room : MaxHeight * 4) / Title));
        Result.Panel = { MaxWidth + 2 * Margin, Lines * Title };
        for (long Line = 0; Line < Lines; Line++) Result.Cards.push_back({ 0, Line * Title, Result.Panel.cx, (Line + 1) * Title });
        return Result;
    }
    long Start = 0;
    for (const SIZE& Size : Sizes)
    {
        const long Width = Vertical ? Widest.cx : std::max(Narrowest, Size.cx + 2 * Margin);
        const long Picture = Vertical ? Size.cy : Widest.cy;
        const long Left = Vertical ? 0 : Start;
        const long Top = Vertical ? Start : 0;
        const RECT Card = { Left, Top, Left + Width, Top + Title + Picture + Margin };
        Result.Cards.push_back(Card);
        const long PictureLeft = Left + (Width - Size.cx) / 2;
        const long PictureTop = Top + Title + (Picture - Size.cy) / 2;
        Result.Pictures.push_back({ PictureLeft, PictureTop, PictureLeft + Size.cx, PictureTop + Size.cy });
        Start += Vertical ? Card.bottom - Card.top : Width;
        Result.Panel = { std::max(Result.Panel.cx, Card.right), std::max(Result.Panel.cy, Card.bottom) };
    }
    return Result;
}
