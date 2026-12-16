#pragma once
#include "../IRomBrowserController.h"

/// @brief View model for the rom browser app bar
class RomBrowserAppBarViewModel
{
public:
    explicit RomBrowserAppBarViewModel(IRomBrowserController* romBrowserController)
        : _romBrowserController(romBrowserController) { }

    void NavigateUp()
    {
        _romBrowserController->NavigateUp();
    }

    void ShowMenu()
    {
        _romBrowserController->ShowMenu();
    }

    void ShowDisplaySettings()
    {
        _romBrowserController->ShowDisplaySettings();
    }

    void GotoGbaSlot()
    {
        _romBrowserController->GotoGbaSlot();
    }

    BrowserPage GetPage() const { return _romBrowserController->GetPage(); }
    bool IsMultiSelect() const { return _romBrowserController->IsMultiSelect(); }
    u32 GetMarkedCount() const { return _romBrowserController->GetMarkedCount(); }
    bool IsPageAvailable(BrowserPage page) const { return _romBrowserController->IsPageAvailable(page); }

    constexpr RomBrowserLayout GetRomBrowserLayout() const
    {
        return _romBrowserController->GetRomBrowserDisplaySettings().layout;
    }

private:
    IRomBrowserController* _romBrowserController;
};
