#pragma once
#include "Shortcuts.h"
#include <map>

// A saved setup. It names no display, device or user, so that it can be shared.
struct Backup
{
    using Values = std::map<std::wstring, int>;

    // The settings of each display, from left to right.
    std::vector<Values> Displays;
    // Everything else, by section.
    std::map<std::wstring, Values> Sections;
    std::vector<Shortcut> Folders;
    std::vector<Shortcut> Shortcuts;
};

constexpr wchar_t BackupExtension[] = L"taskbarstudio";

bool WriteBackup(const std::wstring& Path, const Backup& Setup);

// Returns false when the file is not a saved setup. Values must still be checked.
bool ReadBackup(const std::wstring& Path, Backup& Setup);

// Whether a step opens a file or runs a command. Apps from Start, websites and waits do not.
bool RunsCommand(const std::wstring& Step);

// Lists the steps that open files or run commands, each one once.
std::vector<std::wstring> ListCommands(const Backup& Setup);

// Leaves out these steps, and every shortcut that needs one.
void RemoveCommands(Backup& Setup);
