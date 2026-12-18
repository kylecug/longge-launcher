#include "common.h"
#include <string.h>
#include <memory>
#include <nds/system.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/sys/sysPower.h>
#include <libtwl/rtos/rtosIrq.h>
#include "core/Environment.h"
#include "core/mini-printf.h"
#include "themes/DefaultFontRepository.h"
#include "services/process/ProcessManager.h"
#include "backlightIpc.h"
#include "rtcIpc.h"
#include "Version.h"
#include "VBlank.h"
#include "App.h"
#include "gbaSlotIpc.h"
#include "GbaText.h"
#include "GbaBorder.h"
#include "GbaSlotProcess.h"
#include "GbaTools.h"

// Both engines show one 256x192 16 bit bitmap on BG3 (mode 5), as the border
// itself is drawn later. The main engine is the bottom screen in the launcher.
#define REG_DISPCNT_A       (*(vu32*)0x04000000)
#define REG_DISPCNT_B       (*(vu32*)0x04001000)
#define REG_BG3CNT_A        (*(vu16*)0x0400000E)
#define REG_BG3CNT_B        (*(vu16*)0x0400100E)
#define REG_BLDCNT_A        (*(vu16*)0x04000050)
#define REG_BLDCNT_B        (*(vu16*)0x04001050)
#define REG_MASTER_BRIGHT_A (*(vu16*)0x0400006C)
#define REG_MASTER_BRIGHT_B (*(vu16*)0x0400106C)
#define DISPCNT_BITMAP_BG3  (0x10000 | 5 | (1 << 11))
#define BG3CNT_BMP16_256    ((1 << 14) | (1 << 7) | (1 << 2))

#define TOP_FB              ((vu16*)0x06200000)
#define BORDER_FB_0         ((vu16*)0x06000000)
#define BORDER_FB_1         ((vu16*)0x06020000)

#define CUSTOM_BORDER_PATH  "/_pico/longge/gbaborder.bmp"

extern ProcessManager gProcessManager;

// The DS favourite colours, as the DS menu shows them
static const u8 kFavoriteColors[16][3] =
{
    { 0x61, 0x82, 0x9A }, { 0xBA, 0x49, 0x00 }, { 0xFB, 0x00, 0x18 }, { 0xFB, 0x8A, 0xFB },
    { 0xFB, 0x92, 0x00 }, { 0xF3, 0xE3, 0x00 }, { 0xAA, 0xFB, 0x00 }, { 0x00, 0xFB, 0x00 },
    { 0x00, 0xA2, 0x38 }, { 0x49, 0xDB, 0x8A }, { 0x30, 0xBA, 0xF3 }, { 0x00, 0x59, 0xF3 },
    { 0x00, 0x00, 0x92 }, { 0x8A, 0x00, 0xD3 }, { 0xD3, 0x00, 0xEB }, { 0xFB, 0x00, 0x92 }
};

static const char* const kWeekDaysEn[7] = { "Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat" };
static const char* const kWeekDaysZh[7] = { "周日", "周一", "周二", "周三", "周四", "周五", "周六" };
static const char* const kLanguagesEn[8] =
    { "Japanese", "English", "French", "German", "Italian", "Spanish", "Chinese", "Korean" };
static const char* const kLanguagesZh[8] =
    { "日语", "英语", "法语", "德语", "意大利语", "西班牙语", "中文", "韩语" };

// every Chinese character the border and the handoff say: Chinese only when all of them have glyphs
// (the built-in fonts are Japanese; simplified characters need /_pico/fonts/cjk.nft2)
static const char kBorderChinese[] = "年月日周一二三四五六电量低时间未传至卡带生快乐，！";

static u32 daysSince1970(int year, int month, int day)
{
    year -= month <= 2;
    int era = year / 400;
    int yoe = year - era * 400;
    int doy = (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
    int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

static int bcd(u8 value)
{
    return (value >> 4) * 10 + (value & 0xF);
}

/// @brief UTF-16 to UTF-8, NUL terminated, never splitting a character.
static void utf16ToUtf8(const s16* src, int length, char* dst, int dstSize)
{
    int out = 0;
    for (int i = 0; i < length && src[i] != 0; i++)
    {
        u32 c = (u16)src[i];
        int need = c < 0x80 ? 1 : (c < 0x800 ? 2 : 3);
        if (out + need >= dstSize)
            break;
        if (need == 1)
        {
            dst[out++] = (char)c;
        }
        else if (need == 2)
        {
            dst[out++] = (char)(0xC0 | (c >> 6));
            dst[out++] = (char)(0x80 | (c & 0x3F));
        }
        else
        {
            dst[out++] = (char)(0xE0 | (c >> 12));
            dst[out++] = (char)(0x80 | ((c >> 6) & 0x3F));
            dst[out++] = (char)(0x80 | (c & 0x3F));
        }
    }
    dst[out] = 0;
}

/// @brief Copies UTF-8 text, cut at a character boundary to fit.
static void copyUtf8(char* dst, int dstSize, const char* src)
{
    int length = strlen(src);
    if (length >= dstSize)
    {
        length = dstSize - 1;
        while (length > 0 && ((u8)src[length] & 0xC0) == 0x80)
            length--;
    }
    memcpy(dst, src, length);
    dst[length] = 0;
}

GbaSlotProcess::GbaSlotProcess(IAppSettingsService& appSettingsService)
    : _appSettingsService(appSettingsService) { }

void GbaSlotProcess::Run()
{
    DefaultFontRepository fontRepository;
    _font = fontRepository.GetFont(FontType::Medium10);
    _zh = gbaText_canRender(_font, kBorderChinese);

    _dsiMode = Environment::IsDsiMode();
    _hasLevels = !_dsiMode && backlight_hasLevels();

    const auto& appSettings = _appSettingsService.GetAppSettings();
    // the bottom screen by default: some consoles have no working top screen
    _bottom = appSettings.gbaScreen >= 0 ? appSettings.gbaScreen == 1 : true;
    if (appSettings.gbaBacklight >= 0)
        _level = appSettings.gbaBacklight;
    else if (appSettings.backlightLevel >= 0)
        _level = appSettings.backlightLevel;
    else
        _level = PersonalData->defaultBrightness;
    _level &= 3;
    _border = appSettings.gbaBorder;
    _borderInfo = appSettings.gbaBorderInfo;
    copyUtf8(_game, sizeof(_game), appSettings.gbaGame.GetString());
    // a game of the Supercard's card ("gba:/...") or of its NOR flash ("nor:<name>")
    if (strncmp(_game, "gba:/", 5) && strncmp(_game, "nor:", 4))
        _game[0] = 0;

    int theme = PersonalData->theme & 15;
    _accentRgb[0] = kFavoriteColors[theme][0];
    _accentRgb[1] = kFavoriteColors[theme][1];
    _accentRgb[2] = kFavoriteColors[theme][2];

    s16 name[10];
    memcpy(name, (const void*)((u32)PersonalData + 6), sizeof(name)); // PersonalData->name, packed
    utf16ToUtf8(name, PersonalData->nameLen > 10 ? 10 : PersonalData->nameLen, _name, sizeof(_name));

    gbaIpc_init();
    if (!_dsiMode)
        _cart = GbaCart::Detect();

    InitVideo();
    Launch(); // comes back only when it could not start
    Leave();
}

void GbaSlotProcess::Exit()
{
    _exit = true;
}

void GbaSlotProcess::Leave()
{
    // give the launcher its video back
    for (int fade = 16; fade >= 0; fade -= 4)
    {
        VBlank::Wait();
        REG_MASTER_BRIGHT_A = 0x8000 | fade;
        REG_MASTER_BRIGHT_B = 0x8000 | fade;
    }
    REG_DISPCNT_A = DISPCNT_BITMAP_BG3;
    REG_BLDCNT_A = 0;
    mem_setVramEMapping(MEM_VRAM_E_LCDC);
    if (_hasLevels)
    {
        int level = _appSettingsService.GetAppSettings().backlightLevel;
        backlight_setLevel(level >= 0 ? level : PersonalData->defaultBrightness);
    }
    gProcessManager.Goto<App>();
    _exit = true;
}

void GbaSlotProcess::InitVideo()
{
    // engine A on the bottom screen, whatever the loader left: what matters is
    // drawn there, for consoles without a top screen
    REG_POWCNT &= ~POWCNT_DISP_MAIN_TOP_SUB_BOTTOM;

    REG_MASTER_BRIGHT_A = 0x8010; // from black
    REG_MASTER_BRIGHT_B = 0x8010;

    mem_setVramAMapping(MEM_VRAM_AB_MAIN_BG_00000);
    mem_setVramBMapping(MEM_VRAM_AB_MAIN_BG_20000);
    mem_setVramCMapping(MEM_VRAM_C_SUB_BG_00000);
    mem_setVramDMapping(MEM_VRAM_D_LCDC);
    // E: the sprites of the cursor (ui)
    mem_setVramEMapping(MEM_VRAM_E_MAIN_OBJ_00000);
    mem_setVramFMapping(MEM_VRAM_FG_LCDC);
    mem_setVramGMapping(MEM_VRAM_FG_LCDC);
    mem_setVramHMapping(MEM_VRAM_H_LCDC);
    mem_setVramIMapping(MEM_VRAM_I_LCDC);

    REG_BLDCNT_A = 0;
    REG_BLDCNT_B = 0;
    REG_DISPCNT_A = DISPCNT_BITMAP_BG3;
    REG_DISPCNT_B = DISPCNT_BITMAP_BG3;
    REG_BG3CNT_A = BG3CNT_BMP16_256;
    REG_BG3CNT_B = BG3CNT_BMP16_256;
    // identity affine matrix, no scroll
    *(vu16*)0x04000030 = 0x100; *(vu16*)0x04000032 = 0; *(vu16*)0x04000034 = 0; *(vu16*)0x04000036 = 0x100;
    *(vu32*)0x04000038 = 0; *(vu32*)0x0400003C = 0;
    *(vu16*)0x04001030 = 0x100; *(vu16*)0x04001032 = 0; *(vu16*)0x04001034 = 0; *(vu16*)0x04001036 = 0x100;
    *(vu32*)0x04001038 = 0; *(vu32*)0x0400103C = 0;
}

GbaSlotProcess::Clock GbaSlotProcess::ReadClock() const
{
    rtc_datetime_t dateTime;
    rtc_readDateTime(&dateTime);
    Clock clock;
    clock.year = 2000 + bcd(dateTime.date.year);
    clock.month = bcd(dateTime.date.month);
    clock.day = bcd(dateTime.date.monthDay);
    clock.hour = bcd(dateTime.time.hour & 0x3F);
    clock.minute = bcd(dateTime.time.minute);
    clock.second = bcd(dateTime.time.second);
    if (clock.month < 1 || clock.month > 12)
        clock.month = 1;
    if (clock.day < 1 || clock.day > 31)
        clock.day = 1;
    if (clock.hour > 23)
        clock.hour = 0;
    u32 days = daysSince1970(clock.year, clock.month, clock.day);
    clock.weekDay = (days + 4) % 7; // 1970-01-01 was a Thursday
    clock.timestamp = (days - daysSince1970(2000, 1, 1)) * 86400u
        + clock.hour * 3600 + clock.minute * 60 + clock.second;
    return clock;
}

void GbaSlotProcess::FormatDate(char* dst, int size, const Clock& clock, bool withWeekDay) const
{
    if (_zh)
    {
        mini_snprintf(dst, size, withWeekDay ? "%d年%d月%d日 %s" : "%d年%d月%d日",
            clock.year, clock.month, clock.day, kWeekDaysZh[clock.weekDay]);
    }
    else if (withWeekDay)
    {
        mini_snprintf(dst, size, "%s %d-%02d-%02d",
            kWeekDaysEn[clock.weekDay], clock.year, clock.month, clock.day);
    }
    else
    {
        mini_snprintf(dst, size, "%d-%02d-%02d", clock.year, clock.month, clock.day);
    }
}

void GbaSlotProcess::BuildHandoff(t_lg_handoff& h, const Clock& clock, int batteryLow) const
{
    memset(&h, 0, sizeof(h));
    h.magic = LGH_MAGIC;
    h.version = LGH_VERSION;
    h.size = sizeof(t_lg_handoff);
    h.flags = LGH_FLAG_TIME | (_border ? LGH_FLAG_BORDER : 0);

    mini_snprintf(h.launcher, sizeof(h.launcher), "Pico %s", LAUNCHER_VERSION); // 16 bytes

    h.model = _hasLevels ? LGH_MODEL_DSLITE : LGH_MODEL_DS;
    h.screen = _bottom ? 1 : 0;
    h.backlight = _hasLevels ? (u8)_level : 0xFF;
    h.nds_lang = PersonalData->language;
    h.bday_month = PersonalData->birthMonth;
    h.bday_day = PersonalData->birthDay;
    h.theme = PersonalData->theme & 15;
    h.battery_low = batteryLow > 0 ? 1 : 0;
    copyUtf8(h.name, sizeof(h.name), _name);
    h.ts = clock.timestamp;

    char row[96];
    char time[32];
    mini_snprintf(time, sizeof(time), "%d-%02d-%02d %02d:%02d:%02d",
        clock.year, clock.month, clock.day, clock.hour, clock.minute, clock.second);
    const char* modelEn = _hasLevels ? "DS Lite" : "DS (original)";
    const char* modelZh = _hasLevels ? "DS Lite" : "初代 DS";
    int lang = PersonalData->language & 7;
    char level[16];
    mini_snprintf(level, sizeof(level), "%d / 4", _level + 1);

    for (int zh = 0; zh < 2; zh++)
    {
        char (*rows)[48] = h.rows[zh];
        int n = 0;
        mini_snprintf(row, sizeof(row), zh ? "启动器：%s" : "Launcher: %s", h.launcher);
        copyUtf8(rows[n++], 48, row);
        mini_snprintf(row, sizeof(row), zh ? "主机：%s" : "Console: %s", zh ? modelZh : modelEn);
        copyUtf8(rows[n++], 48, row);
        mini_snprintf(row, sizeof(row), zh ? "NDS 时间：%s" : "NDS clock: %s", time);
        copyUtf8(rows[n++], 48, row);
        copyUtf8(rows[n++], 48, zh ? "现在时间：@T" : "Clock now: @T");
        mini_snprintf(row, sizeof(row), zh ? "名字：%s" : "Name: %s", _name[0] ? _name : "-");
        copyUtf8(rows[n++], 48, row);
        if (h.bday_month >= 1 && h.bday_month <= 12)
            mini_snprintf(row, sizeof(row), zh ? "生日：%d月%d日" : "Birthday: %d-%d", h.bday_month, h.bday_day);
        else
            mini_snprintf(row, sizeof(row), zh ? "生日：未设置" : "Birthday: not set");
        copyUtf8(rows[n++], 48, row);
        mini_snprintf(row, sizeof(row), zh ? "NDS 语言：%s" : "NDS language: %s",
            zh ? kLanguagesZh[lang] : kLanguagesEn[lang]);
        copyUtf8(rows[n++], 48, row);
        mini_snprintf(row, sizeof(row), zh ? "GBA 画面：%s" : "GBA screen: %s",
            zh ? (_bottom ? "下屏" : "上屏") : (_bottom ? "Bottom" : "Top"));
        copyUtf8(rows[n++], 48, row);
        mini_snprintf(row, sizeof(row), zh ? "亮度：%s" : "Brightness: %s",
            _hasLevels ? level : (zh ? "初代 DS 仅支持开关" : "on/off only"));
        copyUtf8(rows[n++], 48, row);
        mini_snprintf(row, sizeof(row), zh ? "边框：%s，电量：%s" : "Border: %s, battery: %s",
            zh ? (_border ? "开" : "关") : (_border ? "on" : "off"),
            batteryLow < 0 ? "?" : (batteryLow ? (zh ? "低" : "low") : (zh ? "正常" : "OK")));
        copyUtf8(rows[n++], 48, row);
    }

    // the game picked here: the firmware opens it at once (v0.65 on; a NOR game from v0.67 on)
    if (_game[0] && !strncmp(_game, "nor:", 4))
    {
        if (_cart.longgeVersion >= LONGGE_NOR_LAUNCH_VERSION)
        {
            copyUtf8(h.launch_path, sizeof(h.launch_path), "NOR:");
            int used = strlen(h.launch_path);
            copyUtf8(h.launch_path + used, sizeof(h.launch_path) - used, _game + 4);
        }
    }
    else if (_game[0] && _cart.longgeVersion >= LONGGE_LAUNCH_VERSION)
        copyUtf8(h.launch_path, sizeof(h.launch_path), _game + 4); // without "gba:"

    h.checksum = lgh_checksum((const volatile uint32_t*)&h, sizeof(h) / 4);
}

void GbaSlotProcess::Launch()
{
    // the launcher has asked about all this already (GbaTools::Prepare); a cart pulled out since stops it here
    if (_dsiMode)
        return;
    _cart = GbaCart::Detect();
    if (!_cart.present)
        return;

    // the SD card goes back to the firmware: the card ends in flash mode
    GbaCart::ClaimSlot();

    Clock clock = ReadClock();
    int batteryLow = gbaIpc_getBatteryLow();

    // What became of the handoff: written and read back, then read again
    // right before the switch. The seed tells this launch's test blocks from older ones.
    auto handoff = std::make_unique<t_lg_handoff>();
    GbaHandoffResult written, rechecked;
    u16 seed = (u16)(clock.timestamp * 7 + 1);
    if (_cart.superFw)
    {
        BuildHandoff(*handoff, clock, batteryLow);
        written = GbaCart::WriteHandoff(*handoff, seed);
    }

    // fade both screens out
    for (int fade = 0; fade <= 16; fade += 2)
    {
        VBlank::Wait();
        REG_MASTER_BRIGHT_A = 0x8000 | fade;
        REG_MASTER_BRIGHT_B = 0x8000 | fade;
    }

    if (_cart.superFw)
        rechecked = GbaCart::RecheckHandoff(*handoff, seed);

    // the page's slide, cursor and backdrop go: the border fills the screen
    *(vu32*)0x04000038 = 0;
    *(vu16*)0x05000000 = 0;
    REG_DISPCNT_A = DISPCNT_BITMAP_BG3;
    REG_BLDCNT_A = 0;
    mem_setVramEMapping(MEM_VRAM_E_LCDC);

    // The border: in GBA mode the console shows VRAM A and B in turn, with the
    // GBA picture written into the middle; what is around it stays.
    REG_DISPCNT_B = 0;
    if (_border)
    {
        char topLeft[48], topRight[40], bottomLeft[64], bottomRight[40], wish[80];
        char date[32];
        FormatDate(date, sizeof(date), clock, true);
        // the date and the weekday only: in GBA mode nothing redraws the
        // border, so a time would stand still
        copyUtf8(topLeft, sizeof(topLeft), date);
        copyUtf8(topRight, sizeof(topRight), _name);
        // Bottom left: a low battery, or a word when the clock and settings
        // didn't reach the cart (the firmware's NDS info page has the details)
        bool handoffFailed = _cart.superFw && !(written.Ok() && rechecked.Ok());
        if (handoffFailed)
            copyUtf8(bottomLeft, sizeof(bottomLeft), _zh ? "时间未传至卡带" : "clock not passed on");
        else if (batteryLow > 0)
            copyUtf8(bottomLeft, sizeof(bottomLeft), _zh ? "电量低" : "battery low");
        else
            bottomLeft[0] = 0;
        if (_cart.longgeVersion != 0)
            mini_snprintf(bottomRight, sizeof(bottomRight), "Longge SC v0.%02d", _cart.longgeVersion);
        else if (_cart.superFw)
            mini_snprintf(bottomRight, sizeof(bottomRight), "SuperFW");
        else
            copyUtf8(bottomRight, sizeof(bottomRight), _cart.title);

        GbaBorderInfo info;
        info.font = _font;
        info.showInfo = _borderInfo;
        info.topLeft = topLeft;
        info.topRight = topRight;
        info.bottomLeft = bottomLeft;
        info.bottomRight = bottomRight;
        info.warnBottomLeft = batteryLow > 0;
        info.accentR = _accentRgb[0];
        info.accentG = _accentRgb[1];
        info.accentB = _accentRgb[2];
        bool birthday = PersonalData->birthMonth == clock.month && PersonalData->birthDay == clock.day;
        if (birthday)
        {
            if (_name[0])
                mini_snprintf(wish, sizeof(wish), _zh ? "生日快乐，%s！" : "Happy birthday, %s!", _name);
            else
                copyUtf8(wish, sizeof(wish), _zh ? "生日快乐！" : "Happy birthday!");
            info.bottomCenter = wish;
            info.confetti = true;
        }

        std::unique_ptr<u16[]> background(new u16[256 * 192]);
        bool custom = background && gbaBorder_loadBmp(CUSTOM_BORDER_PATH, background.get());
        gbaBorder_render(BORDER_FB_0, 0, info, custom ? background.get() : nullptr);
        gbaBorder_render(BORDER_FB_1, 1, info, custom ? background.get() : nullptr);
    }
    else
    {
        gbaFill(BORDER_FB_0, 0, 0, 256, 192, Rgb15(0, 0, 0));
        gbaFill(BORDER_FB_1, 0, 0, 256, 192, Rgb15(0, 0, 0));
    }
    REG_DISPCNT_A = DISPCNT_BITMAP_BG3;

    // the GBA picture goes to the screen engine A shows on
    if (_bottom)
        REG_POWCNT &= ~POWCNT_DISP_MAIN_TOP_SUB_BOTTOM;
    else
        REG_POWCNT |= POWCNT_DISP_MAIN_TOP_SUB_BOTTOM;
    VBlank::Wait();
    REG_MASTER_BRIGHT_A = 0;

    GbaCart::ReleaseSlot();
    gbaIpc_switchToGbaMode(_bottom, _hasLevels ? _level : -1);

    // the ARM7 takes it from here; the ARM9 is switched off with GBA mode
    REG_IME = 0;
    while (true)
        asm volatile("nop");
}
