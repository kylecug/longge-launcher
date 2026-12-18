#pragma once
#include <string>
#include <vector>
#include "romBrowser/BrowserPage.h"

/// @brief What SELECT's file menu asks of a FileJob.
enum class FileAction
{
    None,
    /// @brief Copy or move the clipboard into the folder shown.
    Paste,
    Rename,
    NewFolder,
    Delete,
    /// @brief Size, date and attributes of the item, the contents of a folder.
    Info
};

/// @brief The request, as the launcher gathers it when a file action is picked.
struct FileActionRequest
{
    FileAction action = FileAction::None;
    /// @brief The items it is about: full paths ("fat:/Games/a.nds", "gba:/roms/b.gba").
    std::vector<std::string> items;
    /// @brief For Paste: the folder, and whether the clipboard was cut.
    std::string targetDir;
    bool cut = false;
};

/// @brief What is on the clipboard.
struct FileClipboard
{
    std::vector<std::string> items;
    bool cut = false;
};

extern FileClipboard gFileClipboard;

class FileJob;

/// @brief Does the action on the job thread, asking through the job's windows.
void fileActions_run(FileJob& job, const FileActionRequest& request);
