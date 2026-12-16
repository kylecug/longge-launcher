#include "common.h"
#include "romBrowser/IRomBrowserController.h"
#include "RomBrowserViewModel.h"
#include "romBrowser/FileType/Nds/NdsFileType.h"
#include "RomBrowserItemViewModel.h"

void RomBrowserItemViewModel::Activate()
{
    if (_index >= 0)
    {
        auto& fileInfoManager = _romBrowserController->GetRomBrowserViewModel()->GetFileInfoManager();
        const auto& item = fileInfoManager.GetItem(_index);
        if (_romBrowserController->IsMultiSelect())
        {
            // marking: A picks and drops items, nothing opens
            _romBrowserController->ToggleMark(item.GetFileName());
            return;
        }
        if (item.GetFileType()->GetClassification() == FileTypeClassification::Folder)
        {
            _romBrowserController->NavigateToPath(item.GetFileName());
        }
        else
        {
            _romBrowserController->LaunchFile(item, GetGameCode(fileInfoManager));
        }
    }
}

void RomBrowserItemViewModel::ToggleFavorite()
{
    if (_index >= 0)
    {
        auto& fileInfoManager = _romBrowserController->GetRomBrowserViewModel()->GetFileInfoManager();
        const auto& item = fileInfoManager.GetItem(_index);
        if (item.GetFileType()->GetClassification() == FileTypeClassification::Game)
        {
            _romBrowserController->ToggleFavorite(item, GetGameCode(fileInfoManager));
        }
    }
}

void RomBrowserItemViewModel::ToggleCompleted()
{
    if (_index >= 0)
    {
        auto& fileInfoManager = _romBrowserController->GetRomBrowserViewModel()->GetFileInfoManager();
        const auto& item = fileInfoManager.GetItem(_index);
        if (item.GetFileType()->GetClassification() == FileTypeClassification::Game)
        {
            _romBrowserController->ToggleCompleted(item, GetGameCode(fileInfoManager));
        }
    }
}

const char* RomBrowserItemViewModel::GetGameCode(FileInfoManager& fileInfoManager) const
{
    if (!fileInfoManager.IsFileInfoLoaded(_index))
        return nullptr;
    const auto* info = fileInfoManager.GetInternalFileInfo(_index);
    return info ? info->GetGameCode() : nullptr;
}

void RomBrowserItemViewModel::ShowGameInfo()
{
    if (_index >= 0)
    {
        const auto& item = _romBrowserController->GetRomBrowserViewModel()->GetFileInfoManager().GetItem(_index);
        if (item.GetFileType() == &NdsFileType::sInstance)
        {
            _romBrowserController->ShowGameInfo(item);
        }
    }
}

void RomBrowserItemViewModel::ShowMenu()
{
    // the menu acts on the selected item, which is this one while it has focus
    _romBrowserController->ShowMenu();
}
