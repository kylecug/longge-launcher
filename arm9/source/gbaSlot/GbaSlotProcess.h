#pragma once
#include "services/process/IProcess.h"
#include "services/settings/IAppSettingsService.h"
#include "gui/font/nitroFont2.h"
#include "GbaCart.h"
#include "fileOps/FileOps.h"
#include "fat/ff.h"

/// @brief The GBA slot page: shows the cart and the console, lets the user pick
///        the game, the screen, the DS Lite brightness and the border, and
///        switches the console to GBA mode. A Longge SC cart first gets the
///        handoff block (clock, name, settings) in its SDRAM. Everything works
///        on the bottom screen alone; the top screen only adds details.
class GbaBrowser;

class alignas(32) GbaSlotProcess : public IProcess
{
public:
    explicit GbaSlotProcess(IAppSettingsService& appSettingsService);

    void Run() override;
    void Exit() override;

    /// @brief What the process does when it is started from the launcher: one job (its
    ///        own Home page is only for the stand-alone app). Set before Goto.
    enum class Request { Home, Launch, Check, Backup, Update, Rescue, Usb };
    static void SetRequest(Request request);

private:
    struct CountText
    {
        char text[40];
    };
    static CountText FormatCounts(const GbaHandoffResult& result);

    struct Clock
    {
        int year, month, day, hour, minute, second, weekDay;
        u32 timestamp; // seconds since 2000-01-01
    };

    IAppSettingsService& _appSettingsService;
    volatile bool _exit = false;

    const nft2_header_t* _font = nullptr;
    const nft2_header_t* _titleFont = nullptr;
    const nft2_header_t* _smallFont = nullptr;
    bool _zh = false;

    GbaCartInfo _cart;
    bool _dsiMode = false;
    bool _hasLevels = false;
    bool _bottom = false;
    int _level = 3;
    bool _border = true;
    bool _borderInfo = true;
    bool _changed = false;
    bool _hasUsb = false;
    bool _saveBackup = true;
    bool _sounds = true;
    char _game[FILE_PATH_MAX] = {}; // "gba:/..." or empty: the firmware's menu

    FATFS* _gbaFs = nullptr;
    bool _gbaMounted = false;
    int _gbaError = 0;
    char _flashText[48] = {}; // what the flash said, once read

    // home
    int _focus = 0;
    int _lastTile = 1;
    int _h16[4] = { -1, -1, -1, -1 };
    bool _redraw = true;
    bool _redrawTop = true;
    bool _redrawHints = false;
    int _topFocusWait = 0;

    u16 _accent = 0;
    u8 _accentRgb[3] = {};
    char _name[32] = {};

    const char* T(const char* en, const char* zh) const { return _zh ? zh : en; }

    void InitVideo();
    void MainLoop();
    /// @brief The one job the launcher asked for, in dialogs over a plain page; then back.
    void RunRequest(Request request);
    void DrawHome(bool hintsOnly = false);
    void DrawHomeTop(int parts = 7 /* pages::TOP_ALL */);
    void PlaceHomeCursor(bool jump);
    void OpenHomeItem(int focus);
    void Leave();
    void OpenSettings();
    void OpenTools();
    void OpenPicker();
    void OpenFiles();
    void Launch();
    void CartText(char* dst, int size, bool& warn) const;
    bool GbaCard() const;
    bool MountGba();
    void UnmountGba();
    void ShowGbaError();
    bool FlashReady();
    void CheckFirmware(GbaBrowser& browser);
    void BackupFlash(GbaBrowser& browser);
    void UpdateFirmware(GbaBrowser& browser);
    /// @brief Writes a whole .fw over a card nothing recognises (its start erased).
    void RescueFirmware(GbaBrowser& browser);
    int FindFirmwareFiles(char (*paths)[FILE_PATH_MAX], int max);
    void StartUsb();
    void UsbLoop();
    void SaveSettings();
    void RestoreLauncherBacklight();

    Clock ReadClock() const;
    void BuildHandoff(t_lg_handoff& handoff, const Clock& clock, int batteryLow) const;
    void FormatDate(char* dst, int size, const Clock& clock, bool withWeekDay) const;
};
