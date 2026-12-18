#pragma once
#include "services/process/IProcess.h"
#include "services/settings/IAppSettingsService.h"
#include "gui/font/nitroFont2.h"
#include "GbaCart.h"
#include "fileOps/FileOps.h"

/// @brief The switch of the console to GBA mode. The launcher has done the asking (the cart, the
///        firmware version, the save backup: see GbaTools::Prepare); this writes the handoff block
///        (clock, name, settings) into a Longge SC cart's SDRAM, draws the border and hands the
///        console over to the ARM7. It has no screen of its own but the border.
class alignas(32) GbaSlotProcess : public IProcess
{
public:
    explicit GbaSlotProcess(IAppSettingsService& appSettingsService);

    void Run() override;
    void Exit() override;

private:
    struct Clock
    {
        int year, month, day, hour, minute, second, weekDay;
        u32 timestamp; // seconds since 2000-01-01
    };

    IAppSettingsService& _appSettingsService;
    volatile bool _exit = false;

    const nft2_header_t* _font = nullptr;
    bool _zh = false;

    GbaCartInfo _cart;
    bool _dsiMode = false;
    bool _hasLevels = false;
    bool _bottom = false;
    int _level = 3;
    bool _border = true;
    bool _borderInfo = true;
    char _game[FILE_PATH_MAX] = {}; // "gba:/...", "nor:<name>" or empty: the firmware's menu

    u8 _accentRgb[3] = {};
    char _name[32] = {};

    void InitVideo();
    void Launch();
    void Leave();
    Clock ReadClock() const;
    void BuildHandoff(t_lg_handoff& handoff, const Clock& clock, int batteryLow) const;
    void FormatDate(char* dst, int size, const Clock& clock, bool withWeekDay) const;
};
