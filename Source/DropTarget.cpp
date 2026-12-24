#include "DropTarget.h"
#include "FolderLinks.h"
#include "TaskbarWindows.h"
#include <shlobj.h>
#include <wrl/client.h>
#include <wrl/implements.h>

using namespace Microsoft::WRL;

namespace
{
std::wstring ReadName(IShellItem* Item, SIGDN Kind)
{
    PWSTR Text = nullptr;
    std::wstring Result;
    if (SUCCEEDED(Item->GetDisplayName(Kind, &Text))) Result = Text;
    CoTaskMemFree(Text);
    return Result;
}

// Turns a shell item into a shortcut step. Empty for items that can't be opened.
std::wstring MakeStep(IShellItem* Item)
{
    ComPtr<IShellItem> Parent;
    ComPtr<IShellItem> Apps;
    int Order = 1;
    if (SUCCEEDED(Item->GetParent(&Parent)) && SUCCEEDED(SHGetKnownFolderItem(FOLDERID_AppsFolder, KF_FLAG_DEFAULT, nullptr, IID_PPV_ARGS(&Apps))) && SUCCEEDED(Parent->Compare(Apps.Get(), SICHINT_CANONICAL, &Order)) && Order == 0)
    {
        const std::wstring Id = ReadName(Item, SIGDN_PARENTRELATIVEPARSING);
        return Id.empty() ? L"" : L"\"shell:AppsFolder\\" + Id + L"\"";
    }
    const std::wstring File = ReadName(Item, SIGDN_FILESYSPATH);
    // A folder of the taskbar cannot go into another one.
    if (!File.empty()) return ReadFolderLink(File) ? L"" : L"\"" + File + L"\"";
    const std::wstring Place = ReadName(Item, SIGDN_DESKTOPABSOLUTEPARSING);
    return Place.rfind(L"::{", 0) == 0 ? L"\"shell:" + Place + L"\"" : L"";
}

std::vector<std::wstring> ReadSteps(IDataObject* Data)
{
    std::vector<std::wstring> Steps;
    FORMATETC Format = { static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_INETURLW)), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM Medium = {};
    if (SUCCEEDED(Data->GetData(&Format, &Medium)))
    {
        if (const auto Text = static_cast<const wchar_t*>(GlobalLock(Medium.hGlobal)))
        {
            const std::wstring Address(Text, wcsnlen(Text, GlobalSize(Medium.hGlobal) / sizeof(wchar_t)));
            if (Address.rfind(L"http", 0) == 0 && Address.find_first_of(L" \"") == std::wstring::npos) Steps.push_back(Address);
            GlobalUnlock(Medium.hGlobal);
        }
        ReleaseStgMedium(&Medium);
    }
    if (!Steps.empty()) return Steps;

    ComPtr<IShellItemArray> Items;
    DWORD Count = 0;
    if (FAILED(SHCreateShellItemArrayFromDataObject(Data, IID_PPV_ARGS(&Items))) || FAILED(Items->GetCount(&Count))) return Steps;
    for (DWORD Index = 0; Index < Count && Index < ShortcutStore::MaxSteps; Index++)
    {
        ComPtr<IShellItem> Item;
        if (FAILED(Items->GetItemAt(Index, &Item))) continue;
        const std::wstring Step = MakeStep(Item.Get());
        if (!Step.empty()) Steps.push_back(Step);
    }
    return Steps;
}

// Shows a text next to the mouse, the same way File Explorer does.
void SetDropText(IDataObject* Data, DROPIMAGETYPE Type, std::wstring Text)
{
    HGLOBAL Memory = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, sizeof(DROPDESCRIPTION));
    if (!Memory) return;
    if (const auto Description = static_cast<DROPDESCRIPTION*>(GlobalLock(Memory)))
    {
        // A percent sign has a special meaning in this text.
        for (size_t At = Text.find(L'%'); At != std::wstring::npos; At = Text.find(L'%', At + 2)) Text.insert(At, 1, L'%');
        Description->type = Type;
        wcsncpy_s(Description->szMessage, Text.c_str(), _TRUNCATE);
        GlobalUnlock(Memory);
    }
    FORMATETC Format = { static_cast<CLIPFORMAT>(RegisterClipboardFormatW(CFSTR_DROPDESCRIPTION)), nullptr, DVASPECT_CONTENT, -1, TYMED_HGLOBAL };
    STGMEDIUM Medium = {};
    Medium.tymed = TYMED_HGLOBAL;
    Medium.hGlobal = Memory;
    if (FAILED(Data->SetData(&Format, &Medium, TRUE))) GlobalFree(Memory);
}

class WindowDropTarget : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IDropTarget>
{
public:
    WindowDropTarget(HWND Owner, std::function<std::wstring()> Text, DropHandler Action) : Window(Owner), Label(std::move(Text)), OnDrop(std::move(Action))
    {
        CoCreateInstance(CLSID_DragDropHelper, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Helper));
    }

    IFACEMETHODIMP DragEnter(IDataObject* Object, DWORD, POINTL Point, DWORD* Effect) override
    {
        Data = Object;
        Steps = ReadSteps(Object);
        *Effect = GetEffect(*Effect);
        SetDropText(Object, *Effect ? DROPIMAGE_COPY : DROPIMAGE_NONE, *Effect ? Label() : L"");
        POINT Position = { Point.x, Point.y };
        if (Helper) Helper->DragEnter(Window, Object, &Position, *Effect);
        return S_OK;
    }

    IFACEMETHODIMP DragOver(DWORD, POINTL Point, DWORD* Effect) override
    {
        *Effect = GetEffect(*Effect);
        POINT Position = { Point.x, Point.y };
        if (Helper) Helper->DragOver(&Position, *Effect);
        return S_OK;
    }

    IFACEMETHODIMP DragLeave() override
    {
        if (Data) SetDropText(Data.Get(), DROPIMAGE_INVALID, L"");
        if (Helper) Helper->DragLeave();
        Data = nullptr;
        Steps.clear();
        return S_OK;
    }

    IFACEMETHODIMP Drop(IDataObject* Object, DWORD, POINTL Point, DWORD* Effect) override
    {
        *Effect = GetEffect(*Effect);
        POINT Position = { Point.x, Point.y };
        if (Helper) Helper->Drop(Object, &Position, *Effect);
        const std::vector<std::wstring> Dropped = std::move(Steps);
        Data = nullptr;
        Steps.clear();
        if (*Effect) OnDrop(Dropped);
        return S_OK;
    }

private:
    DWORD GetEffect(DWORD Allowed) const
    {
        if (Steps.empty()) return DROPEFFECT_NONE;
        return Allowed & DROPEFFECT_LINK ? DROPEFFECT_LINK : Allowed & DROPEFFECT_COPY ? DROPEFFECT_COPY : DROPEFFECT_NONE;
    }

    HWND Window;
    std::function<std::wstring()> Label;
    DropHandler OnDrop;
    ComPtr<IDropTargetHelper> Helper;
    ComPtr<IDataObject> Data;
    std::vector<std::wstring> Steps;
};

class TaskbarDragSource : public RuntimeClass<RuntimeClassFlags<ClassicCom>, IDropSource>
{
public:
    explicit TaskbarDragSource(std::function<void(POINT)> Move) : OnMove(std::move(Move)) {}

    IFACEMETHODIMP QueryContinueDrag(BOOL Escape, DWORD Keys) override
    {
        if (Escape) return DRAGDROP_S_CANCEL;
        POINT Cursor;
        GetCursorPos(&Cursor);
        if (Keys & MK_LBUTTON)
        {
            OnMove(Cursor);
            return S_OK;
        }
        // Other places would make a shortcut of the file.
        return IsTaskbar(GetAncestor(WindowFromPoint(Cursor), GA_ROOT)) ? DRAGDROP_S_DROP : DRAGDROP_S_CANCEL;
    }

    // The taskbar keeps the normal arrow while the user moves a button.
    IFACEMETHODIMP GiveFeedback(DWORD) override
    {
        SetCursor(LoadCursorW(nullptr, IDC_ARROW));
        return S_OK;
    }

private:
    std::function<void(POINT)> OnMove;
};
}

bool AcceptDrops(HWND Window, std::function<std::wstring()> Label, DropHandler Drop)
{
    const auto Target = Make<WindowDropTarget>(Window, std::move(Label), std::move(Drop));
    return Target && SUCCEEDED(RegisterDragDrop(Window, Target.Get()));
}

bool DragToTaskbar(const std::wstring& Path, std::function<void(POINT Cursor)> Move)
{
    ComPtr<IShellItem> Item;
    ComPtr<IDataObject> Data;
    if (FAILED(SHCreateItemFromParsingName(Path.c_str(), nullptr, IID_PPV_ARGS(&Item))) || FAILED(Item->BindToHandler(nullptr, BHID_DataObject, IID_PPV_ARGS(&Data)))) return false;
    DWORD Effect = 0;
    return DoDragDrop(Data.Get(), Make<TaskbarDragSource>(std::move(Move)).Get(), DROPEFFECT_COPY | DROPEFFECT_LINK, &Effect) == DRAGDROP_S_DROP && Effect;
}
