#pragma once

// The registration that makes Explorer load the add-on for the current user.
constexpr wchar_t LoaderFile[] = L"TaskbarStudioLoader.dll";
constexpr wchar_t LoaderClassKey[] = L"Software\\Classes\\CLSID\\{B7C2E5D4-5A0E-4F5B-9D43-2A6E81C7F390}";
constexpr wchar_t LoaderExtensionKey[] = L"Software\\Classes\\Drive\\shellex\\FolderExtensions\\{B7C2E5D4-5A0E-4F5B-9D43-2A6E81C7F390}";
