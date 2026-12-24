// Explorer loads this add-on when it starts. It loads the hook DLL before the first taskbar exists.
#include <windows.h>
#include <string>

namespace
{
HMODULE Module;

// Other programs and extra Explorer processes load the add-on too. They get nothing.
bool IsNewShell()
{
    wchar_t Program[MAX_PATH] = L"";
    wchar_t Shell[MAX_PATH] = L"";
    GetModuleFileNameW(nullptr, Program, MAX_PATH);
    GetWindowsDirectoryW(Shell, MAX_PATH);
    return _wcsicmp(Program, (std::wstring(Shell) + L"\\explorer.exe").c_str()) == 0 && !FindWindowW(L"Shell_TrayWnd", nullptr) && !GetSystemMetrics(SM_CLEANBOOT);
}

void Connect()
{
    wchar_t Path[MAX_PATH] = L"";
    const DWORD Length = GetModuleFileNameW(Module, Path, MAX_PATH);
    const wchar_t* Name = wcsrchr(Path, L'\\');
    if (!Length || Length >= MAX_PATH || !Name) return;
    const HMODULE Hook = LoadLibraryW((std::wstring(Path, static_cast<size_t>(Name - Path)) + L"\\TaskbarStudioHook.dll").c_str());
    if (const auto Start = Hook ? reinterpret_cast<void (*)()>(GetProcAddress(Hook, "ConnectAtStart")) : nullptr) Start();
}
}

BOOL WINAPI DllMain(HINSTANCE Instance, DWORD Reason, void*)
{
    if (Reason != DLL_PROCESS_ATTACH) return TRUE;
    Module = Instance;
    DisableThreadLibraryCalls(Instance);
    return TRUE;
}

// There is nothing to create. The call only means that Explorer is starting.
STDAPI DllGetClassObject(REFCLSID, REFIID, void** Object)
{
    static LONG Asked;
    if (Object) *Object = nullptr;
    if (!InterlockedExchange(&Asked, 1) && IsNewShell()) Connect();
    return CLASS_E_CLASSNOTAVAILABLE;
}

STDAPI DllCanUnloadNow() { return S_OK; }
