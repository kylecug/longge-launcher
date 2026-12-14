#pragma once
#include "services/process/IProcess.h"
#include "services/settings/IAppSettingsService.h"
#include "gui/font/nitroFont2.h"
#include "GbaCart.h"
#include "GbaFiles.h"
#include "fat/ff.h"

/// @brief The GBA slot page: shows the cart and the console, lets the user pick
///        the screen, the DS Lite brightness and the border, and switches the
///        console to GBA mode. A Longge SC cart first gets the handoff block
///        (clock, name, settings) in its SDRAM.
class GbaBrowser;

class alignas(32) GbaSlotProcess : public IProcess
{
public:
    explicit GbaSlotProcess(IAppSettingsService& appSettingsService);

    void Run() override;
    void Exit() override;

private:
    enum Item
    {
        ITEM_SCREEN,
        ITEM_BRIGHTNESS,
        ITEM_BORDER,
        ITEM_BORDER_INFO,
        ITEM_GAME,
        ITEM_SAVE_BACKUP,
        ITEM_BACK,
        ITEM_TOOLS,
        ITEM_LAUNCH,
        ITEM_COUNT
    };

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
    bool _zh = false;
    bool _zhUsb = false;

    GbaCartInfo _cart;
    bool _dsiMode = false;
    bool _hasLevels = false;
    bool _bottom = false;
    int _level = 3;
    bool _border = true;
    bool _borderInfo = true;
    bool _changed = false;
    bool _hasUsb = false;
    bool _usb = false;
    bool _saveBackup = true;
    char _game[GBA_PATH_MAX] = {}; // "gba:/..." or empty: the firmware's menu

    FATFS* _gbaFs = nullptr;
    bool _gbaMounted = false;
    int _gbaError = 0;
    bool _saveBackupWarned = false;
    u16 _usbState = 0xFFFF;

    int _selected = ITEM_LAUNCH;
    u16 _prevKeys = 0;
    bool _prevTouch = false;
    int _touchOffFrames = 0;
    char _message[96] = {};
    int _messageFrames = 0;
    int _lastSecond = -1;
    int _frame = 0;

    u16 _accent = 0;
    u8 _accentRgb[3] = {};
    char _name[32] = {};

    const char* T(const char* en, const char* zh) const { return _zh ? zh : en; }

    void InitVideo();
    void MainLoop();
    void HandleInput();
    void ChangeItem(int item, int direction);
    void Activate(int item);
    void ActivateItem(int item);
    void SyncInput();
    bool PenDown(bool touching);
    void ShowMessage(const char* text);
    void DrawTop();
    void DrawTopClock();
    void DrawBottom();
    void Launch();
    bool MountGba();
    void UnmountGba();
    void OpenPicker();
    void OpenTools();
    void OpenFiles();
    void ShowGbaError();
    bool FlashReady(GbaBrowser& browser);
    void CheckFirmware(GbaBrowser& browser);
    void BackupFlash(GbaBrowser& browser);
    void UpdateFirmware(GbaBrowser& browser);
    int FindFirmwareFiles(char (*paths)[GBA_PATH_MAX], int max);
    void StartUsb();
    void DrawUsb();
    void UsbLoop();
    void SaveSettings();
    void RestoreLauncherBacklight();

    Clock ReadClock() const;
    void BuildHandoff(t_lg_handoff& handoff, const Clock& clock, int batteryLow) const;
    void FormatDate(char* dst, int size, const Clock& clock, bool withWeekDay) const;
};
