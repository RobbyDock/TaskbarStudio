#pragma once
#include <windows.h>
#include <vector>

// The colors from red to purple or white are older choices. They act as a custom color.
enum TaskbarTint { TintOff, TintAccent, TintRed, TintOrange, TintGreen, TintBlue, TintPurple, TintCustom, TintCount };
enum LightPaint { PaintAccent, PaintRed, PaintOrange, PaintGreen, PaintBlue, PaintPurple, PaintWhite, PaintLevel, PaintRainbow, PaintCustom, PaintCount };
enum LightSide { SideDesktop, SideScreen, SideCount };
constexpr int LightPercent = 100;

// Intensity goes from 0 to 100.
struct LightStyle
{
    int Paint = PaintAccent;
    int Intensity = 30;
    int Side = SideDesktop;
    COLORREF Custom = 0;
};

// A picture of a taskbar with premultiplied BGRA pixels.
struct LightTarget
{
    DWORD* Pixels;
    int Width;
    int Height;
    double Scale;
    DWORD Edge;
};

// Gets the color of a tint. Tints follow Windows or have a fixed color.
COLORREF GetTintColor(int Tint);

// Gets the colors of a light, from the start of the line to its end.
std::vector<COLORREF> GetLightColors(int Paint, COLORREF Custom);

// Draws the edge light. Level tells how much of it is lit, from 0 to 1.
void DrawLight(const LightTarget& Target, double Level, const LightStyle& Look);
