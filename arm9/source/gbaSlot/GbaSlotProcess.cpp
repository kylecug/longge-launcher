#include "common.h"
#include <string.h>
#include <memory>
#include <nds/system.h>
#include <nds/arm9/cache.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/sys/sysPower.h>
#include <libtwl/rtos/rtosIrq.h>
#include "core/Environment.h"
#include "fat/ff.h"
#include "core/mini-printf.h"
#include "gui/input/PadInputSource.h"
#include "gui/input/TouchInputSource.h"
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
#include "sharedMemory.h"

extern u8 gDldiStub[];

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

#ifndef TOP_FB // a host build for screenshots points these at its own buffers
#define TOP_FB              ((vu16*)0x06200000)
#define BOTTOM_FB           ((vu16*)0x06000000)
#define BORDER_FB_0         ((vu16*)0x06000000)
#define BORDER_FB_1         ((vu16*)0x06020000)
#endif

/// @brief This app's own version, on the border and in the handoff.
#define LONGGE_DS_VERSION   "0.9"
#define CUSTOM_BORDER_PATH  "/_pico/longge/gbaborder.bmp"

#define ROW_X       8
#define ROW_W       240
#define ROW_Y       28
#define ROW_H       26
#define ROW_STEP    30
#define BUTTON_Y    152
#define BUTTON_H    32
#define BACK_X      8
#define BACK_W      84
#define LAUNCH_X    100
#define LAUNCH_W    148
// with the USB button (DSpico only) the three share the row
#define BACK3_W     64
#define USB3_X      78
#define USB3_W      56
#define LAUNCH3_X   140
#define LAUNCH3_W   108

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

#ifdef LONGGE_APP
// the stand-alone app has no launcher behind it, so Back powers off
#define BACK_LABEL  T("Power off", "关机")
#define HINT_LABEL  T("A: choose  B: power off  START: launch", "A 选择  B 关机  START 直接启动")
#else
#define BACK_LABEL  T("Back", "返回")
#define HINT_LABEL  T("A: choose  B: back  START: launch", "A 选择  B 返回  START 直接启动")
#endif

// Every Chinese text of this page: Chinese only when all of it has glyphs (the
// built-in fonts are Japanese; simplified characters need /_pico/fonts/cjk.nft2)
static const char kAllChinese[] =
    "GBA 卡带设置画面上屏下屏亮度只能开关边框上的信息开关返回启动没插卡普通卡带"
    "会收到时钟和名字时间名字电量正常低记得充电生日月日主机初代现在语言启动器"
    "开始玩快乐！，：周一二三四五六日这台是模式下不能切到没检测到请插好再试"
    "读不回来照样启动不过固件收不到信息改设置直接左右上下选择"
    "写进内存按（）关机槽";

// The USB screen's texts, checked on their own (only shown on a DSpico)
static const char kUsbChinese[] =
    "模式电脑连上等插线把的卡当盘用调试通道已打开收到条命令拔前先在里弹出按关机"
    "要退出只能这会和都断开没有正，：中断有无事件复位请求不回应命令固件可能太老读最后次自检末尾常对";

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

/// @brief Whether the DS card is a DSpico, going by its DLDI driver's name:
///        only a DSpico answers the USB card commands.
static bool isDsPico()
{
    const char* name = (const char*)gDldiStub + 0x10;
    for (int i = 0; i < 44 && name[i]; i++)
    {
        if ((name[i] | 0x20) == 'p' && (name[i + 1] | 0x20) == 'i'
            && (name[i + 2] | 0x20) == 'c' && (name[i + 3] | 0x20) == 'o')
            return true;
    }
    return false;
}

void GbaSlotProcess::Run()
{
    DefaultFontRepository fontRepository;
    _font = fontRepository.GetFont(FontType::Medium10);
    _titleFont = fontRepository.GetFont(FontType::Medium11);
    _zh = gbaText_canRender(_font, kAllChinese);
    _zhUsb = _zh && gbaText_canRender(_font, kUsbChinese);
    _hasUsb = isDsPico();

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
    _border = appSettings.gbaBorder;
    _borderInfo = appSettings.gbaBorderInfo;

    int theme = PersonalData->theme & 15;
    _accentRgb[0] = kFavoriteColors[theme][0];
    _accentRgb[1] = kFavoriteColors[theme][1];
    _accentRgb[2] = kFavoriteColors[theme][2];
    // the dark blue and the dark purple are too dark to read on the dark page
    int brightness = _accentRgb[0] + _accentRgb[1] + _accentRgb[2];
    u16 accent = Rgb15(_accentRgb[0] >> 3, _accentRgb[1] >> 3, _accentRgb[2] >> 3);
    _accent = brightness < 300 ? gbaMix(accent, Rgb15(31, 31, 31), 90) : accent;

    s16 name[10];
    memcpy(name, (const void*)((u32)PersonalData + 6), sizeof(name)); // PersonalData->name, packed
    utf16ToUtf8(name, PersonalData->nameLen > 10 ? 10 : PersonalData->nameLen, _name, sizeof(_name));

    gbaIpc_init();
    if (!_dsiMode)
        _cart = GbaCart::Detect();

    InitVideo();
    DrawTop();
    DrawBottom();
    MainLoop();
}

void GbaSlotProcess::Exit()
{
    _exit = true;
}

void GbaSlotProcess::InitVideo()
{
    // engine A on the bottom screen, whatever the loader left: what matters is
    // drawn there, for consoles without a top screen
    REG_POWCNT &= ~POWCNT_DISP_MAIN_TOP_SUB_BOTTOM;

    REG_MASTER_BRIGHT_A = 0x4010;
    REG_MASTER_BRIGHT_B = 0x4010;

    mem_setVramAMapping(MEM_VRAM_AB_MAIN_BG_00000);
    mem_setVramBMapping(MEM_VRAM_AB_MAIN_BG_20000);
    mem_setVramCMapping(MEM_VRAM_C_SUB_BG_00000);
    mem_setVramDMapping(MEM_VRAM_D_LCDC);
    mem_setVramEMapping(MEM_VRAM_E_LCDC);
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

void GbaSlotProcess::MainLoop()
{
    int fade = 16;
    while (true)
    {
        VBlank::Wait();
        _frame++;
        if (_exit)
        {
            fade++;
            REG_MASTER_BRIGHT_A = 0x4000 | fade;
            REG_MASTER_BRIGHT_B = 0x4000 | fade;
            if (fade >= 16)
                break;
            continue;
        }
        if (fade > 0)
        {
            fade -= 2;
            if (fade < 0)
                fade = 0;
            REG_MASTER_BRIGHT_A = fade ? (0x4000 | fade) : 0;
            REG_MASTER_BRIGHT_B = fade ? (0x4000 | fade) : 0;
        }

        HandleInput();
        if ((_frame & 15) == 0)
            DrawTopClock();
        if (_messageFrames > 0 && --_messageFrames == 0)
            DrawBottom();
    }
}

void GbaSlotProcess::HandleInput()
{
    PadInputSource pad;
    TouchInputSource touch;
    u16 keys = (u16)pad.Sample();
    u16 pressed = keys & ~_prevKeys;
    _prevKeys = keys;

    Point touchPoint(0, 0);
    bool touching = touch.Sample(touchPoint);
    bool penDown = touching && !_prevTouch;
    _prevTouch = touching;

    auto has = [pressed] (InputKey key) { return (pressed & (u16)key) != 0; };

    if (has(InputKey::B))
    {
        Activate(ITEM_BACK);
        return;
    }
    if (has(InputKey::Start))
    {
        Activate(ITEM_LAUNCH);
        return;
    }

    int selected = _selected;
    if (has(InputKey::DpadUp))
    {
        if (selected >= ITEM_BACK)
            selected = ITEM_BORDER_INFO;
        else if (selected > 0)
            selected--;
    }
    else if (has(InputKey::DpadDown))
    {
        if (selected < ITEM_BORDER_INFO)
            selected++;
        else if (selected == ITEM_BORDER_INFO)
            selected = ITEM_LAUNCH;
    }
    else if (has(InputKey::DpadLeft) || has(InputKey::DpadRight))
    {
        int direction = has(InputKey::DpadLeft) ? -1 : 1;
        if (selected >= ITEM_BACK)
        {
            // the buttons in a row, wrapping round
            int buttons[3] = { ITEM_BACK, ITEM_USB, ITEM_LAUNCH };
            int count = _hasUsb ? 3 : 2;
            if (!_hasUsb)
                buttons[1] = ITEM_LAUNCH;
            int index = 0;
            for (int i = 0; i < count; i++)
                if (buttons[i] == selected)
                    index = i;
            selected = buttons[(index + direction + count) % count];
        }
        else
            ChangeItem(selected, direction);
    }
    else if (has(InputKey::A))
    {
        Activate(selected);
        return;
    }

    if (penDown)
    {
        int x = touchPoint.x, y = touchPoint.y;
        if (y >= BUTTON_Y && y < BUTTON_Y + BUTTON_H)
        {
            int backW = _hasUsb ? BACK3_W : BACK_W;
            int launchX = _hasUsb ? LAUNCH3_X : LAUNCH_X;
            int launchW = _hasUsb ? LAUNCH3_W : LAUNCH_W;
            if (x >= BACK_X && x < BACK_X + backW)
            {
                Activate(ITEM_BACK);
                return;
            }
            if (_hasUsb && x >= USB3_X && x < USB3_X + USB3_W)
            {
                _selected = ITEM_USB;
                Activate(ITEM_USB);
                return;
            }
            if (x >= launchX && x < launchX + launchW)
            {
                _selected = ITEM_LAUNCH;
                Activate(ITEM_LAUNCH);
                return;
            }
        }
        for (int i = 0; i < ITEM_BACK; i++)
        {
            int rowY = ROW_Y + i * ROW_STEP;
            if (y >= rowY && y < rowY + ROW_H && x >= ROW_X && x < ROW_X + ROW_W)
            {
                selected = i;
                // the left third steps back, the rest forward
                ChangeItem(i, x < ROW_X + ROW_W / 3 ? -1 : 1);
                break;
            }
        }
    }

    if (selected != _selected)
    {
        _selected = selected;
        DrawBottom();
    }
}

void GbaSlotProcess::ChangeItem(int item, int direction)
{
    switch (item)
    {
        case ITEM_SCREEN:
            _bottom = !_bottom;
            break;
        case ITEM_BRIGHTNESS:
            if (!_hasLevels)
            {
                ShowMessage(T("The original DS has no brightness levels",
                    "初代 DS 的背光只能开关，调不了亮度"));
                return;
            }
            _level = (_level + direction + 4) & 3;
            // shown right away, so the level can be judged on the screen
            backlight_setLevel(_level);
            break;
        case ITEM_BORDER:
            _border = !_border;
            break;
        case ITEM_BORDER_INFO:
            if (!_border)
            {
                ShowMessage(T("Turn the border on first", "先把边框打开"));
                return;
            }
            _borderInfo = !_borderInfo;
            break;
        default:
            return;
    }
    _changed = true;
    DrawBottom();
}

void GbaSlotProcess::Activate(int item)
{
    if (item == ITEM_BACK)
    {
        SaveSettings();
#ifdef LONGGE_APP
        // a stand-alone app has no launcher to go back to
        for (int fade = 0; fade <= 16; fade += 2)
        {
            VBlank::Wait();
            REG_MASTER_BRIGHT_A = 0x8000 | fade;
            REG_MASTER_BRIGHT_B = 0x8000 | fade;
        }
        gbaIpc_powerOff();
        while (true)
            VBlank::Wait();
#else
        RestoreLauncherBacklight();
        gProcessManager.Goto<App>();
#endif
    }
    else if (item == ITEM_LAUNCH)
    {
        Launch();
    }
    else if (item == ITEM_USB)
    {
        StartUsb();
    }
    else
    {
        ChangeItem(item, 1);
    }
}

void GbaSlotProcess::ShowMessage(const char* text)
{
    copyUtf8(_message, sizeof(_message), text);
    _messageFrames = 180;
    DrawBottom();
}

void GbaSlotProcess::SaveSettings()
{
    if (!_changed)
        return;
    auto& appSettings = _appSettingsService.GetAppSettings();
    appSettings.gbaScreen = _bottom ? 1 : 0;
    if (_hasLevels)
        appSettings.gbaBacklight = (s8)_level;
    appSettings.gbaBorder = _border;
    appSettings.gbaBorderInfo = _borderInfo;
#ifdef LONGGE_APP
    // its settings live in /_pico/longge, which may not exist yet
    f_mkdir("/_pico");
    f_mkdir("/_pico/longge");
#endif
    _appSettingsService.Save();
    _changed = false;
}

void GbaSlotProcess::RestoreLauncherBacklight()
{
    if (!_hasLevels)
        return;
    int level = _appSettingsService.GetAppSettings().backlightLevel;
    backlight_setLevel(level >= 0 ? level : PersonalData->defaultBrightness);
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

// ---------------------------------------------------------------------------
// Drawing

static const u16 kBackground = Rgb15(3, 4, 6);
static const u16 kPanel = Rgb15(5, 6, 9);
static const u16 kText = Rgb15(29, 30, 31);
static const u16 kDim = Rgb15(18, 20, 23);
static const u16 kFaded = Rgb15(11, 12, 15);
static const u16 kWarn = Rgb15(31, 21, 8);

void GbaSlotProcess::DrawTop()
{
    vu16* fb = TOP_FB;
    gbaFill(fb, 0, 0, 256, 192, kBackground);
    gbaFill(fb, 0, 0, 256, 26, gbaMix(kBackground, _accent, 70));
    gbaFill(fb, 0, 26, 256, 1, _accent);
    gbaText_draw(fb, 192, 10, 6, 160, T("GBA cart", "GBA 卡带"), kText, _titleFont);
    const char* model = _dsiMode ? "DSi / 3DS" : (_hasLevels ? "DS Lite" : T("DS (original)", "初代 DS"));
    gbaText_draw(fb, 192, 246, 7, 100, model, kDim, _font, GbaTextAlign::Right);

    // the cart
    gbaFill(fb, 8, 34, 240, 52, kPanel);
    char line[96];
    if (_dsiMode)
    {
        gbaText_draw(fb, 192, 16, 40, 224, T("No GBA mode in DSi mode", "这台是 DSi 模式，不能切到 GBA 模式"), kWarn, _font);
    }
    else if (!_cart.present)
    {
        gbaText_draw(fb, 192, 16, 40, 224, T("No cart in the GBA slot", "GBA 槽没插卡"), kWarn, _font);
        gbaText_draw(fb, 192, 16, 62, 224, T("Insert one and open this page again", "插好再进来一次"), kDim, _font);
    }
    else
    {
        if (_cart.longgeVersion != 0)
            mini_snprintf(line, sizeof(line), "Longge SC v0.%02d", _cart.longgeVersion);
        else if (_cart.superFw)
            mini_snprintf(line, sizeof(line), "SuperFW");
        else
            mini_snprintf(line, sizeof(line), "%s  %s", _cart.title, _cart.gameCode);
        gbaText_draw(fb, 192, 16, 40, 224, line, kText, _font);
        const char* detail = _cart.superFw
            ? T("Gets the clock, name and settings", "会收到时钟、名字和设置")
            : T("Plain cart: screen, brightness and border only", "普通卡带：只管选屏、亮度和边框");
        gbaText_draw(fb, 192, 16, 62, 224, detail, kDim, _font);
    }

    // the console
    int y = 96;
    gbaText_draw(fb, 192, 16, y + 20, 60, T("Name", "名字"), kDim, _font);
    gbaText_draw(fb, 192, 76, y + 20, 170, _name[0] ? _name : "-", kText, _font);
    if (PersonalData->birthMonth >= 1 && PersonalData->birthMonth <= 12)
    {
        gbaText_draw(fb, 192, 16, y + 40, 60, T("Birthday", "生日"), kDim, _font);
        if (_zh)
            mini_snprintf(line, sizeof(line), "%d月%d日", PersonalData->birthMonth, PersonalData->birthDay);
        else
            mini_snprintf(line, sizeof(line), "%d-%d", PersonalData->birthMonth, PersonalData->birthDay);
        gbaText_draw(fb, 192, 76, y + 40, 170, line, kText, _font);
    }
    DrawTopClock();

    gbaFill(fb, 0, 172, 256, 1, kPanel);
    gbaText_draw(fb, 192, 128, 176, 250,
        HINT_LABEL, kFaded, _font, GbaTextAlign::Center);
}

void GbaSlotProcess::DrawTopClock()
{
    Clock clock = ReadClock();
    int battery = gbaIpc_getBatteryLow();
    if (clock.second == _lastSecond && _frame > 32)
        return;
    _lastSecond = clock.second;

    vu16* fb = TOP_FB;
    int y = 96;
    char date[48], line[80];
    FormatDate(date, sizeof(date), clock, true);
    mini_snprintf(line, sizeof(line), "%s  %02d:%02d:%02d", date, clock.hour, clock.minute, clock.second);
    gbaFill(fb, 10, y, 240, 18, kBackground);
    gbaText_draw(fb, 192, 16, y, 60, T("Clock", "时间"), kDim, _font);
    gbaText_draw(fb, 192, 76, y, 170, line, kText, _font);

    gbaFill(fb, 10, y + 60, 240, 14, kBackground);
    if (battery >= 0)
    {
        gbaText_draw(fb, 192, 16, y + 60, 60, T("Battery", "电量"), kDim, _font);
        gbaText_draw(fb, 192, 76, y + 60, 170,
            battery ? T("Low, charge soon", "低，记得充电") : T("OK", "正常"),
            battery ? kWarn : kText, _font);
    }
}

void GbaSlotProcess::DrawBottom()
{
    vu16* fb = BOTTOM_FB;
    gbaFill(fb, 0, 0, 256, 192, kBackground);
    gbaFill(fb, 0, 0, 256, 22, kPanel);
    if (_messageFrames > 0)
        gbaText_draw(fb, 192, 128, 4, 250, _message, kWarn, _font, GbaTextAlign::Center);
    else
    {
        // What matters from the top screen, for consoles without one: the cart,
        // and a low battery.
        char status[96];
        u16 color = kText;
        if (_dsiMode)
        {
            mini_snprintf(status, sizeof(status), "%s", T("DSi mode: no GBA mode", "DSi 模式，不能切 GBA"));
            color = kWarn;
        }
        else if (!_cart.present)
        {
            mini_snprintf(status, sizeof(status), "%s", T("No cart in the GBA slot", "GBA 槽没插卡"));
            color = kWarn;
        }
        else if (_cart.longgeVersion != 0)
            mini_snprintf(status, sizeof(status), "Longge SC v0.%02d", _cart.longgeVersion);
        else if (_cart.superFw)
            mini_snprintf(status, sizeof(status), "SuperFW");
        else
            mini_snprintf(status, sizeof(status), "%s %s", _cart.title, _cart.gameCode);
        gbaText_draw(fb, 192, 10, 4, 150, status, color, _font);
        int battery = gbaIpc_getBatteryLow();
        if (battery > 0)
            gbaText_draw(fb, 192, 246, 4, 80, T("Battery low", "电量低"), kWarn, _font, GbaTextAlign::Right);
        else
            gbaText_draw(fb, 192, 246, 4, 80, "DS " LONGGE_DS_VERSION, kFaded, _font, GbaTextAlign::Right);
    }

    char value[32];
    for (int i = 0; i < ITEM_BACK; i++)
    {
        int y = ROW_Y + i * ROW_STEP;
        bool enabled = !(i == ITEM_BRIGHTNESS && !_hasLevels) && !(i == ITEM_BORDER_INFO && !_border);
        bool selected = _selected == i;
        u16 back = selected ? gbaMix(kPanel, _accent, 60) : kPanel;
        gbaFill(fb, ROW_X, y, ROW_W, ROW_H, back);
        if (selected)
            gbaFill(fb, ROW_X, y, 3, ROW_H, _accent);

        const char* label = "";
        const char* shown = value;
        switch (i)
        {
            case ITEM_SCREEN:
                label = T("GBA screen", "GBA 画面");
                shown = _bottom ? T("Bottom", "下屏") : T("Top", "上屏");
                break;
            case ITEM_BRIGHTNESS:
                label = T("Brightness", "亮度");
                if (_hasLevels)
                    mini_snprintf(value, sizeof(value), "%d / 4", _level + 1);
                else
                    shown = T("on/off only", "只能开关");
                break;
            case ITEM_BORDER:
                label = T("Border", "边框");
                shown = _border ? T("On", "开") : T("Off", "关");
                break;
            case ITEM_BORDER_INFO:
                label = T("Info on the border", "边框上的信息");
                shown = _borderInfo ? T("On", "开") : T("Off", "关");
                break;
        }
        u16 color = enabled ? kText : kFaded;
        gbaText_draw(fb, 192, ROW_X + 12, y + 6, 130, label, color, _font);
        if (enabled)
        {
            gbaText_draw(fb, 192, ROW_X + ROW_W - 10, y + 6, 20, "›", selected ? _accent : kDim, _font, GbaTextAlign::Right);
            gbaText_draw(fb, 192, ROW_X + ROW_W - 26, y + 6, 90, shown, color, _font, GbaTextAlign::Right);
        }
        else
        {
            gbaText_draw(fb, 192, ROW_X + ROW_W - 10, y + 6, 100, shown, color, _font, GbaTextAlign::Right);
        }
    }

    bool canLaunch = !_dsiMode;
    int backW = _hasUsb ? BACK3_W : BACK_W;
    int launchX = _hasUsb ? LAUNCH3_X : LAUNCH_X;
    int launchW = _hasUsb ? LAUNCH3_W : LAUNCH_W;
    u16 backColor = _selected == ITEM_BACK ? gbaMix(kPanel, _accent, 60) : kPanel;
    gbaFill(fb, BACK_X, BUTTON_Y, backW, BUTTON_H, backColor);
    gbaText_draw(fb, 192, BACK_X + backW / 2, BUTTON_Y + 9, backW, BACK_LABEL, kText, _font, GbaTextAlign::Center);

    if (_hasUsb)
    {
        u16 usbColor = _selected == ITEM_USB ? gbaMix(kPanel, _accent, 60) : kPanel;
        gbaFill(fb, USB3_X, BUTTON_Y, USB3_W, BUTTON_H, usbColor);
        gbaText_draw(fb, 192, USB3_X + USB3_W / 2, BUTTON_Y + 9, USB3_W, "USB", kText, _font, GbaTextAlign::Center);
    }

    u16 launchColor = !canLaunch ? kPanel
        : (_selected == ITEM_LAUNCH ? _accent : gbaMix(kPanel, _accent, 150));
    gbaFill(fb, launchX, BUTTON_Y, launchW, BUTTON_H, launchColor);
    if (_selected == ITEM_LAUNCH && canLaunch)
        gbaFill(fb, launchX, BUTTON_Y + BUTTON_H - 2, launchW, 2, kText);
    gbaText_draw(fb, 192, launchX + launchW / 2, BUTTON_Y + 9, launchW,
        T("Start GBA", "启动 GBA"), canLaunch ? Rgb15(1, 1, 2) : kFaded, _font, GbaTextAlign::Center);
}

// ---------------------------------------------------------------------------
// USB mode (DSpico): the SD card as a USB drive, plus the debug monitor

#define U(en, zh) (_zhUsb ? (zh) : (en))

// what the ARM7 saw in USB mode (common/usbDiag.h); the ARM7 writes it
static usb_diag_t sUsbDiag;

void GbaSlotProcess::StartUsb()
{
    // the last time the SD card is touched from here: the PC owns it now
    SaveSettings();
    GbaCart::ReleaseSlot();
    _usb = true;
    SHARED_USB_STATE = 0;
    gbaIpc_startUsb(&sUsbDiag);
    DrawUsb();
    UsbLoop();
}

void GbaSlotProcess::DrawUsb()
{
    u16 state = SHARED_USB_STATE;
    _usbState = state;
    bool started = (state & 1) != 0;
    bool mounted = (state & 2) != 0;
    bool monitor = (state & 4) != 0;
    char line[96];

    // everything that matters is on the bottom screen, the top one may be dead
    vu16* fb = BOTTOM_FB;
    gbaFill(fb, 0, 0, 256, 192, kBackground);
    gbaFill(fb, 0, 0, 256, 22, kPanel);
    gbaText_draw(fb, 192, 10, 4, 150, U("USB mode", "USB 模式"), kText, _font);
    gbaText_draw(fb, 192, 246, 4, 80, "DS " LONGGE_DS_VERSION, kFaded, _font, GbaTextAlign::Right);

    gbaFill(fb, 8, 30, 240, 26, kPanel);
    gbaFill(fb, 8, 30, 3, 26, mounted ? _accent : kWarn);
    const char* drive = !started ? U("Starting...", "正在打开")
        : mounted ? U("PC connected: SD card is a USB drive", "电脑已连上，SD 卡当 U 盘用")
        : U("Plug the cable into the PC", "把线插到电脑上，等电脑连上");
    gbaText_draw(fb, 192, 20, 36, 224, drive, mounted ? kText : kWarn, _font);

    gbaFill(fb, 8, 60, 240, 26, kPanel);
    gbaFill(fb, 8, 60, 3, 26, monitor ? _accent : kFaded);
    if (monitor)
    {
        if (_zhUsb)
            mini_snprintf(line, sizeof(line), "调试通道已打开，收到 %d 条命令", state >> 8);
        else
            mini_snprintf(line, sizeof(line), "Debug channel open, %d commands", state >> 8);
    }
    else
    {
        mini_snprintf(line, sizeof(line), "%s", U("Debug channel: not open", "调试通道：没有打开"));
    }
    gbaText_draw(fb, 192, 20, 66, 224, line, monitor ? kText : kDim, _font);

    // what the DSpico said, as counts: one photo of this shows where it stops
    DC_InvalidateRange(&sUsbDiag, sizeof(sUsbDiag));
    usb_diag_t d = sUsbDiag;
    auto mark = [this] (bool on) { return on ? U("yes", "有") : U("no", "无"); };
    if (_zhUsb)
        mini_snprintf(line, sizeof(line), "中断 %u  读事件 %u  有事件 %u  命令 %u",
            (unsigned)d.irqs, (unsigned)d.polls, (unsigned)d.events, (unsigned)d.commands);
    else
        mini_snprintf(line, sizeof(line), "irq %u  polls %u  events %u  cmds %u",
            (unsigned)d.irqs, (unsigned)d.polls, (unsigned)d.events, (unsigned)d.commands);
    gbaText_draw(fb, 192, 16, 90, 232, line, kText, _font);
    if (_zhUsb)
        mini_snprintf(line, sizeof(line), "最后事件 %08X  复位 %s  请求 %s",
            (unsigned)d.lastEvent, mark(state & USB_STATE_RESET), mark(state & USB_STATE_SETUP));
    else
        mini_snprintf(line, sizeof(line), "last %08X  reset %s  request %s",
            (unsigned)d.lastEvent, mark(state & USB_STATE_RESET), mark(state & USB_STATE_SETUP));
    gbaText_draw(fb, 192, 16, 106, 232, line, (state & USB_STATE_NO_ANSWER) ? kWarn : kText, _font);
    unsigned sdMb = (unsigned)(d.sdBlocks >> 11);
    if (_zhUsb)
        mini_snprintf(line, sizeof(line), "SD %u MB  自检 %u 次  末尾 %04X%s",
            sdMb, (unsigned)d.sdChecks, (unsigned)d.sdFooter,
            d.sdChecks == 0 ? "" : d.sdFooter == 0xAA55 ? " 正常" : " 不对");
    else
        mini_snprintf(line, sizeof(line), "SD %u MB  checks %u  end %04X%s",
            sdMb, (unsigned)d.sdChecks, (unsigned)d.sdFooter,
            d.sdChecks == 0 ? "" : d.sdFooter == 0xAA55 ? " ok" : " bad");
    gbaText_draw(fb, 192, 16, 122, 232, line, kText, _font);

    gbaText_draw(fb, 192, 16, 136, 232, U("Eject the drive on the PC before unplugging",
        "拔线前先在电脑里弹出 U 盘"), kFaded, _font);

    gbaFill(fb, BACK_X, BUTTON_Y, 240, BUTTON_H, kPanel);
    gbaText_draw(fb, 192, 128, BUTTON_Y + 9, 240, U("B: power off", "按 B 关机"), kText, _font, GbaTextAlign::Center);

    // the top screen only repeats the headline
    vu16* top = TOP_FB;
    gbaFill(top, 0, 0, 256, 192, kBackground);
    gbaText_draw(top, 192, 128, 80, 240, U("USB mode", "USB 模式"), kText, _titleFont, GbaTextAlign::Center);
    gbaText_draw(top, 192, 128, 104, 240, drive, mounted ? kDim : kWarn, _font, GbaTextAlign::Center);
}

void GbaSlotProcess::UsbLoop()
{
    while (true)
    {
        VBlank::Wait();
        _frame++;
        PadInputSource pad;
        TouchInputSource touch;
        u16 keys = (u16)pad.Sample();
        u16 pressed = keys & ~_prevKeys;
        _prevKeys = keys;
        Point touchPoint(0, 0);
        bool touching = touch.Sample(touchPoint);
        bool penDown = touching && !_prevTouch;
        _prevTouch = touching;
        bool off = (pressed & (u16)InputKey::B) != 0
            || (penDown && touchPoint.y >= BUTTON_Y && touchPoint.y < BUTTON_Y + BUTTON_H);
        if (off)
        {
            for (int fade = 0; fade <= 16; fade += 2)
            {
                VBlank::Wait();
                REG_MASTER_BRIGHT_A = 0x8000 | fade;
                REG_MASTER_BRIGHT_B = 0x8000 | fade;
            }
            gbaIpc_powerOff();
            while (true)
                VBlank::Wait();
        }
        // twice a second: the counts change all the time
        if ((_frame % 30) == 0 || ((_frame & 7) == 0 && SHARED_USB_STATE != _usbState))
            DrawUsb();
    }
}

// ---------------------------------------------------------------------------
// The switch

void GbaSlotProcess::BuildHandoff(t_lg_handoff& h, const Clock& clock, int batteryLow) const
{
    memset(&h, 0, sizeof(h));
    h.magic = LGH_MAGIC;
    h.version = LGH_VERSION;
    h.size = sizeof(t_lg_handoff);
    h.flags = LGH_FLAG_TIME | (_border ? LGH_FLAG_BORDER : 0);

    mini_snprintf(h.launcher, sizeof(h.launcher), "Longge DS %s", LONGGE_DS_VERSION);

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
            mini_snprintf(row, sizeof(row), zh ? "生日：没设" : "Birthday: not set");
        copyUtf8(rows[n++], 48, row);
        mini_snprintf(row, sizeof(row), zh ? "NDS 语言：%s" : "NDS language: %s",
            zh ? kLanguagesZh[lang] : kLanguagesEn[lang]);
        copyUtf8(rows[n++], 48, row);
        mini_snprintf(row, sizeof(row), zh ? "GBA 画面：%s" : "GBA screen: %s",
            zh ? (_bottom ? "下屏" : "上屏") : (_bottom ? "Bottom" : "Top"));
        copyUtf8(rows[n++], 48, row);
        mini_snprintf(row, sizeof(row), zh ? "亮度：%s" : "Brightness: %s",
            _hasLevels ? level : (zh ? "初代 DS 只能开关" : "on/off only"));
        copyUtf8(rows[n++], 48, row);
        mini_snprintf(row, sizeof(row), zh ? "边框：%s，电量：%s" : "Border: %s, battery: %s",
            zh ? (_border ? "开" : "关") : (_border ? "on" : "off"),
            batteryLow < 0 ? "?" : (batteryLow ? (zh ? "低" : "low") : (zh ? "正常" : "OK")));
        copyUtf8(rows[n++], 48, row);
    }

    h.checksum = lgh_checksum((const volatile uint32_t*)&h, sizeof(h) / 4);
}

GbaSlotProcess::CountText GbaSlotProcess::FormatCounts(const GbaHandoffResult& result)
{
    CountText out;
    mini_snprintf(out.text, sizeof(out.text), "H%u A%u B%u C%u %04x",
        (unsigned)result.handoff, (unsigned)result.canary[0], (unsigned)result.canary[1], (unsigned)result.canary[2],
        (unsigned)result.first);
    return out;
}

void GbaSlotProcess::Launch()
{
    if (_dsiMode)
    {
        ShowMessage(T("No GBA mode in DSi mode", "DSi 模式下不能切到 GBA 模式"));
        return;
    }
    _cart = GbaCart::Detect();
    if (!_cart.present)
    {
        DrawTop();
        ShowMessage(T("No GBA cart found, insert one and try again", "没检测到 GBA 卡带，插好再试"));
        return;
    }

    _changed = true; // keep what was used, also the defaults
    SaveSettings();

    Clock clock = ReadClock();
    int batteryLow = gbaIpc_getBatteryLow();

    // What became of the handoff, for the border (a debugging aid while the
    // handoff is new): written and read back, then read again right before
    // the switch. The seed tells this launch's test blocks from older ones.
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

    // The border: in GBA mode the console shows VRAM A and B in turn, with the
    // GBA picture written into the middle; what is around it stays.
    REG_DISPCNT_B = 0;
    if (_border)
    {
        char topLeft[48], topRight[40], bottomLeft[64], bottomRight[40], wish[80];
        char date[32];
        FormatDate(date, sizeof(date), clock, true);
        mini_snprintf(topLeft, sizeof(topLeft), "%s %02d:%02d", date, clock.hour, clock.minute);
        copyUtf8(topRight, sizeof(topRight), _name);
        // Bottom left: this launcher's version and, while the NDS reads the
        // cart's SDRAM back wrong, what it read: "W" right after writing, "C"
        // again before the switch; counts are halfwords that matched (H of the
        // block, A B C of the test blocks), then the block's first halfword.
        // Whether the handoff arrived is on the firmware's NDS info page.
        if (!_cart.superFw)
            mini_snprintf(bottomLeft, sizeof(bottomLeft), "DS %s%s", LONGGE_DS_VERSION,
                batteryLow > 0 ? (_zh ? " 电量低" : " battery low") : "");
        else if (!written.Ok())
            mini_snprintf(bottomLeft, sizeof(bottomLeft), "DS %s %04x %04x %04x %04x", LONGGE_DS_VERSION,
                written.probe[0], written.probe[1], written.probe[2], written.probe[3]);
        else if (!rechecked.Ok())
            mini_snprintf(bottomLeft, sizeof(bottomLeft), "DS %s W ok C %s", LONGGE_DS_VERSION, FormatCounts(rechecked).text);
        else
            mini_snprintf(bottomLeft, sizeof(bottomLeft), "DS %s W ok C ok%s", LONGGE_DS_VERSION,
                batteryLow > 0 ? (_zh ? " 电量低" : " low batt") : "");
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
