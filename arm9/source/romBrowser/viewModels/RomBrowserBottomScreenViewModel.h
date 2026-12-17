#pragma once
#include "core/SharedPtr.h"
#include "../RomBrowserController.h"
#include "RomBrowserViewModel.h"
#include "RomBrowserAppBarViewModel.h"

class ICoverRepository;

/// @brief View model for the rom browser bottom screen
class RomBrowserBottomScreenViewModel
{
public:
    RomBrowserBottomScreenViewModel(IRomBrowserController* romBrowserController)
        : _romBrowserController(romBrowserController)
        , _romBrowserAppBarViewModel(romBrowserController) { }

    bool IsRomBrowserVisible() const
    {
        auto state = _romBrowserController->GetStateMachine().GetCurrentState();
        return state == RomBrowserState::Browser
            || state == RomBrowserState::GameInfo
            || state == RomBrowserState::DisplaySettings
            || state == RomBrowserState::Recents
            || state == RomBrowserState::Favorites
            || state == RomBrowserState::Statistics
            || state == RomBrowserState::DeleteConfirm
            || state == RomBrowserState::Menu
            || state == RomBrowserState::About
            || state == RomBrowserState::SavePicker
            || state == RomBrowserState::GlobalSettings
            || state == RomBrowserState::FileMenu
            || state == RomBrowserState::Launching
            // the old list stays while the next folder is read, then is pushed out by it;
            // at boot there is no list yet, and nothing may use the empty view model
            || (state == RomBrowserState::LoadingFolder
                && _romBrowserController->GetRomBrowserViewModel().IsValid())
            || state == RomBrowserState::GoingToSettingsScreen;
    }

    const SharedPtr<RomBrowserViewModel>& GetRomBrowserViewModel()
    {
        return _romBrowserController->GetRomBrowserViewModel();
    }

    IRomBrowserController* GetController() const { return _romBrowserController; }

    RomBrowserAppBarViewModel* GetRomBrowserAppBarViewModel()
    {
        return &_romBrowserAppBarViewModel;
    }

    void NavigateUp()
    {
        _romBrowserController->NavigateUp();
    }

    void LaunchRandomGame()
    {
        _romBrowserController->LaunchRandomGame();
    }

private:
    IRomBrowserController* _romBrowserController;
    RomBrowserAppBarViewModel _romBrowserAppBarViewModel;
};
