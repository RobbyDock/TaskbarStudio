// Draws the light along the edge of a taskbar.
#include "Light.h"
#include "FolderIcon.h"
#include "Theme.h"
#include <algorithm>
#include <cmath>

namespace
{
constexpr double LineWidth = 2;
constexpr double DimOpacity = 0.18;

COLORREF MixColors(COLORREF First, COLORREF Second, double Part)
{
    const auto Mix = [&](int From, int To) { return static_cast<BYTE>(From + (To - From) * Part + 0.5); };
    return RGB(Mix(GetRValue(First), GetRValue(Second)), Mix(GetGValue(First), GetGValue(Second)), Mix(GetBValue(First), GetBValue(Second)));
}

// Blends between the given colors. Place goes from 0 to 1.
COLORREF PickColor(const std::vector<COLORREF>& Colors, double Place)
{
    if (Colors.size() == 1) return Colors[0];
    const double Position = std::clamp(Place, 0.0, 1.0) * static_cast<double>(Colors.size() - 1);
    const size_t Index = std::min(static_cast<size_t>(Position), Colors.size() - 2);
    return MixColors(Colors[Index], Colors[Index + 1], Position - static_cast<double>(Index));
}
}

COLORREF GetTintColor(int Tint)
{
    switch (Tint)
    {
    case TintRed: return RGB(0xE8, 0x36, 0x4F);
    case TintOrange: return RGB(0xF7, 0x8C, 0x1E);
    case TintGreen: return RGB(0x22, 0xB3, 0x65);
    case TintBlue: return RGB(0x2F, 0x8C, 0xFF);
    case TintPurple: return RGB(0x8C, 0x62, 0xBE);
    default: return GetAccentColor(false);
    }
}

std::vector<COLORREF> GetLightColors(int Paint, COLORREF Custom)
{
    switch (Paint)
    {
    case PaintWhite: return { RGB(255, 255, 255) };
    case PaintLevel: return { RGB(0x34, 0xD0, 0x7A), RGB(0xFF, 0xB0, 0x2E), RGB(0xFF, 0x45, 0x50) };
    case PaintRainbow: return { RGB(0xFF, 0x4D, 0x5E), RGB(0xFF, 0xA2, 0x2E), RGB(0xE8, 0xE0, 0x3A), RGB(0x34, 0xD0, 0x7A), RGB(0x2F, 0xA8, 0xFF), RGB(0xA2, 0x6B, 0xFF), RGB(0xFF, 0x4D, 0x5E) };
    case PaintCustom: return { Custom };
    default: return { GetTintColor(TintAccent + Paint) };
    }
}

void DrawLight(const LightTarget& Target, double Level, const LightStyle& Look)
{
    const bool Vertical = Target.Edge % 2 == 0;
    const int Length = Vertical ? Target.Height : Target.Width;
    const int Thickness = Vertical ? Target.Width : Target.Height;
    const double Intensity = std::clamp(Look.Intensity, 0, LightPercent) / static_cast<double>(LightPercent);
    // Low intensities bring up the line, higher ones add the glow.
    const double LineOpacity = std::min(0.95, 0.35 + 1.5 * Intensity);
    const double GlowOpacity = 0.6 * Intensity;
    const double Line = std::max(1.0, LineWidth * Target.Scale);
    const double Reach = Intensity > 0 ? (4 + 28 * Intensity) * Target.Scale : 0;
    const int Depths = std::min(Thickness, static_cast<int>(std::ceil(Line + Reach)));
    const std::vector<COLORREF> Colors = GetLightColors(Look.Paint, Look.Custom);
    const double Lit = std::clamp(Level, 0.0, 1.0) * Length;
    const bool FarSide = (Target.Edge < 2) == (Look.Side == SideDesktop);
    for (int Along = 0; Along < Length; Along++)
    {
        const bool On = Along < Lit;
        const COLORREF Color = PickColor(Colors, Look.Paint == PaintLevel ? Level : static_cast<double>(Along) / Length);
        // Side taskbars fill from the bottom.
        const int Position = Vertical ? Length - 1 - Along : Along;
        for (int Depth = 0; Depth < Depths; Depth++)
        {
            const double Cover = std::clamp(Line - Depth, 0.0, 1.0);
            const double Fade = Reach > 0 ? std::clamp(1 - std::max(0.0, Depth + 0.5 - Line) / Reach, 0.0, 1.0) : 0;
            const double Opacity = On ? std::max(LineOpacity * Cover, GlowOpacity * Fade * Fade) : DimOpacity * Cover;
            const int Across = FarSide ? Thickness - 1 - Depth : Depth;
            if (Opacity > 0) Blend(Target.Pixels[Vertical ? Position * Target.Width + Across : Across * Target.Width + Position], Color, Opacity);
        }
    }
}
