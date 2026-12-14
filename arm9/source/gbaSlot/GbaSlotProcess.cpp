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
#include "GbaBrowser.h"
#include "GbaSaves.h"
#include "GbaFirmware.h"
#include "scsd/scsd.h"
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
#define LONGGE_DS_VERSION   "0.12"
#define CUSTOM_BORDER_PATH  "/_pico/longge/gbaborder.bmp"

#define ROW_X       8
#define ROW_W       240
#define ROW_Y       26
#define ROW_H       19
#define ROW_STEP    21
#define ROW_TEXT_Y  3
#define BUTTON_Y    156
#define BUTTON_H    30
#define BACK_X      8
// Back, Tools and Start share the row
#define BACK3_W     64
#define USB3_X      78
#define USB3_W      56
#define LAUNCH3_X   140
#define LAUNCH3_W   108
// the first Longge SC that opens the game picked here
#define LONGGE_LAUNCH_VERSION 65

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
#define HINT_LABEL  T("A: choose  B: power off  START: launch", "A 选择  B 关机  START 启动")
#else
#define BACK_LABEL  T("Back", "返回")
#define HINT_LABEL  T("A: choose  B: back  START: launch", "A 选择  B 返回  START 启动")
#endif

// Every Chinese text of this page: Chinese only when all of it has glyphs (the
// built-in fonts are Japanese; simplified characters need /_pico/fonts/cjk.nft2)
static const char kAllChinese[] =
    "GBA 卡带设置画面上屏下屏亮度只能开关边框上的信息开关返回启动没插卡普通卡带"
    "会收到时钟和名字时间名字电量正常低记得充电生日月日主机初代现在语言启动器"
    "开始玩快乐！，：周一二三四五六日这台是模式下不能切到没检测到请插好再试"
    "读不回来照样启动不过固件收不到信息改设置直接左右上下选择"
    "写进内存按（）关机槽游戏菜单存档备份工具文件管理选择要新固件才会直接打开卡读不了错误"
    "已经到用户界面检查升级闪存作为第二个盘";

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
    _saveBackup = appSettings.gbaSaveBackup;
    copyUtf8(_game, sizeof(_game), appSettings.gbaGame.GetString());
    if (strncmp(_game, "gba:/", 5))
        _game[0] = 0;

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
    SyncInput();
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
    bool penDown = PenDown(touching);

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
    const int lastRow = ITEM_SAVE_BACKUP;
    if (has(InputKey::DpadUp))
    {
        if (selected >= ITEM_BACK)
            selected = lastRow;
        else if (selected > 0)
            selected--;
    }
    else if (has(InputKey::DpadDown))
    {
        if (selected < lastRow)
            selected++;
        else if (selected == lastRow)
            selected = ITEM_LAUNCH;
    }
    else if (has(InputKey::DpadLeft) || has(InputKey::DpadRight))
    {
        int direction = has(InputKey::DpadLeft) ? -1 : 1;
        if (selected >= ITEM_BACK)
        {
            // the buttons in a row, wrapping round
            const int buttons[3] = { ITEM_BACK, ITEM_TOOLS, ITEM_LAUNCH };
            int index = 0;
            for (int i = 0; i < 3; i++)
                if (buttons[i] == selected)
                    index = i;
            selected = buttons[(index + direction + 3) % 3];
        }
        else
            ChangeItem(selected, direction);
    }
    else if (has(InputKey::A))
    {
        Activate(selected);
        return;
    }
    else if (has(InputKey::X) && selected == ITEM_GAME && _game[0])
    {
        ChangeItem(ITEM_GAME, -1); // X: back to the firmware's menu
        return;
    }

    if (penDown)
    {
        int x = touchPoint.x, y = touchPoint.y;
        if (y >= BUTTON_Y && y < BUTTON_Y + BUTTON_H)
        {
            if (x >= BACK_X && x < BACK_X + BACK3_W)
            {
                Activate(ITEM_BACK);
                return;
            }
            if (x >= USB3_X && x < USB3_X + USB3_W)
            {
                _selected = ITEM_TOOLS;
                Activate(ITEM_TOOLS);
                return;
            }
            if (x >= LAUNCH3_X && x < LAUNCH3_X + LAUNCH3_W)
            {
                _selected = ITEM_LAUNCH;
                Activate(ITEM_LAUNCH);
                return;
            }
        }
        for (int i = 0; i <= lastRow; i++)
        {
            int rowY = ROW_Y + i * ROW_STEP;
            if (y >= rowY && y < rowY + ROW_H && x >= ROW_X && x < ROW_X + ROW_W)
            {
                selected = i;
                _selected = i;
                if (i == ITEM_GAME)
                {
                    // the left third goes back to the menu, the rest opens the list
                    if (x < ROW_X + ROW_W / 3 && _game[0])
                        ChangeItem(i, -1);
                    else
                        Activate(i);
                    return;
                }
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
        case ITEM_GAME:
            if (direction < 0)
            {
                if (!_game[0])
                    return;
                _game[0] = 0; // back to the firmware's menu
            }
            else
            {
                OpenPicker();
                return;
            }
            break;
        case ITEM_SAVE_BACKUP:
            _saveBackup = !_saveBackup;
            break;
        default:
            return;
    }
    _changed = true;
    DrawBottom();
}

// The touch screen can read "up" for a frame in the middle of one tap, so the pen counts as lifted only after 4 frames up.
bool GbaSlotProcess::PenDown(bool touching)
{
    if (touching)
    {
        bool down = !_prevTouch;
        _prevTouch = true;
        _touchOffFrames = 0;
        return down;
    }
    if (_prevTouch && ++_touchOffFrames >= 4)
        _prevTouch = false;
    return false;
}

// Take the keys and pen as they are now, so a key still held from a dialog is not a new press here.
void GbaSlotProcess::SyncInput()
{
    PadInputSource pad;
    TouchInputSource touch;
    Point point(0, 0);
    _prevKeys = (u16)pad.Sample();
    _prevTouch = touch.Sample(point);
    _touchOffFrames = 0;
}

void GbaSlotProcess::Activate(int item)
{
    ActivateItem(item);
    SyncInput();
}

void GbaSlotProcess::ActivateItem(int item)
{
    if (item == ITEM_BACK)
    {
        SaveSettings();
        UnmountGba();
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
    else if (item == ITEM_TOOLS)
    {
        OpenTools();
    }
    else if (item == ITEM_GAME)
    {
        OpenPicker();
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
    appSettings.gbaSaveBackup = _saveBackup;
    appSettings.gbaGame = _game;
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

    char value[GBA_PATH_MAX];
    bool gbaCard = !_dsiMode && _cart.present && _cart.superFw;
    for (int i = 0; i < ITEM_BACK; i++)
    {
        int y = ROW_Y + i * ROW_STEP;
        bool enabled = !(i == ITEM_BRIGHTNESS && !_hasLevels) && !(i == ITEM_BORDER_INFO && !_border)
            && !((i == ITEM_GAME || i == ITEM_SAVE_BACKUP) && !gbaCard);
        bool selected = _selected == i;
        u16 back = selected ? gbaMix(kPanel, _accent, 60) : kPanel;
        gbaFill(fb, ROW_X, y, ROW_W, ROW_H, back);
        if (selected)
            gbaFill(fb, ROW_X, y, 3, ROW_H, _accent);

        const char* label = "";
        const char* shown = value;
        u16 valueColor = enabled ? kText : kFaded;
        int valueWidth = 90;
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
            case ITEM_GAME:
                label = T("Game", "游戏");
                valueWidth = 150;
                if (!gbaCard)
                    shown = T("needs a Supercard", "要 Supercard");
                else if (_game[0])
                {
                    copyUtf8(value, sizeof(value), strrchr(_game, '/') + 1);
                    // an older firmware doesn't open it
                    if (_cart.longgeVersion < LONGGE_LAUNCH_VERSION)
                        valueColor = kWarn;
                }
                else
                    shown = T("Firmware menu", "固件菜单");
                break;
            case ITEM_SAVE_BACKUP:
                label = T("Save backup", "存档备份");
                shown = _saveBackup ? T("On", "开") : T("Off", "关");
                break;
        }
        u16 color = enabled ? kText : kFaded;
        int labelWidth = i == ITEM_GAME ? 60 : 130;
        gbaText_draw(fb, 192, ROW_X + 12, y + ROW_TEXT_Y, labelWidth, label, color, _font);
        if (enabled)
        {
            gbaText_draw(fb, 192, ROW_X + ROW_W - 10, y + ROW_TEXT_Y, 20, "›", selected ? _accent : kDim, _font, GbaTextAlign::Right);
            gbaText_draw(fb, 192, ROW_X + ROW_W - 26, y + ROW_TEXT_Y, valueWidth, shown, valueColor, _font, GbaTextAlign::Right);
        }
        else
        {
            gbaText_draw(fb, 192, ROW_X + ROW_W - 10, y + ROW_TEXT_Y, valueWidth, shown, color, _font, GbaTextAlign::Right);
        }
    }

    bool canLaunch = !_dsiMode;
    u16 backColor = _selected == ITEM_BACK ? gbaMix(kPanel, _accent, 60) : kPanel;
    gbaFill(fb, BACK_X, BUTTON_Y, BACK3_W, BUTTON_H, backColor);
    gbaText_draw(fb, 192, BACK_X + BACK3_W / 2, BUTTON_Y + 8, BACK3_W, BACK_LABEL, kText, _font, GbaTextAlign::Center);

    u16 toolsColor = _selected == ITEM_TOOLS ? gbaMix(kPanel, _accent, 60) : kPanel;
    gbaFill(fb, USB3_X, BUTTON_Y, USB3_W, BUTTON_H, toolsColor);
    gbaText_draw(fb, 192, USB3_X + USB3_W / 2, BUTTON_Y + 8, USB3_W, T("Tools", "工具"), kText, _font, GbaTextAlign::Center);

    u16 launchColor = !canLaunch ? kPanel
        : (_selected == ITEM_LAUNCH ? _accent : gbaMix(kPanel, _accent, 150));
    gbaFill(fb, LAUNCH3_X, BUTTON_Y, LAUNCH3_W, BUTTON_H, launchColor);
    if (_selected == ITEM_LAUNCH && canLaunch)
        gbaFill(fb, LAUNCH3_X, BUTTON_Y + BUTTON_H - 2, LAUNCH3_W, 2, kText);
    gbaText_draw(fb, 192, LAUNCH3_X + LAUNCH3_W / 2, BUTTON_Y + 8, LAUNCH3_W,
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
        bool penDown = PenDown(touching);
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

    // the game picked here: the firmware opens it at once (v0.65 on)
    if (_game[0] && _cart.longgeVersion >= LONGGE_LAUNCH_VERSION)
        copyUtf8(h.launch_path, sizeof(h.launch_path), _game + 4); // without "gba:"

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

// ---------------------------------------------------------------------------
// The Supercard's SD card, the game picker, the tools

bool GbaSlotProcess::MountGba()
{
    if (_gbaMounted)
        return true;
    _gbaError = 0;
    if (_dsiMode || !_cart.present || !_cart.superFw)
    {
        _gbaError = -1;
        return false;
    }
    GbaCart::ClaimSlot();
    scsd_info_t info;
    int error = scsd_init(&info);
    if (error != SCSD_OK)
    {
        _gbaError = error;
        scsd_release();
        return false;
    }
    if (!_gbaFs)
        _gbaFs = new FATFS;
    FRESULT res = f_mount(_gbaFs, "gba:", 1);
    if (res != FR_OK)
    {
        _gbaError = 100 + res;
        scsd_release();
        return false;
    }
    _gbaMounted = true;
    return true;
}

void GbaSlotProcess::UnmountGba()
{
    if (!_gbaMounted)
        return;
    f_mount(nullptr, "gba:", 0);
    scsd_release(); // flash mode, SD interface off
    _gbaMounted = false;
}

void GbaSlotProcess::ShowGbaError()
{
    char text[96];
    if (_gbaError < 0)
        mini_snprintf(text, sizeof(text), "%s", T("Needs a Supercard in the GBA slot", "GBA 槽要插 Supercard"));
    else if (_gbaError >= 100)
        mini_snprintf(text, sizeof(text), T("Can't read the GBA card's SD card (FAT %d)", "读不了 GBA 卡的 SD 卡（FAT 错误 %d）"), _gbaError - 100);
    else
        mini_snprintf(text, sizeof(text), T("The GBA card's SD card doesn't answer (%d)", "GBA 卡的 SD 卡没反应（错误 %d）"), _gbaError);
    ShowMessage(text);
}

void GbaSlotProcess::OpenPicker()
{
    if (!MountGba())
    {
        ShowGbaError();
        return;
    }
    char path[GBA_PATH_MAX];
    copyUtf8(path, sizeof(path), _game);
    GbaBrowser::PickResult result;
    {
        GbaBrowser browser(_font, _titleFont, _accent, _zh, true);
        result = browser.Pick(path, sizeof(path));
    }
    if (result != GbaBrowser::PICK_CANCEL)
    {
        copyUtf8(_game, sizeof(_game), path);
        _changed = true;
    }
    DrawTop();
    DrawBottom();
    if (result == GbaBrowser::PICK_LAUNCH)
        Launch();
    else if (result == GbaBrowser::PICK_CHOSEN && _cart.longgeVersion < LONGGE_LAUNCH_VERSION)
        ShowMessage(T("Longge SC v0.65 or newer opens it", "固件要 Longge SC v0.65 以上才会直接打开"));
}

void GbaSlotProcess::OpenFiles()
{
    bool gba = MountGba(); // the DS card works without it
    {
        GbaBrowser browser(_font, _titleFont, _accent, _zh, gba);
        browser.Manage();
    }
    DrawTop();
    DrawBottom();
}

void GbaSlotProcess::OpenTools()
{
    GbaBrowser browser(_font, _titleFont, _accent, _zh, false);
    const char* options[8];
    int ids[8];
    int count = 0;
    ids[count] = 0;
    options[count++] = T("Files (DS card and GBA card)", "文件管理（DS 卡和 GBA 卡）");
    if (_hasUsb)
    {
        ids[count] = 1;
        options[count++] = T("USB: the DS card as a USB drive", "USB：DS 卡当 U 盘");
    }
    ids[count] = 2;
    options[count++] = T("Check the firmware (read only)", "检查固件（只读）");
    ids[count] = 3;
    options[count++] = T("Copy the flash to the DS card", "备份闪存到 DS 卡");
    ids[count] = 4;
    options[count++] = T("Update the firmware", "升级固件");
    ids[count] = 9;
    options[count++] = T("Back", "返回");
    int choice = browser.Choose(T("Tools", "工具"), options, count);
    int id = choice < 0 ? 9 : ids[choice];
    DrawBottom();
    switch (id)
    {
        case 0:
            OpenFiles();
            break;
        case 1:
            UnmountGba();
            StartUsb();
            break;
        case 2:
            CheckFirmware(browser);
            break;
        case 3:
            BackupFlash(browser);
            break;
        case 4:
            UpdateFirmware(browser);
            break;
    }
    DrawTop();
    DrawBottom();
}

static void formatVersion(char* dst, int size, const GbaFwHeader& h, bool zh)
{
    if (!h.superFw)
        mini_snprintf(dst, size, "%s", zh ? "没有 SuperFW" : "no SuperFW");
    else if (h.longgeVersion)
        mini_snprintf(dst, size, "Longge SC v0.%02u", h.longgeVersion);
    else
        mini_snprintf(dst, size, "SuperFW %s", h.variant);
}

bool GbaSlotProcess::FlashReady(GbaBrowser& browser)
{
    _cart = GbaCart::Detect();
    if (_dsiMode || !_cart.present)
    {
        browser.Alert(T("No GBA card", "没有 GBA 卡"),
            T("Put the Supercard in the GBA slot", "GBA 槽要插 Supercard"));
        return false;
    }
    UnmountGba(); // the flash and the SD card share the bus
    return true;
}

void GbaSlotProcess::CheckFirmware(GbaBrowser& browser)
{
    if (!FlashReady(browser))
        return;
    browser.Busy(T("Reading the flash", "正在读闪存"), nullptr);
    GbaFlashInfo flash = gbaFlash_identify();
    browser.SetOperation(T("Checking the firmware", "正在校验固件"), false);
    GbaFwFlashCheck check = gbaFw_checkFlash(&browser);

    char line1[96], line2[160], version[48];
    if (flash.ok)
        mini_snprintf(line1, sizeof(line1), T("Flash %08lx, %lu MiB, %lu KiB sectors", "闪存 %08lx，%lu MiB，扇区 %lu KiB"),
            flash.deviceId, flash.size >> 20, flash.blockSize >> 10);
    else
        mini_snprintf(line1, sizeof(line1), "%s", T("The flash doesn't answer (no CFI)", "闪存没有应答（读不到 CFI）"));
    formatVersion(version, sizeof(version), check.main, _zh);
    const char* sum = !check.mainChecked ? T("not checked", "没校验")
        : check.mainOk ? T("checksum OK", "校验通过") : T("CHECKSUM BAD", "校验失败！");
    if (check.boot.rescueVersion)
        mini_snprintf(line2, sizeof(line2), T("%s, %s; rescue loader %u", "%s，%s；救砖程序 %u"),
            version, sum, check.boot.rescueVersion);
    else
        mini_snprintf(line2, sizeof(line2), T("%s, %s; no rescue loader", "%s，%s；没有救砖程序"), version, sum);
    char detail[260];
    mini_snprintf(detail, sizeof(detail), "%s\n%s", line1, line2);
    browser.Alert(T("Firmware in the GBA card", "GBA 卡里的固件"), detail);
}

void GbaSlotProcess::BackupFlash(GbaBrowser& browser)
{
    if (!FlashReady(browser))
        return;
    char path[GBA_PATH_MAX];
    browser.SetOperation(T("Copying the flash", "正在备份闪存"), true);
    GbaFileResult result = gbaFlash_backup(GBA_FW_MAX_SIZE, path, sizeof(path), &browser);
    if (result == GbaFileResult::Ok)
        browser.Alert(T("Flash copied", "闪存已备份"), path);
    else if (result != GbaFileResult::Cancelled)
        browser.Alert(T("Copy failed", "备份失败"), browser.ResultText(result));
}

int GbaSlotProcess::FindFirmwareFiles(char (*paths)[GBA_PATH_MAX], int max)
{
    static FILINFO info;
    static const char* const kDirs[2] = { GBA_FW_DS_DIR, "gba:/" };
    int count = 0;
    bool gba = MountGba();
    for (int d = 0; d < 2 && count < max; d++)
    {
        if (d == 1 && !gba)
            break;
        DIR dir;
        if (f_opendir(&dir, kDirs[d]) != FR_OK)
            continue;
        while (count < max && f_readdir(&dir, &info) == FR_OK && info.fname[0])
        {
            if (info.fattrib & AM_DIR)
                continue;
            int len = strlen(info.fname);
            if (len < 4 || strcasecmp(info.fname + len - 3, ".fw") != 0)
                continue;
            if (info.fsize < 512 || info.fsize > GBA_FW_MAX_SIZE)
                continue;
            const char* sep = kDirs[d][strlen(kDirs[d]) - 1] == '/' ? "" : "/";
            mini_snprintf(paths[count++], GBA_PATH_MAX, "%s%s%s", kDirs[d], sep, info.fname);
        }
        f_closedir(&dir);
    }
    return count;
}

// Loads a .fw and checks it: NULL with the reason in error when it won't do.
static u8* loadFirmware(const char* path, u32& size, const char*& error, bool zh)
{
    #define TT(en, zhs) (zh ? zhs : en)
    FIL fil;
    if (f_open(&fil, path, FA_READ) != FR_OK)
    {
        error = TT("Can't open the file", "打不开文件");
        return nullptr;
    }
    size = f_size(&fil);
    u8* image = size >= 512 && size <= GBA_FW_MAX_SIZE ? (u8*)malloc(size) : nullptr;
    if (!image)
    {
        f_close(&fil);
        error = TT("Too big, or not enough memory", "文件太大或者内存不够");
        return nullptr;
    }
    UINT got = 0;
    bool ok = f_read(&fil, image, size, &got) == FR_OK && got == size;
    f_close(&fil);
    if (!ok)
    {
        free(image);
        error = TT("Can't read the file", "读文件出错");
        return nullptr;
    }
    GbaFwHeader boot = gbaFw_parseHeader(image);
    error = nullptr;
    if (!boot.superFw || boot.size != size)
        error = TT("Not a SuperFW firmware", "不是 SuperFW 固件");
    else if (strcmp(boot.variant, "Chis") != 0)
        error = TT("Not for the SuperChis", "不是 SuperChis 版的固件");
    else if (!gbaFw_checksumOk(image, size))
        error = TT("The file is damaged (checksum)", "文件损坏（校验不对）");
    else if (!boot.rescueVersion || size <= GBA_FW_RESCUE_OFFSET + 512)
        error = TT("No rescue loader in it (needs Longge SC v0.59 or later)", "没有救砖程序（要 Longge SC v0.59 以后的版本）");
    else
    {
        GbaFwHeader main = gbaFw_parseHeader(image + GBA_FW_RESCUE_OFFSET);
        if (!main.superFw || !main.longgeVersion || main.size < 512
            || GBA_FW_RESCUE_OFFSET + main.size > size
            || !gbaFw_checksumOk(image + GBA_FW_RESCUE_OFFSET, main.size))
            error = TT("Its main firmware is damaged", "里面的主固件损坏");
    }
    if (error)
    {
        free(image);
        return nullptr;
    }
    return image;
    #undef TT
}

void GbaSlotProcess::UpdateFirmware(GbaBrowser& browser)
{
    if (_dsiMode)
        return;
    static char paths[7][GBA_PATH_MAX];
    int count = FindFirmwareFiles(paths, 7);
    if (!count)
    {
        UnmountGba();
        browser.Alert(T("No .fw file", "没找到 .fw 文件"),
            T("Put it in /_pico/longge on the DS card, or in the GBA card's SD root",
              "放到 DS 卡的 /_pico/longge 里，或者 GBA 卡 SD 卡的根目录"));
        return;
    }
    const char* options[8];
    static char labels[7][80];
    for (int i = 0; i < count; i++)
    {
        mini_snprintf(labels[i], sizeof(labels[i]), "%s %s",
            strncmp(paths[i], "gba:", 4) == 0 ? T("GBA:", "GBA 卡：") : T("DS:", "DS 卡："), gbaPath_name(paths[i]));
        options[i] = labels[i];
    }
    options[count] = T("Back", "返回");
    int choice = browser.Choose(T("Which firmware?", "用哪个固件？"), options, count + 1);
    if (choice < 0 || choice >= count)
    {
        UnmountGba();
        return;
    }

    browser.Busy(T("Reading the file", "正在读文件"), gbaPath_name(paths[choice]));
    u32 size = 0;
    const char* error = nullptr;
    u8* image = loadFirmware(paths[choice], size, error, _zh);
    UnmountGba();
    if (!image)
    {
        browser.Alert(T("Can't use this file", "这个文件不能用"), error);
        return;
    }
    GbaFwHeader newMain = gbaFw_parseHeader(image + GBA_FW_RESCUE_OFFSET);

    // the card: a rescue loader that stays, and sectors that fit
    if (!FlashReady(browser))
    {
        free(image);
        return;
    }
    browser.Busy(T("Reading the flash", "正在读闪存"), nullptr);
    GbaFlashInfo flash = gbaFlash_identify();
    browser.SetOperation(T("Checking the firmware", "正在校验固件"), false);
    GbaFwFlashCheck check = gbaFw_checkFlash(&browser);
    const char* refuse = nullptr;
    if (!flash.ok || flash.regions != 1 || !flash.blockSize || (GBA_FW_RESCUE_OFFSET % flash.blockSize) != 0
        || flash.size < GBA_FW_RESCUE_OFFSET + newMain.size)
        refuse = T("This flash isn't one I know how to write", "这块闪存的规格我没把握写");
    else if (!check.boot.superFw || !check.boot.rescueVersion)
        refuse = T("No rescue loader in the card: update it once from the card itself (v0.59 or later)",
                   "卡里还没有救砖程序：先在卡上自己升级一次（v0.59 以后）");
    if (refuse)
    {
        free(image);
        browser.Alert(T("Not updating", "不升级"), refuse);
        return;
    }

    char now[48], next[48], question[160], detail[160];
    formatVersion(now, sizeof(now), check.main, _zh);
    formatVersion(next, sizeof(next), newMain, _zh);
    mini_snprintf(question, sizeof(question), T("Update %s to %s?", "把 %s 升级成 %s？"), now, next);
    mini_snprintf(detail, sizeof(detail), T("Rescue loader %u stays; flash copied first", "救砖程序 %u 不动，先备份闪存"),
        check.boot.rescueVersion);
    if (!browser.Confirm(question, detail, T("Update", "升级"), T("Cancel", "取消"))
        || !browser.Confirm(T("Sure? Keep the power on", "真的升级？中途别断电"),
            gbaPath_name(paths[choice]), T("Yes, update", "确定升级"), T("Cancel", "取消")))
    {
        free(image);
        return;
    }

    char backup[GBA_PATH_MAX];
    browser.SetOperation(T("Copying the flash", "正在备份闪存"), false);
    GbaFileResult copied = gbaFlash_backup(GBA_FW_MAX_SIZE, backup, sizeof(backup), &browser);
    if (copied != GbaFileResult::Ok)
    {
        free(image);
        browser.Alert(T("Flash copy failed, not updating", "闪存备份失败，不升级"), browser.ResultText(copied));
        return;
    }

    static const char* steps[2][3] = {
        { "Erasing", "Writing", "Checking" },
        { "擦除", "写入", "校验" } };
    browser.SetOperation(T("Updating the firmware", "正在升级固件"), false);
    GbaFwUpdateResult result = gbaFw_writeMain(image, newMain.size, flash, &browser, steps[_zh ? 1 : 0]);
    free(image);
    if (result == GbaFwUpdateResult::Ok)
    {
        _cart = GbaCart::Detect();
        browser.Alert(T("Firmware updated", "固件升级好了"), next);
        return;
    }
    const char* what = result == GbaFwUpdateResult::EraseError ? T("Erase failed", "擦除失败")
        : result == GbaFwUpdateResult::WriteError ? T("Write failed", "写入失败") : T("Check failed", "校验不对");
    mini_snprintf(detail, sizeof(detail),
        T("%s. The rescue loader is untouched: hold L while turning the GBA card on, with longge-rescue.fw in its SD root.",
          "%s。救砖程序没动：把 longge-rescue.fw 放到 GBA 卡 SD 根目录，按住 L 开机。"), what);
    browser.Alert(T("Update failed", "升级失败"), detail);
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

    // the picked game's save to the DS card first, while the SD card is still ours
    if (_cart.superFw && _game[0] && _saveBackup && MountGba())
    {
        gbaFill(BOTTOM_FB, 0, 0, 256, 22, kPanel);
        gbaText_draw(BOTTOM_FB, 192, 128, 4, 250, T("Backing up the save...", "正在备份存档"), kText, _font, GbaTextAlign::Center);
        GbaSaveBackupResult backup = gbaSaves_backup(_game);
        if (backup.error)
        {
            UnmountGba();
            ShowMessage(T("Save backup failed, START again to go on", "存档备份出错，再按 START 照样启动"));
            if (!_saveBackupWarned)
            {
                _saveBackupWarned = true;
                return;
            }
        }
    }
    // the SD card goes back to the firmware: the card ends in flash mode
    UnmountGba();
    // (the cart's header again: the SD card mode may have left the bus busy)
    GbaCart::ClaimSlot();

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
