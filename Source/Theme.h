#pragma once
#include <windows.h>

inline bool IsLightTheme()
{
    DWORD Light = 1;
    DWORD Size = sizeof(Light);
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", L"AppsUseLightTheme", RRF_RT_REG_DWORD, nullptr, &Light, &Size);
    return Light != 0;
}

inline bool IsHighContrast()
{
    HIGHCONTRASTW Contrast = { sizeof(Contrast) };
    return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(Contrast), &Contrast, 0) && (Contrast.dwFlags & HCF_HIGHCONTRASTON);
}

// Shades go from the lightest, 0, to the darkest, 6. The accent color itself is 3.
inline COLORREF GetAccentShade(int Index, COLORREF Default)
{
    BYTE Shades[32] = {};
    DWORD Size = sizeof(Shades);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Explorer\\Accent", L"AccentPalette", RRF_RT_REG_BINARY, nullptr, Shades, &Size) != ERROR_SUCCESS || Size != sizeof(Shades)) return Default;
    const BYTE* Shade = Shades + Index * 4;
    return RGB(Shade[0], Shade[1], Shade[2]);
}

// Gets the accent shade that Windows uses for controls in the current theme.
inline COLORREF GetAccentColor(bool Light)
{
    return Light ? GetAccentShade(4, RGB(0x00, 0x5F, 0xB8)) : GetAccentShade(1, RGB(0x60, 0xCD, 0xFF));
}
