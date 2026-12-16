#pragma once
#include "../IRomBrowserController.h"

/// @brief View model for the file menu SELECT opens: marking, the clipboard and the file
///        actions, all on the folder of the card shown.
class FileMenuViewModel
{
public:
    explicit FileMenuViewModel(IRomBrowserController* romBrowserController)
        : _romBrowserController(romBrowserController) { }

    void Close() { _romBrowserController->HideFileMenu(); }

    bool IsMultiSelect() const { return _romBrowserController->IsMultiSelect(); }
    void ToggleMultiSelect()
    {
        _romBrowserController->SetMultiSelect(!IsMultiSelect());
        Close();
    }
    void MarkAll()
    {
        _romBrowserController->SetMultiSelect(true);
        _romBrowserController->MarkAll();
        Close();
    }
    void ClearMarks()
    {
        _romBrowserController->ClearMarks();
        Close();
    }
    u32 GetMarkedCount() const { return _romBrowserController->GetMarkedCount(); }
    u32 GetTargetCount() const { return _romBrowserController->GetTargetCount(); }
    u32 GetClipboardCount() const { return _romBrowserController->GetClipboardCount(); }

    void Copy(bool cut)
    {
        _romBrowserController->CopyToClipboard(cut);
        Close();
    }
    void Paste() { _romBrowserController->RunFileAction(FileAction::Paste); }
    void Rename() { _romBrowserController->RunFileAction(FileAction::Rename); }
    void NewFolder() { _romBrowserController->RunFileAction(FileAction::NewFolder); }
    void Info() { _romBrowserController->RunFileAction(FileAction::Info); }
    void Delete()
    {
        // one game: the delete sheet of the menu, which knows the saves that go with it
        if (_romBrowserController->IsTargetAGame())
            _romBrowserController->RequestDeleteSelected();
        else
            _romBrowserController->RunFileAction(FileAction::Delete);
    }

private:
    IRomBrowserController* _romBrowserController;
};
