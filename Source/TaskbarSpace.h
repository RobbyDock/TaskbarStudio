#pragma once
#include <windows.h>
#include <uiautomation.h>
#include <wrl/client.h>
#include <algorithm>
#include <string>
#include <utility>
#include <vector>

// Creates an automation client that stops waiting when Explorer hangs.
inline Microsoft::WRL::ComPtr<IUIAutomation> CreateTaskbarReader()
{
    Microsoft::WRL::ComPtr<IUIAutomation2> Reader;
    if (FAILED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Reader)))) return nullptr;
    Reader->put_ConnectionTimeout(500);
    Reader->put_TransactionTimeout(500);
    return Reader;
}

// Lists the areas of the buttons and other controls on a taskbar, without their containers.
inline bool ReadTaskbarControls(IUIAutomation* Reader, HWND Taskbar, std::vector<RECT>& Areas)
{
    using Microsoft::WRL::ComPtr;
    ComPtr<IUIAutomationElement> Root;
    ComPtr<IUIAutomationCondition> Condition;
    ComPtr<IUIAutomationCacheRequest> Cache;
    ComPtr<IUIAutomationElementArray> Elements;
    int Count = 0;
    if (!Reader || FAILED(Reader->ElementFromHandle(Taskbar, &Root)) || !Root ||
        FAILED(Reader->get_ControlViewCondition(&Condition)) ||
        FAILED(Reader->CreateCacheRequest(&Cache)) ||
        FAILED(Cache->AddProperty(UIA_ControlTypePropertyId)) ||
        FAILED(Cache->AddProperty(UIA_BoundingRectanglePropertyId)) ||
        FAILED(Root->FindAllBuildCache(TreeScope_Descendants, Condition.Get(), Cache.Get(), &Elements)) || !Elements ||
        FAILED(Elements->get_Length(&Count)) || Count == 0)
    {
        return false;
    }
    Areas.clear();
    for (int Index = 0; Index < Count; Index++)
    {
        ComPtr<IUIAutomationElement> Element;
        CONTROLTYPEID Type = 0;
        RECT Area = {};
        if (FAILED(Elements->GetElement(Index, &Element)) || FAILED(Element->get_CachedControlType(&Type)) || FAILED(Element->get_CachedBoundingRectangle(&Area))) return false;
        if (Type != UIA_PaneControlTypeId && Type != UIA_GroupControlTypeId && Type != UIA_WindowControlTypeId && Type != UIA_CustomControlTypeId) Areas.push_back(Area);
    }
    return true;
}

// Finds the button of a pinned app by the name that Windows gives it.
inline bool FindTaskbarButton(IUIAutomation* Reader, HWND Taskbar, const std::wstring& AppId, RECT& Area)
{
    using Microsoft::WRL::ComPtr;
    ComPtr<IUIAutomationElement> Root;
    ComPtr<IUIAutomationElement> Button;
    ComPtr<IUIAutomationCondition> Condition;
    VARIANT Name;
    VariantInit(&Name);
    Name.vt = VT_BSTR;
    Name.bstrVal = SysAllocString((L"Appid: " + AppId).c_str());
    const bool Found = Reader && SUCCEEDED(Reader->ElementFromHandle(Taskbar, &Root)) && Root && SUCCEEDED(Reader->CreatePropertyCondition(UIA_AutomationIdPropertyId, Name, &Condition)) &&
        SUCCEEDED(Root->FindFirst(TreeScope_Descendants, Condition.Get(), &Button)) && Button && SUCCEEDED(Button->get_CurrentBoundingRectangle(&Area)) && !IsRectEmpty(&Area);
    VariantClear(&Name);
    return Found;
}

// Finds the last free part that is long enough. Returns its start and end, or -1 when there is no room.
inline std::pair<int, int> FindFreeSpace(std::vector<std::pair<int, int>> Used, int Length, int Needed)
{
    std::sort(Used.begin(), Used.end());
    int End = 0;
    std::pair<int, int> Result = { -1, -1 };
    Used.push_back({ Length, Length });
    for (const auto& [First, Last] : Used)
    {
        if (First - End >= Needed) Result = { End, First };
        End = std::max(End, Last);
    }
    return Result;
}

// Gets the areas of the icons on the shelf. The line before them takes the rest of the length.
inline std::vector<RECT> GetShelfParts(SIZE Size, bool Vertical, int Cell)
{
    const int Length = Vertical ? Size.cy : Size.cx;
    std::vector<RECT> Parts;
    if (Cell <= 0) return Parts;
    for (int Start = Length % Cell; Start + Cell <= Length; Start += Cell) Parts.push_back(Vertical ? RECT{ 0, Start, Size.cx, Start + Cell } : RECT{ Start, 0, Start + Cell, Size.cy });
    return Parts;
}
