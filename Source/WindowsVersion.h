#pragma once
#include <windows.h>

struct WindowsBuild
{
    DWORD Build;
    DWORD Revision;
    bool Arm;
};

enum class WindowsSupport { Ready, UpdateNeeded, TooOld, ArmProcessor };

WindowsBuild ReadWindowsBuild();

// Whether this Windows has a taskbar that can move.
WindowsSupport CheckSupport(const WindowsBuild& Windows);

const wchar_t* GetSupportText(WindowsSupport Support);
