#include "StepIcon.h"
#include "FolderIcon.h"
#include "SiteIcons.h"
#include "Theme.h"
#include <propkey.h>
#include <shellapi.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <algorithm>
#include <cstdlib>
#include <map>
#include <mutex>

namespace
{
// Asking Windows for an icon is slow, so icons are kept for a while. Later an update of the app may have changed them.
constexpr ULONGLONG KeepTime = 60 * 60 * 1000;
constexpr size_t MaxKept = 1000;

struct KeptIcon
{
    std::vector<DWORD> Pixels;
    ULONGLONG Time;
};

std::mutex Lock;
std::map<std::pair<std::wstring, int>, KeptIcon> Kept;

using ItemPointer = Microsoft::WRL::ComPtr<IShellItem2>;

// Gets the icon that Windows shows for an item. Returns an empty picture when that fails.
std::vector<DWORD> LoadItemIcon(const ItemPointer& Item, int Size)
{
    Microsoft::WRL::ComPtr<IShellItemImageFactory> Factory;
    HBITMAP Bitmap = nullptr;
    if (!Item || FAILED(Item.As(&Factory)) || FAILED(Factory->GetImage({ Size, Size }, SIIGBF_ICONONLY, &Bitmap))) return {};

    std::vector<DWORD> Pixels(static_cast<size_t>(Size) * Size);
    BITMAPINFO Info = {};
    Info.bmiHeader = { sizeof(BITMAPINFOHEADER), Size, -Size, 1, 32, BI_RGB };
    HDC Screen = GetDC(nullptr);
    const bool Copied = GetDIBits(Screen, Bitmap, 0, static_cast<UINT>(Size), Pixels.data(), &Info, DIB_RGB_COLORS) == Size;
    ReleaseDC(nullptr, Screen);
    DeleteObject(Bitmap);
    return Copied ? Pixels : std::vector<DWORD>();
}

// Whether Windows shows only the blank page for unknown files. Its scaling can change a color a little.
bool IsBlankPage(const ItemPointer& Item)
{
    constexpr int Size = 32;
    constexpr int Tolerance = 4;
    ItemPointer Unknown;
    PIDLIST_ABSOLUTE List = SHSimpleIDListFromPath(L"C:\\File");
    if (List) SHCreateItemFromIDList(List, IID_PPV_ARGS(&Unknown));
    CoTaskMemFree(List);
    const std::vector<DWORD> Page = LoadItemIcon(Unknown, Size);
    const std::vector<DWORD> Icon = LoadItemIcon(Item, Size);
    return !Page.empty() && std::equal(Page.begin(), Page.end(), Icon.begin(), Icon.end(), [](DWORD First, DWORD Second)
    {
        for (int Shift = 0; Shift < 32; Shift += 8) if (std::abs(static_cast<int>((First >> Shift) & 0xFF) - static_cast<int>((Second >> Shift) & 0xFF)) > Tolerance) return false;
        return true;
    });
}

// Windows can show an app as a blank page although its program has an icon. Gets that program.
ItemPointer GetProgram(const ItemPointer& App)
{
    ItemPointer Program;
    wchar_t* Target = nullptr;
    if (SUCCEEDED(App->GetString(PKEY_Link_TargetParsingPath, &Target))) SHCreateItemFromParsingName(Target, nullptr, IID_PPV_ARGS(&Program));
    CoTaskMemFree(Target);
    return Program;
}

std::vector<DWORD> ReadStepIcon(const std::wstring& Step, int Size)
{
    std::wstring File = SplitCommand(Step).File;
    if (File.empty()) return {};
    if (const size_t Protocol = File.find(L"://"); Protocol != std::wstring::npos) return _wcsnicmp(File.c_str(), L"http", 4) == 0 ? LoadSiteIcon(File, Size) : std::vector<DWORD>();

    // A program without a folder is found the same way as when it starts.
    wchar_t Found[MAX_PATH] = L"";
    if (File.find(L'\\') == std::wstring::npos && SearchPathW(nullptr, File.c_str(), L".exe", MAX_PATH, Found, nullptr)) File = Found;

    ItemPointer Item;
    if (FAILED(SHCreateItemFromParsingName(File.c_str(), nullptr, IID_PPV_ARGS(&Item)))) return {};
    if ((_wcsnicmp(File.c_str(), L"shell:", 6) == 0 || File.ends_with(L".lnk")) && IsBlankPage(Item))
    {
        if (const ItemPointer Program = GetProgram(Item)) Item = Program;
    }
    std::vector<DWORD> Pixels = LoadItemIcon(Item, Size);
    if (Pixels.empty()) return {};

    PrepareIcon(Pixels);
    return Pixels;
}
}

std::vector<DWORD> LoadStepIcon(const std::wstring& Step, int Size)
{
    const std::pair Key(Step, Size);
    const ULONGLONG Now = GetTickCount64();
    {
        const std::lock_guard Guard(Lock);
        if (const auto Known = Kept.find(Key); Known != Kept.end() && Now - Known->second.Time < KeepTime) return Known->second.Pixels;
    }
    std::vector<DWORD> Pixels = ReadStepIcon(Step, Size);
    // A website icon may still arrive.
    if (Pixels.empty() || Step.find(L"://") != std::wstring::npos) return Pixels;
    const std::lock_guard Guard(Lock);
    if (Kept.size() >= MaxKept) Kept.clear();
    Kept[Key] = { Pixels, Now };
    return Pixels;
}

void ForgetStepIcons()
{
    const std::lock_guard Guard(Lock);
    Kept.clear();
}

std::vector<DWORD> LoadShortcutIcon(const Shortcut& Item, int Size)
{
    if (!Item.Icon.empty())
    {
        std::vector<DWORD> Chosen = LoadPicture(Item.Icon, Size);
        if (Chosen.empty()) Chosen = LoadStepIcon(L"\"" + Item.Icon + L"\"", Size);
        if (!Chosen.empty()) return Chosen;
    }
    for (const std::wstring& Step : Item.Steps)
    {
        if (ReadWaitSeconds(Step) >= 0) continue;
        const std::vector<DWORD> Icon = LoadStepIcon(Step, Size);
        return Icon.empty() ? DrawSymbolIcon(DescribeStep(Step).Glyph, Size, GetAccentColor(false)) : Icon;
    }
    return DrawSymbolIcon(L"\uE8A7", Size, GetAccentColor(false));
}
