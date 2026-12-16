#pragma once
#include <string>
#include <vector>
#include "romBrowser/BrowserPage.h"

/// @brief What SELECT's file menu asks FileOpsProcess to do.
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

/// @brief The request, written by the launcher right before it hands the screens to the
///        process (which brings them back) and kept in main memory meanwhile.
struct FileActionRequest
{
    FileAction action = FileAction::None;
    /// @brief The items it is about: full paths ("fat:/Games/a.nds", "gba:/roms/b.gba").
    std::vector<std::string> items;
    /// @brief For Paste: the folder, and whether the clipboard was cut.
    std::string targetDir;
    bool cut = false;
};

/// @brief What is on the clipboard: it outlives the process that pastes it.
struct FileClipboard
{
    std::vector<std::string> items;
    bool cut = false;
};

/// @brief Where the launcher shows its list again after the process: the page and the folder.
struct FileResume
{
    bool valid = false;
    BrowserPage page = BrowserPage::NdsSd;
    std::string path;
};

extern FileActionRequest gFileActionRequest;
extern FileClipboard gFileClipboard;
extern FileResume gFileResume;
