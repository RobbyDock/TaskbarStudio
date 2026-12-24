#include "WindowsVersion.h"
#include <cwchar>

namespace
{
constexpr wchar_t VersionKey[] = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";

struct FirstUpdate
{
    DWORD Build;
    DWORD Revision;
};

// The first update with a movable taskbar. Later Windows versions always have it.
constexpr FirstUpdate FirstUpdates[] = {
    { 26100, 9278 }, // 24H2
    { 26200, 9278 }, // 25H2
    { 28000, 3079 }, // 26H1
};
}

WindowsBuild ReadWindowsBuild()
{
    WindowsBuild Windows = {};
    wchar_t Text[16] = L"";
    DWORD Size = sizeof(Text);
    RegGetValueW(HKEY_LOCAL_MACHINE, VersionKey, L"CurrentBuildNumber", RRF_RT_REG_SZ, nullptr, Text, &Size);
    Windows.Build = wcstoul(Text, nullptr, 10);
    Size = sizeof(Windows.Revision);
    RegGetValueW(HKEY_LOCAL_MACHINE, VersionKey, L"UBR", RRF_RT_REG_DWORD, nullptr, &Windows.Revision, &Size);

    USHORT Process = 0;
    USHORT Machine = 0;
    Windows.Arm = IsWow64Process2(GetCurrentProcess(), &Process, &Machine) && Machine == IMAGE_FILE_MACHINE_ARM64;
    return Windows;
}

WindowsSupport CheckSupport(const WindowsBuild& Windows)
{
    if (Windows.Arm) return WindowsSupport::ArmProcessor;
    if (Windows.Build < FirstUpdates[0].Build) return WindowsSupport::TooOld;
    for (const FirstUpdate& Update : FirstUpdates)
    {
        if (Windows.Build == Update.Build && Windows.Revision < Update.Revision) return WindowsSupport::UpdateNeeded;
    }
    return WindowsSupport::Ready;
}

const wchar_t* GetSupportText(WindowsSupport Support)
{
    switch (Support)
    {
    case WindowsSupport::UpdateNeeded: return L"Install the latest Windows updates to move taskbars.";
    case WindowsSupport::TooOld: return L"Taskbar Studio needs Windows 11 version 24H2 or later.";
    case WindowsSupport::ArmProcessor: return L"Taskbar Studio does not support ARM processors.";
    default: return L"";
    }
}
