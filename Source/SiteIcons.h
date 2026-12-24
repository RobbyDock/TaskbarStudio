#pragma once
#include <windows.h>
#include <string>
#include <vector>

// Keeps the icons of websites in Folder. Owner gets Message when a new icon arrives.
void OpenSiteIcons(const std::wstring& Folder, HWND Owner, UINT Message);

// Gets the icon of a website as premultiplied BGRA pixels. An unknown icon is empty and is fetched from the site itself.
std::vector<DWORD> LoadSiteIcon(const std::wstring& Address, int Size);

// Finds the address of the best icon in a web page. Returns an empty text when the page names none.
std::string FindIconAddress(const std::string& Page);

// Reads a picture or icon file in any format that Windows knows.
std::vector<DWORD> LoadPicture(const std::wstring& Path, int Size);
