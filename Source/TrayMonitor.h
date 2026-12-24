#pragma once
#include <windows.h>

// Finds the only monitor among the first values of a taskbar object. Returns Count when there is none or more than one.
template <typename Test>
size_t FindMonitorSlot(const ULONG_PTR* Slots, size_t Count, Test IsMonitor)
{
    size_t Found = Count;
    for (size_t Index = 0; Index < Count; Index++)
    {
        // Window handles and monitors fit in 32 bits. Addresses do not.
        if (!Slots[Index] || Slots[Index] > MAXDWORD || !IsMonitor(reinterpret_cast<HMONITOR>(Slots[Index]))) continue;
        if (Found != Count && Slots[Found] != Slots[Index]) return Count;
        if (Found == Count) Found = Index;
    }
    return Found;
}
