#pragma once
#include "Shared.h"
#include <string>
#include <vector>

// Reads the locations found earlier. Returns false when this build is new.
bool ReadCachedOffsets(const std::wstring& DataFolder, const std::wstring& ModulePath, const std::vector<const wchar_t*>& Names, size_t Required, ModuleOffsets& Offsets);

enum class ResolveStatus
{
    Found,
    // Trying again later can help.
    NotReachable,
    // This Windows version misses a function.
    NotSupported,
};

// Finds functions in a Windows module by their decorated names.
// Only the first names, up to the required count, must exist.
// Downloads Microsoft's public symbols when the build is new.
ResolveStatus ResolveOffsets(const std::wstring& DataFolder, const std::wstring& ModulePath, const std::vector<const wchar_t*>& Names, size_t Required, ModuleOffsets& Offsets, std::wstring& Error);
