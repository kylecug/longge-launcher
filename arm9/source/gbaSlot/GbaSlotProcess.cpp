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
#include "classicUi/ClassicColors.h"
#include "GbaBrowser.h"
#include "GbaPages.h"
#include "ui/Ui.h"
#include "ui/UiDialogs.h"
#include "ui/UiList.h"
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
#define LONGGE_DS_VERSION   "0.15"
#define CUSTOM_BORDER_PATH  "/_pico/longge/gbaborder.bmp"

// the first Longge SC that opens the game picked here
#define LONGGE_LAUNCH_VERSION 65
// the first Longge SC that opens a NOR game picked here
#define LONGGE_NOR_LAUNCH_VERSION 67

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

// Every Chinese text of this page: Chinese only when all of it has glyphs (the
// built-in fonts are Japanese; simplified characters need /_pico/fonts/cjk.nft2)
#include "ui/UiChinese.inc"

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

static GbaSlotProcess::Request sRequest = GbaSlotProcess::Request::Home;

void GbaSlotProcess::SetRequest(Request request)
{
    sRequest = request;
}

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
    _smallFont = fontRepository.GetFont(FontType::Medium7_5);
    _zh = gbaText_canRender(_font, kUiChinese) && gbaText_canRender(_titleFont, kUiChinese);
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
    _level &= 3;
    _border = appSettings.gbaBorder;
    _borderInfo = appSettings.gbaBorderInfo;
    _saveBackup = appSettings.gbaSaveBackup;
    _sounds = appSettings.gbaSounds;
    copyUtf8(_game, sizeof(_game), appSettings.gbaGame.GetString());
    // a game of the Supercard's card ("gba:/...") or of its NOR flash ("nor:<name>")
    if (strncmp(_game, "gba:/", 5) && strncmp(_game, "nor:", 4))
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
    ui::Init(_font, _titleFont, _smallFont, _accent, _zh);
#ifndef LONGGE_APP
    {
        // the dialogs wear the launcher's theme, not the DS favourite colour
        const auto& colors = classic::Current();
        ui::UseColors(colors.fg, colors.bg, colors.ft, colors.hi, colors.hiBlend, colors.sh);
    }
#endif
    ui::SetBatterySource(gbaIpc_getBatteryLow);
    ui::SetSounds(_sounds);
#ifdef LONGGE_APP
    MainLoop();
#else
    // the launcher has the pages and the settings; this is only the one job it handed over
    Request request = sRequest;
    sRequest = Request::Home;
    RunRequest(request);
#endif
}

void GbaSlotProcess::RunRequest(Request request)
{
    using namespace ui;
    Background(Bottom());
    StatusBar(Bottom(), UiIcon::Cart, T("GBA slot", "GBA 卡槽"));
    Background(Top());
    Invalidate(false);
    Invalidate(true);
    Frame();
    FadeTo(16, 8);
    GbaBrowser browser(false);
    switch (request)
    {
        case Request::Check:
            CheckFirmware(browser);
            break;
        case Request::Backup:
            BackupFlash(browser);
            break;
        case Request::Update:
            UpdateFirmware(browser);
            break;
        case Request::Rescue:
            RescueFirmware(browser);
            break;
        case Request::Usb:
            if (!_hasUsb)
            {
                Alert(T("No USB", "不能连电脑"), T("Only a DSpico answers the USB commands", "只有 DSpico 才能当 U 盘用"),
                    AlertKind::Warning);
                break;
            }
            UnmountGba();
            StartUsb(); // does not come back
            break;
        default:
            Launch(); // comes back only when it could not start
            break;
    }
    Leave();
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
    appSettings.gbaSounds = _sounds;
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
// Home: the game that starts, and four tiles

bool GbaSlotProcess::GbaCard() const
{
    return !_dsiMode && _cart.present && _cart.superFw;
}

void GbaSlotProcess::CartText(char* dst, int size, bool& warn) const
{
    warn = false;
    if (_dsiMode)
    {
        mini_snprintf(dst, size, "%s", T("DSi mode: no GBA mode", "DSi 模式，不能切到 GBA 模式"));
        warn = true;
    }
    else if (!_cart.present)
    {
        mini_snprintf(dst, size, "%s", T("No cart in the GBA slot", "GBA 槽没插卡"));
        warn = true;
    }
    else if (_cart.longgeVersion != 0)
        mini_snprintf(dst, size, "Longge SC v0.%02d", _cart.longgeVersion);
    else if (_cart.superFw)
        mini_snprintf(dst, size, "SuperFW");
    else
        mini_snprintf(dst, size, "%s %s", _cart.title, _cart.gameCode);
}

// the home page as last drawn, without the toast: what a toast's band
// copies back while it slides (the page's shadows are slow to draw)
static UiCanvas* sHomePage;

static void composeHome(int y, int h)
{
    using namespace ui;
    if (ToastShowing() || ToastDirty())
    {
        // the toast's band too
        int y1 = y + h > 192 ? 192 : y + h;
        if (h <= 0 || y > 126)
            y = 126;
        y1 = 192;
        h = y1 - y;
    }
    if (h <= 0)
        return;
    Bottom().CopyRect(*sHomePage, 0, y, 256, h);
    DrawToast(Bottom());
    Invalidate(false, y, h);
}

void GbaSlotProcess::DrawHome(bool hintsOnly)
{
    pages::HomeModel m = {};
    char cart[64], quick[96], level[16];
    bool cartWarn;
    CartText(cart, sizeof(cart), cartWarn);
    m.game = _game[0] ? path_name(_game) : nullptr;
    m.cart = cart;
    m.cartWarn = cartWarn;
    if (m.game && GbaCard() && _cart.longgeVersion < LONGGE_LAUNCH_VERSION)
    {
        // an older firmware opens its menu, not the game
        m.note = T("Needs Longge SC v0.65+", "要固件 v0.65 以上");
        m.noteWarn = true;
    }
    else if (m.game && !GbaCard() && !cartWarn)
    {
        m.note = T("This cart can't open it", "这张卡打不开它");
        m.noteWarn = true;
    }
    m.canLaunch = !_dsiMode && _cart.present;
    m.gbaCard = GbaCard();
#ifdef LONGGE_APP
    m.powerOff = true;
#endif
    if (_hasLevels)
        mini_snprintf(level, sizeof(level), T("brightness %d", "亮度 %d"), _level + 1);
    mini_snprintf(quick, sizeof(quick), "%s · %s · %s",
        _bottom ? T("bottom screen", "下屏") : T("top screen", "上屏"),
        _hasLevels ? level : T("brightness on/off", "亮度只能开关"),
        _border ? T("border on", "有边框") : T("no border", "无边框"));
    m.quick = quick;
    m.focus = _focus;
    if (!sHomePage)
        sHomePage = new UiCanvas();
    // drawn into the bottom picture (its status bar clock is kept up to
    // date there), then kept
    if (hintsOnly)
    {
        pages::DrawHomeHints(ui::Bottom(), m);
        sHomePage->CopyRect(ui::Bottom(), 0, ui::HINT_Y, 256, ui::HINT_H);
        composeHome(ui::HINT_Y, ui::HINT_H);
    }
    else
    {
        pages::DrawHome(ui::Bottom(), m);
        sHomePage->CopyFrom(ui::Bottom());
        composeHome(0, 192);
    }
}

void GbaSlotProcess::PlaceHomeCursor(bool jump)
{
    // the cursor glides to the focused card: only the sprites move
    int x, y, w, h;
    pages::HomeFocusRect(_focus, x, y, w, h);
    int target[4] = { x << 4, y << 4, w << 4, h << 4 };
    for (int i = 0; i < 4; i++)
        _h16[i] = jump || _h16[i] < 0 ? target[i] : ui::Ease(_h16[i], target[i], 4);
    ui::SetCursor(ui::Px(_h16[0]), ui::Px(_h16[1]), ui::Px(_h16[2]), ui::Px(_h16[3]),
        pages::HomeCursorRadius(_focus));
}

void GbaSlotProcess::DrawHomeTop(int parts)
{
    pages::HomeTopModel m = {};
    Clock clock = ReadClock();
    char date[48], birthday[32], cart[64], level[16];
    bool cartWarn;
    FormatDate(date, sizeof(date), clock, true);
    CartText(cart, sizeof(cart), cartWarn);
    m.date = date;
    m.name = _name[0] ? _name : nullptr;
    if (PersonalData->birthMonth >= 1 && PersonalData->birthMonth <= 12)
    {
        if (_zh)
            mini_snprintf(birthday, sizeof(birthday), "生日 %d月%d日", PersonalData->birthMonth, PersonalData->birthDay);
        else
            mini_snprintf(birthday, sizeof(birthday), "Birthday %d-%d", PersonalData->birthMonth, PersonalData->birthDay);
        m.birthday = birthday;
        m.birthdayToday = PersonalData->birthMonth == clock.month && PersonalData->birthDay == clock.day;
    }
    m.model = _dsiMode ? "DSi / 3DS" : (_hasLevels ? "DS Lite" : T("DS (original)", "初代 DS"));
    m.cart = cart;
    m.cartWarn = cartWarn;
    m.screen = _bottom ? T("Bottom", "下屏") : T("Top", "上屏");
    mini_snprintf(level, sizeof(level), "%d / 4", _level + 1);
    m.brightness = _hasLevels ? level : T("on/off only", "只能开关");
    m.border = _border;
    m.focus = _focus;
    m.gbaCard = GbaCard();
    m.version = "Longge DS " LONGGE_DS_VERSION;
    pages::DrawHomeTop(ui::Top(), m, parts);
    int y, h;
    pages::HomeTopBand(parts, y, h);
    ui::Invalidate(true, y, h);
}

void GbaSlotProcess::Leave()
{
#ifdef LONGGE_APP
    // a stand-alone app has no launcher to go back to: B powers off
    if (!ui::Confirm(T("Power off?", "关机吗？"), T("Settings are kept", "设置会保存"),
        T("Power off", "关机"), T("Cancel", "取消"), true))
        return;
#endif
    SaveSettings();
    UnmountGba();
#ifdef LONGGE_APP
    ui::FadeTo(0, 10);
    gbaIpc_powerOff();
    while (true)
        VBlank::Wait();
#else
    ui::FadeTo(0, 10);
    // give the launcher its video back: no cursor sprites, blending or VRAM E
    ui::HideCursor();
    REG_DISPCNT_A = DISPCNT_BITMAP_BG3;
    REG_BLDCNT_A = 0;
    mem_setVramEMapping(MEM_VRAM_E_LCDC);
    RestoreLauncherBacklight();
    gProcessManager.Goto<App>();
    _exit = true;
#endif
}

void GbaSlotProcess::OpenHomeItem(int focus)
{
    switch (focus)
    {
        case pages::HOME_PLAY:
            Launch();
            break;
        case pages::HOME_GAMES:
            OpenPicker();
            break;
        case pages::HOME_FILES:
            OpenFiles();
            break;
        case pages::HOME_SETTINGS:
            OpenSettings();
            break;
        case pages::HOME_TOOLS:
            OpenTools();
            break;
    }
    _redraw = true;
    _redrawTop = true;
}

void GbaSlotProcess::MainLoop()
{
    using namespace ui;
    _focus = pages::HOME_PLAY;
    DrawHome();
    DrawHomeTop();
    PlaceHomeCursor(true);
    Frame();
    FadeTo(16, 10);
    int lastMinute = ReadClock().minute;
    while (!_exit)
    {
        PlaceHomeCursor(false);
        // the bottom: the whole page only when what it shows changed; a new
        // focus changes the hints; the toast's band while it slides
        if (_redraw)
            DrawHome();
        else if (_redrawHints)
            DrawHome(true);
        else if (ToastDirty())
            composeHome(HINT_Y, 0);
        _redraw = _redrawHints = false;
        // the top: its help a few frames after a focus change, the clock when
        // the minute turns
        if (_redrawTop)
        {
            DrawHomeTop();
            lastMinute = ReadClock().minute;
            _redrawTop = false;
            _topFocusWait = 0;
        }
        else if (_topFocusWait > 0 && --_topFocusWait == 0)
            DrawHomeTop(pages::TOP_FOCUS);
        else if ((FrameCount() % 30) == 0)
        {
            Clock clock = ReadClock();
            if (clock.minute != lastMinute)
            {
                lastMinute = clock.minute;
                DrawHomeTop(pages::TOP_CLOCK);
            }
        }
        Frame();

        const Input& in = In();
        pages::HomeModel hm = {};
        hm.game = _game[0] ? _game : nullptr;
        hm.focus = _focus;
        hm.canLaunch = !_dsiMode && _cart.present;
#ifdef LONGGE_APP
        hm.powerOff = true;
#endif
        Hint hints[4];
        int n = pages::HomeHints(hm, hints);
        int hint = HintTapped(hints, n);
        if (in.penDown || in.penUp)
            _redraw = true; // the pressed look

        int focus = _focus;
        if (Pressed(key::B) || hint == pages::HINT_BACK)
        {
            Play(Sfx::Back);
            Leave();
            _redraw = true;
            continue;
        }
        if (Pressed(key::Start) || hint == pages::HINT_LAUNCH)
        {
            OpenHomeItem(pages::HOME_PLAY);
            continue;
        }
        if ((Pressed(key::X) || hint == pages::HINT_MENU) && _focus == pages::HOME_PLAY && _game[0])
        {
            _game[0] = 0;
            _changed = true;
            Play(Sfx::Toggle);
            Toast(T("Starts the firmware's menu now", "改成启动固件菜单了"));
            _redraw = _redrawTop = true;
            continue;
        }
        if (Pressed(key::A) || hint == pages::HINT_OPEN)
        {
            if (_focus != pages::HOME_PLAY)
                Play(Sfx::Open);
            OpenHomeItem(_focus);
            continue;
        }
        if (Repeat(key::Down) && _focus == pages::HOME_PLAY)
            focus = _lastTile;
        else if (Repeat(key::Up) && _focus != pages::HOME_PLAY)
            focus = pages::HOME_PLAY;
        else if (Repeat(key::Left) && _focus > pages::HOME_GAMES)
            focus = _focus - 1;
        else if (Repeat(key::Right) && _focus != pages::HOME_PLAY && _focus < pages::HOME_TOOLS)
            focus = _focus + 1;
        else if (Pressed(key::L) || Pressed(key::R))
        {
            // L and R step through all five
            int step = Pressed(key::L) ? -1 : 1;
            focus = (_focus + step + pages::HOME_COUNT) % pages::HOME_COUNT;
        }

        if (in.penUp)
        {
            // a tap: where the pen went down and came up on the same card
            int down = pages::HomeHit(in.downX, in.downY);
            if (down >= 0 && down == pages::HomeHit(in.x, in.y))
            {
                _focus = down;
                if (down != pages::HOME_PLAY)
                    _lastTile = down;
                _redrawTop = true;
                if (down == pages::HOME_PLAY)
                {
                    // the play button starts, the rest of the card picks the game
                    bool play = HitTest(in.x, in.y, 196, 36, 44, 44);
                    if (!play && GbaCard())
                    {
                        Play(Sfx::Open);
                        OpenHomeItem(pages::HOME_GAMES);
                        continue;
                    }
                }
                else
                    Play(Sfx::Open);
                OpenHomeItem(down);
                continue;
            }
        }

        if (focus != _focus)
        {
            _focus = focus;
            if (focus != pages::HOME_PLAY)
                _lastTile = focus;
            Play(Sfx::Move);
            // the cursor starts moving in the next frame; the top screen's
            // help follows when the cursor is nearly there
            _redrawHints = true;
            _topFocusWait = 3;
        }
    }
}

// ---------------------------------------------------------------------------
// Settings

void GbaSlotProcess::OpenSettings()
{
    using namespace ui;
    pages::SettingsModel m = {};
    m.focus = 0;
    int x, y, w, h;
    pages::SettingRect(0, x, y, w, h);
    m.hy16 = y << 4;
    auto values = [&] ()
    {
        m.bottom = _bottom;
        m.level = _level;
        m.hasLevels = _hasLevels;
        m.border = _border;
        m.borderInfo = _borderInfo;
        m.saveBackup = _saveBackup;
        m.sounds = _sounds;
        m.gbaCard = GbaCard();
    };
    auto toggleOn = [&] (int row)
    {
        switch (row)
        {
            case pages::SET_BORDER: return m.border;
            case pages::SET_BORDER_INFO: return m.border && m.borderInfo;
            case pages::SET_SAVE_BACKUP: return m.saveBackup;
            case pages::SET_SOUNDS: return m.sounds;
        }
        return false;
    };
    values();
    for (int row = 0; row < pages::SET_COUNT; row++)
        m.toggle16[row] = toggleOn(row) ? 16 : 0;
    m.seg16[0] = pages::SettingSegX(pages::SET_SCREEN, m.bottom ? 1 : 0) << 4;
    m.seg16[1] = pages::SettingSegX(pages::SET_BRIGHTNESS, m.level) << 4;

    // one change of a row: value -1 steps back, 1 forward, 2 flips, or the
    // segment tapped (10 + index)
    auto change = [&] (int row, int how)
    {
        switch (row)
        {
            case pages::SET_SCREEN:
                _bottom = how >= 10 ? how == 11 : how == 2 ? !_bottom : how > 0;
                break;
            case pages::SET_BRIGHTNESS:
            {
                if (!_hasLevels)
                {
                    Play(Sfx::Error);
                    Toast(T("The original DS has no brightness levels", "初代 DS 的背光只能开关"), true);
                    return;
                }
                int level = how >= 10 ? how - 10 : how == 2 ? (_level + 1) & 3 : _level + how;
                if (level < 0 || level > 3)
                {
                    Play(Sfx::Error);
                    return;
                }
                _level = level;
                // shown right away, so the level can be judged on the screen
                backlight_setLevel(_level);
                break;
            }
            case pages::SET_BORDER:
                _border = how == 2 ? !_border : how > 0;
                break;
            case pages::SET_BORDER_INFO:
                if (!_border)
                {
                    Play(Sfx::Error);
                    Toast(T("Turn the border on first", "先把边框打开"), true);
                    return;
                }
                _borderInfo = how == 2 ? !_borderInfo : how > 0;
                break;
            case pages::SET_SAVE_BACKUP:
                _saveBackup = how == 2 ? !_saveBackup : how > 0;
                break;
            case pages::SET_SOUNDS:
                _sounds = how == 2 ? !_sounds : how > 0;
                SetSounds(_sounds);
                break;
        }
        _changed = true;
        Play(row <= pages::SET_BRIGHTNESS ? Sfx::Move : Sfx::Toggle);
    };

    // the rows a change of a row shows on: the border's switch greys out
    // the row of its info
    auto changedRows = [] (int row)
    {
        int rows = 1 << row;
        if (row == pages::SET_BORDER)
            rows |= 1 << pages::SET_BORDER_INFO;
        return rows;
    };
    bool redraw = true;
    int rowsDirty = 0; // rows whose value changed
    int topWait = 1;
    Transition(1);
    while (true)
    {
        values();
        // the cursor: sprites, nothing redrawn
        pages::SettingRect(m.focus, x, y, w, h);
        m.hy16 = Ease(m.hy16, y << 4, 4);
        pages::SettingsCursor(m);
        // a switch or a pill that moves redraws its own row only
        int rowsMoving = rowsDirty;
        rowsDirty = 0;
        for (int row = 0; row < pages::SET_COUNT; row++)
        {
            int next = Ease(m.toggle16[row], toggleOn(row) ? 16 : 0, 4);
            if (next != m.toggle16[row])
                rowsMoving |= 1 << row;
            m.toggle16[row] = next;
        }
        int segTarget[2] = { pages::SettingSegX(pages::SET_SCREEN, m.bottom ? 1 : 0) << 4,
            pages::SettingSegX(pages::SET_BRIGHTNESS, m.level) << 4 };
        for (int i = 0; i < 2; i++)
        {
            int next = Ease(m.seg16[i], segTarget[i], 4);
            if (next != m.seg16[i])
                rowsMoving |= 1 << (i == 0 ? pages::SET_SCREEN : pages::SET_BRIGHTNESS);
            m.seg16[i] = next;
        }
        if (redraw || ToastDirty())
        {
            pages::DrawSettings(Bottom(), m);
            DrawToast(Bottom());
            Invalidate(false);
            redraw = false;
        }
        else if (rowsMoving)
        {
            for (int row = 0; row < pages::SET_COUNT; row++)
            {
                if (!(rowsMoving & (1 << row)))
                    continue;
                int by, bh;
                pages::SettingBand(row, by, bh);
                pages::DrawSettings(Bottom(), m, row);
                Invalidate(false, by, bh);
            }
            if (ToastShowing())
            {
                // the toast stays on top of the rows
                pages::DrawSettings(Bottom(), m);
                DrawToast(Bottom());
                Invalidate(false);
            }
        }
        // the top: after the cursor has nearly arrived
        if (topWait > 0 && --topWait == 0)
        {
            pages::DrawSettingsTop(Top(), m);
            Invalidate(true);
        }
        Frame();

        const Input& in = In();
        // (the same hints as the page draws: a tap is matched by their layout)
        Hint hints[] = { { "B", T("Back", "返回"), 1, false, false }, { "A", T("Change", "切换"), 2, false, true } };
        int hint = HintTapped(hints, 2);
        if (in.penDown || in.penUp)
            redraw = true; // the pressed look of the hints
        if (Pressed(key::B) || hint == 1)
        {
            Play(Sfx::Back);
            break;
        }
        int focus = m.focus;
        if (Repeat(key::Up))
            focus = (m.focus + pages::SET_COUNT - 1) % pages::SET_COUNT;
        else if (Repeat(key::Down))
            focus = (m.focus + 1) % pages::SET_COUNT;
        else if (Repeat(key::Left) || Repeat(key::Right))
        {
            change(m.focus, Repeat(key::Left) ? -1 : 1);
            rowsDirty |= changedRows(m.focus);
            topWait = 1;
        }
        else if (Pressed(key::A) || hint == 2)
        {
            change(m.focus, 2);
            rowsDirty |= changedRows(m.focus);
            topWait = 1;
        }
        else if (in.penDown)
        {
            int row = pages::SettingHit(in.x, in.y);
            if (row >= 0)
            {
                focus = row;
                int seg = row <= pages::SET_BRIGHTNESS ? pages::SettingSegHit(row, in.x, in.y) : -1;
                if (seg >= 0)
                    change(row, 10 + seg);
                else if (row > pages::SET_BRIGHTNESS)
                    change(row, 2);
                m.focus = row;
                rowsDirty |= changedRows(row);
                topWait = 1;
            }
        }
        if (focus != m.focus)
        {
            m.focus = focus;
            Play(Sfx::Move);
            topWait = 3;
        }
    }
    SaveSettings();
    Transition(-1);
}

// ---------------------------------------------------------------------------
// Tools

void GbaSlotProcess::OpenTools()
{
    using namespace ui;
    enum { TOOL_FILES, TOOL_USB, TOOL_CHECK, TOOL_BACKUP, TOOL_UPDATE, TOOL_RESCUE };
    pages::ToolItem items[6];
    int ids[6];
    int count = 0;
    bool cart = !_dsiMode && _cart.present;
    ids[count] = TOOL_FILES;
    items[count++] = { UiIcon::Folder, T("Files", "文件管理"), T("DS card and GBA card", "DS 卡和 GBA 卡互相复制"),
        T("Copy, delete and rename files on the DS card and on the Supercard's SD card, and copy between them.",
          "管理 DS 卡和 Supercard 的 SD 卡上的文件：复制、删除、改名，两张卡之间互相复制。"), false, false };
    if (_hasUsb)
    {
        ids[count] = TOOL_USB;
        items[count++] = { UiIcon::Usb, T("USB drive", "USB 连电脑"), T("The DS card on the PC", "DS 卡当 U 盘用"),
            T("The DSpico's SD card shows up on the PC as a drive. Use an A-to-C cable. B powers off afterwards.",
              "DSpico 的 SD 卡在电脑上当 U 盘用，要用 A 转 C 的线。用完按 B 关机。"), false, false };
    }
    ids[count] = TOOL_CHECK;
    items[count++] = { UiIcon::Search, T("Check the firmware", "检查固件"), T("Reads only", "只读，不写"),
        T("Reads the Supercard's flash: the firmware's version and checksum, and the rescue loader.",
          "读 Supercard 的闪存：固件版本、校验和救砖程序。只读，不改任何东西。"), !cart, false };
    ids[count] = TOOL_BACKUP;
    items[count++] = { UiIcon::Download, T("Back up the flash", "备份闪存"), T("To the DS card", "存到 DS 卡"),
        T("Copies the whole firmware area of the flash to /_pico/longge/flash on the DS card.",
          "把闪存里整个固件区复制到 DS 卡的 /_pico/longge/flash。"), !cart, false };
    ids[count] = TOOL_UPDATE;
    items[count++] = { UiIcon::Upload, T("Update the firmware", "升级固件"), T("From a .fw file", "用 .fw 文件"),
        T("Writes a Longge SC .fw from the DS card's /_pico/longge or the GBA card's SD root. The rescue loader stays, the flash is backed up first.",
          "用 DS 卡 /_pico/longge 里或 GBA 卡 SD 根目录的 .fw 升级。救砖程序不动，先备份闪存。"), !cart, true };
    ids[count] = TOOL_RESCUE;
    items[count++] = { UiIcon::Upload, T("Rescue the card", "强制写入（救砖）"), T("Even unrecognised", "认不到卡也能写"),
        T("For a Supercard nothing recognises (no Nintendo logo): writes a whole .fw, rescue loader and all, from the start of the flash. The NOR games stay.",
          "给认不到的 Supercard（开机没有 Nintendo 标志）用：从闪存开头写入完整的 .fw，救砖程序一起写。NOR 里的游戏不动。"), _dsiMode, true };

    UiList list;
    pages::ToolsList(list);
    list.Reset(count, 0);
    char firmware[64];
    bool warn;
    bool redraw = true;
    int topWait = 1;
    Transition(1);
    while (true)
    {
        int moved = list.Animate();
        pages::ToolsCursor(list);
        if (redraw || ToastDirty())
        {
            pages::DrawTools(Bottom(), list, items, count);
            DrawToast(Bottom());
            Invalidate(false);
            redraw = false;
        }
        else if (moved & UiList::ANIM_SCROLL)
        {
            // a scroll redraws the list's band only
            pages::DrawTools(Bottom(), list, items, count, true);
            if (ToastShowing())
                DrawToast(Bottom());
            Invalidate(false, list.Y(), ToastShowing() ? 192 - list.Y() : list.H());
        }
        if (topWait > 0 && --topWait == 0)
        {
            CartText(firmware, sizeof(firmware), warn);
            pages::DrawToolsTop(Top(), items[list.Cursor()], firmware, _flashText[0] ? _flashText : nullptr);
            Invalidate(true);
        }
        Frame();

        const Input& in = In();
        Hint hints[] = { { "B", T("Back", "返回"), 1, false, false }, { "A", T("Open", "打开"), 2, false, true } };
        int hint = HintTapped(hints, 2);
        if (in.penDown || in.penUp)
            redraw = true;
        if (Pressed(key::B) || hint == 1)
        {
            Play(Sfx::Back);
            break;
        }
        UiList::Action action = hint == 2 ? UiList::OPEN : list.HandleInput(false);
        if (action == UiList::MOVED)
            topWait = 3;
        if (action != UiList::OPEN)
            continue;
        int index = list.Cursor();
        if (items[index].disabled)
        {
            Play(Sfx::Error);
            Toast(T("Needs a Supercard in the GBA slot", "要在 GBA 槽插 Supercard"), true);
            continue;
        }
        Play(Sfx::Open);
        switch (ids[index])
        {
            case TOOL_FILES:
                OpenFiles();
                break;
            case TOOL_USB:
                if (Confirm(T("Connect to the PC?", "连电脑当 U 盘？"),
                    T("This page can't be used until power off", "连上以后只能关机退出"), T("Connect", "连接"), T("Cancel", "取消")))
                {
                    UnmountGba();
                    StartUsb();
                }
                break;
            default:
            {
                GbaBrowser browser(false);
                if (ids[index] == TOOL_CHECK)
                    CheckFirmware(browser);
                else if (ids[index] == TOOL_BACKUP)
                    BackupFlash(browser);
                else if (ids[index] == TOOL_RESCUE)
                    RescueFirmware(browser);
                else
                    UpdateFirmware(browser);
                break;
            }
        }
        redraw = true;
        topWait = 1;
        Transition(-1);
    }
    Transition(-1);
}

// ---------------------------------------------------------------------------
// USB mode (DSpico): the SD card as a USB drive, plus the debug monitor

// what the ARM7 saw in USB mode (common/usbDiag.h); the ARM7 writes it
static usb_diag_t sUsbDiag;

void GbaSlotProcess::StartUsb()
{
    // the last time the SD card is touched from here: the PC owns it now
    SaveSettings();
    GbaCart::ReleaseSlot();
    SHARED_USB_STATE = 0;
    gbaIpc_startUsb(&sUsbDiag);
    ui::Transition(1);
    UsbLoop();
}

void GbaSlotProcess::UsbLoop()
{
    using namespace ui;
    u16 shown = 0xFFFF;
    char lines[3][96];
    while (true)
    {
        u16 state = SHARED_USB_STATE;
        // twice a second: the counts change all the time
        if (state != shown || (FrameCount() % 30) == 0)
        {
            shown = state;
            pages::UsbModel m = {};
            m.started = (state & 1) != 0;
            m.mounted = (state & 2) != 0;
            m.monitor = (state & 4) != 0;
            m.commands = state >> 8;
            // what the DSpico said, as counts: one photo of this shows where it stops
            DC_InvalidateRange(&sUsbDiag, sizeof(sUsbDiag));
            usb_diag_t d = sUsbDiag;
            const char* yes = T("yes", "有");
            const char* no = T("no", "无");
            mini_snprintf(lines[0], sizeof(lines[0]), T("irq %u  polls %u  events %u  cmds %u", "中断 %u  读事件 %u  有事件 %u  命令 %u"),
                (unsigned)d.irqs, (unsigned)d.polls, (unsigned)d.events, (unsigned)d.commands);
            mini_snprintf(lines[1], sizeof(lines[1]), T("last %08X  reset %s  request %s", "最后事件 %08X  复位 %s  请求 %s"),
                (unsigned)d.lastEvent, (state & USB_STATE_RESET) ? yes : no, (state & USB_STATE_SETUP) ? yes : no);
            unsigned sdMb = (unsigned)(d.sdBlocks >> 11);
            mini_snprintf(lines[2], sizeof(lines[2]), T("SD %u MB  checks %u  end %04X%s", "SD %u MB  自检 %u 次  末尾 %04X%s"),
                sdMb, (unsigned)d.sdChecks, (unsigned)d.sdFooter,
                d.sdChecks == 0 ? "" : d.sdFooter == 0xAA55 ? T(" ok", " 正常") : T(" bad", " 不对"));
            m.lines[0] = lines[0];
            m.lines[1] = lines[1];
            m.lines[2] = lines[2];
            m.lineWarn[1] = (state & USB_STATE_NO_ANSWER) != 0;
            pages::DrawUsb(Bottom(), m);
            Invalidate(false);
            pages::DrawUsbTop(Top(), m);
            Invalidate(true);
        }
        Frame();
        Hint hints[] = { { "B", T("Power off", "关机"), 1, true, true } };
        if (Pressed(key::B) || HintTapped(hints, 1) == 1)
        {
            FadeTo(0, 10);
            gbaIpc_powerOff();
            while (true)
                VBlank::Wait();
        }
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
    ui::Alert(T("No GBA card's SD card", "用不了 GBA 卡的 SD 卡"), text, ui::AlertKind::Warning);
}

void GbaSlotProcess::OpenPicker()
{
    if (!GbaCard())
    {
        // the cart may have been put in since
        if (!_dsiMode)
            _cart = GbaCart::Detect();
        if (!GbaCard())
        {
            ui::Play(ui::Sfx::Error);
            ui::Toast(T("The game list needs a Supercard", "选游戏要插 Supercard"), true);
            return;
        }
    }
    ui::Busy(T("Reading the GBA card", "正在读 GBA 卡"));
    bool mounted = MountGba();
    ui::EndPanel();
    if (!mounted)
    {
        ShowGbaError();
        return;
    }
    char path[FILE_PATH_MAX];
    copyUtf8(path, sizeof(path), _game);
    GbaBrowser::PickResult result;
    {
        GbaBrowser browser(true);
        result = browser.Pick(path, sizeof(path));
    }
    if (result != GbaBrowser::PICK_CANCEL)
    {
        copyUtf8(_game, sizeof(_game), path);
        _changed = true;
        _focus = pages::HOME_PLAY;
    }
    if (result == GbaBrowser::PICK_LAUNCH)
        Launch();
    else if (result == GbaBrowser::PICK_CHOSEN && _cart.longgeVersion < LONGGE_LAUNCH_VERSION)
        ui::Toast(T("Longge SC v0.65 or newer opens it", "固件要 Longge SC v0.65 以上才会直接打开"), true);
}

void GbaSlotProcess::OpenFiles()
{
    bool gba = false;
    if (GbaCard())
    {
        ui::Busy(T("Reading the GBA card", "正在读 GBA 卡"));
        gba = MountGba(); // the DS card works without it
        ui::EndPanel();
    }
    GbaBrowser browser(gba);
    browser.Manage();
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

bool GbaSlotProcess::FlashReady()
{
    _cart = GbaCart::Detect();
    if (_dsiMode || !_cart.present)
    {
        ui::Alert(T("No GBA card", "没有 GBA 卡"),
            T("Put the Supercard in the GBA slot", "GBA 槽要插 Supercard"), ui::AlertKind::Warning);
        return false;
    }
    UnmountGba(); // the flash and the SD card share the bus
    return true;
}

void GbaSlotProcess::CheckFirmware(GbaBrowser& browser)
{
    if (!FlashReady())
        return;
    ui::Busy(T("Reading the flash", "正在读闪存"));
    GbaFlashInfo flash = gbaFlash_identify();
    browser.SetOperation(T("Checking the firmware", "正在校验固件"), false);
    GbaFwFlashCheck check = gbaFw_checkFlash(&browser);

    char line1[96], line2[160], version[48];
    if (flash.ok)
    {
        mini_snprintf(line1, sizeof(line1), T("Flash %08lx, %lu MiB, %lu KiB sectors", "闪存 %08lx，%lu MiB，扇区 %lu KiB"),
            flash.deviceId, flash.size >> 20, flash.blockSize >> 10);
        mini_snprintf(_flashText, sizeof(_flashText), "%08lx · %lu MiB", flash.deviceId, flash.size >> 20);
    }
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
    bool good = flash.ok && check.mainOk && check.boot.rescueVersion;
    ui::Alert(T("Firmware in the GBA card", "GBA 卡里的固件"), detail,
        good ? ui::AlertKind::Done : ui::AlertKind::Warning);
}

void GbaSlotProcess::BackupFlash(GbaBrowser& browser)
{
    if (!FlashReady())
        return;
    char path[FILE_PATH_MAX];
    browser.SetOperation(T("Copying the flash", "正在备份闪存"), true);
    FileResult result = gbaFlash_backup(GBA_FW_MAX_SIZE, path, sizeof(path), &browser);
    if (result == FileResult::Ok)
        ui::Alert(T("Flash copied", "闪存已备份"), path, ui::AlertKind::Done);
    else if (result != FileResult::Cancelled)
        ui::Alert(T("Copy failed", "备份失败"), GbaBrowser::ResultText(result), ui::AlertKind::Error);
    else
        ui::EndPanel();
}

int GbaSlotProcess::FindFirmwareFiles(char (*paths)[FILE_PATH_MAX], int max)
{
    static FILINFO info;
    static const char* const kDirs[3] = { "fat:/", GBA_FW_DS_DIR, "gba:/" };
    int count = 0;
    bool gba = MountGba();
    for (int d = 0; d < 3 && count < max; d++)
    {
        if (d == 2 && !gba)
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
            mini_snprintf(paths[count++], FILE_PATH_MAX, "%s%s%s", kDirs[d], sep, info.fname);
        }
        f_closedir(&dir);
    }
    return count;
}

// Opens a .fw and checks it: NULL with the reason in error when it won't do. A file on the DS card
// is read as it is needed (the whole 2 MiB image often won't fit the DS's memory); one on the GBA
// card, which is unmounted before the write, has to be held in RAM.
static GbaFwSource* loadFirmware(const char* path, u32& size, const char*& error, bool zh)
{
    #define TT(en, zhs) (zh ? zhs : en)
    FILINFO info;
    if (f_stat(path, &info) != FR_OK)
    {
        error = TT("Can't open the file", "打不开文件");
        return nullptr;
    }
    size = info.fsize;
    if (size < 512 || size > GBA_FW_MAX_SIZE)
    {
        error = TT("The file's size is wrong for a firmware", "文件大小不对，不像固件");
        return nullptr;
    }
    GbaFwSource* image = strncmp(path, "gba:", 4) == 0 ? gbaFw_readFile(path) : gbaFw_openFile(path);
    if (!image)
    {
        error = strncmp(path, "gba:", 4) == 0
            ? TT("Not enough memory to hold it: copy it to the DS card", "内存不够放下它：请复制到 DS 卡上再选")
            : TT("Can't read the file", "读文件出错");
        return nullptr;
    }
    u8 header[512], mainHeader[512];
    bool readOk = image->Read(0, header, 512);
    bool haveMain = size > GBA_FW_RESCUE_OFFSET + 512 && image->Read(GBA_FW_RESCUE_OFFSET, mainHeader, 512);
    if (!readOk)
    {
        delete image;
        error = TT("Can't read the file", "读文件出错");
        return nullptr;
    }
    GbaFwHeader boot = gbaFw_parseHeader(header);
    error = nullptr;
    if (!boot.superFw || boot.size != size)
        error = TT("Not a SuperFW firmware", "不是 SuperFW 固件");
    else if (strcmp(boot.variant, "Chis") != 0)
        error = TT("Not for the SuperChis", "不是 SuperChis 版的固件");
    else if (!gbaFw_checksumOkSource(*image, 0, size))
        error = TT("The file is damaged (checksum)", "文件损坏（校验不对）");
    else if (!boot.rescueVersion || !haveMain)
        error = TT("No rescue loader in it (needs Longge SC v0.59 or later)", "没有救砖程序（要 Longge SC v0.59 以后的版本）");
    else
    {
        GbaFwHeader main = gbaFw_parseHeader(mainHeader);
        if (!main.superFw || !main.longgeVersion || main.size < 512
            || GBA_FW_RESCUE_OFFSET + main.size > size
            || !gbaFw_checksumOkSource(*image, GBA_FW_RESCUE_OFFSET, main.size))
            error = TT("Its main firmware is damaged", "里面的主固件损坏");
    }
    if (error)
    {
        delete image;
        return nullptr;
    }
    return image;
    #undef TT
}

void GbaSlotProcess::UpdateFirmware(GbaBrowser& browser)
{
    if (_dsiMode)
        return;
    static char paths[7][FILE_PATH_MAX];
    ui::Busy(T("Looking for .fw files", "正在找 .fw 文件"));
    int count = FindFirmwareFiles(paths, 7);
    ui::EndPanel();
    if (!count)
    {
        UnmountGba();
        ui::Alert(T("No .fw file", "没找到 .fw 文件"),
            T("Put it in the DS card root or /_pico/longge, or in the GBA card's SD root",
              "放到 DS 卡的根目录或 /_pico/longge，或者 GBA 卡 SD 卡的根目录"), ui::AlertKind::Warning);
        return;
    }
    ui::SheetItem options[7];
    static char labels[7][80];
    for (int i = 0; i < count; i++)
    {
        mini_snprintf(labels[i], sizeof(labels[i]), "%s %s",
            strncmp(paths[i], "gba:", 4) == 0 ? T("GBA:", "GBA 卡：") : T("DS:", "DS 卡："), path_name(paths[i]));
        options[i] = { labels[i], UiIcon::Chip, false, false };
    }
    int choice = ui::Choose(T("Which firmware?", "用哪个固件？"), options, count);
    if (choice < 0)
    {
        UnmountGba();
        return;
    }

    ui::Busy(T("Reading the file", "正在读文件"), path_name(paths[choice]));
    u32 size = 0;
    const char* error = nullptr;
    GbaFwSource* image = loadFirmware(paths[choice], size, error, _zh);
    UnmountGba();
    if (!image)
    {
        ui::Alert(T("Can't use this file", "这个文件不能用"), error, ui::AlertKind::Error);
        return;
    }
    u8 newMainHeader[512];
    image->Read(GBA_FW_RESCUE_OFFSET, newMainHeader, 512);
    GbaFwHeader newMain = gbaFw_parseHeader(newMainHeader);

    // the card: a rescue loader that stays, and sectors that fit
    if (!FlashReady())
    {
        delete image;
        return;
    }
    ui::Busy(T("Reading the flash", "正在读闪存"));
    GbaFlashInfo flash = gbaFlash_identify();
    browser.SetOperation(T("Checking the firmware", "正在校验固件"), false);
    GbaFwFlashCheck check = gbaFw_checkFlash(&browser);
    ui::EndPanel();
    const char* refuse = nullptr;
    if (!flash.ok || flash.regions != 1 || !flash.blockSize || (GBA_FW_RESCUE_OFFSET % flash.blockSize) != 0
        || flash.size < GBA_FW_RESCUE_OFFSET + newMain.size)
        refuse = T("This flash isn't one I know how to write", "这块闪存的规格我没把握写");
    else if (!check.boot.superFw || !check.boot.rescueVersion)
        refuse = T("No rescue loader in the card: update it once from the card itself (v0.59 or later)",
                   "卡里还没有救砖程序：先在卡上自己升级一次（v0.59 以后）");
    if (refuse)
    {
        delete image;
        ui::Alert(T("Not updating", "不升级"), refuse, ui::AlertKind::Warning);
        return;
    }

    char now[48], next[48], question[160], detail[160];
    formatVersion(now, sizeof(now), check.main, _zh);
    formatVersion(next, sizeof(next), newMain, _zh);
    // the title is one line and gets cut: it only asks, the versions go in the lines below it (they wrap)
    mini_snprintf(question, sizeof(question), "%s", T("Update the firmware?", "升级固件？"));
    mini_snprintf(detail, sizeof(detail), T("From %s to %s. Rescue loader %u stays; flash copied first",
        "从 %s 升级到 %s。救砖程序 %u 不动，先备份闪存"), now, next, check.boot.rescueVersion);
    if (!ui::Confirm(question, detail, T("Update", "升级"), T("Cancel", "取消"))
        || !ui::Confirm(T("Sure? Keep the power on", "真的升级？中途别断电"),
            path_name(paths[choice]), T("Yes, update", "确定升级"), T("Cancel", "取消"), true))
    {
        delete image;
        return;
    }

    char backup[FILE_PATH_MAX];
    browser.SetOperation(T("Copying the flash", "正在备份闪存"), false);
    FileResult copied = gbaFlash_backup(GBA_FW_MAX_SIZE, backup, sizeof(backup), &browser);
    if (copied != FileResult::Ok)
    {
        delete image;
        ui::Alert(T("Flash copy failed, not updating", "闪存备份失败，不升级"), GbaBrowser::ResultText(copied),
            ui::AlertKind::Error);
        return;
    }

    static const char* steps[2][3] = {
        { "Erasing", "Writing", "Checking" },
        { "擦除", "写入", "校验" } };
    browser.SetOperation(T("Updating the firmware", "正在升级固件"), false);
    GbaFwUpdateResult result = gbaFw_writeMain(*image, newMain.size, flash, &browser, steps[_zh ? 1 : 0]);
    delete image;
    if (result == GbaFwUpdateResult::Ok)
    {
        _cart = GbaCart::Detect();
        ui::Alert(T("Firmware updated", "固件升级好了"), next, ui::AlertKind::Done);
        return;
    }
    const char* what = result == GbaFwUpdateResult::EraseError ? T("Erase failed", "擦除失败")
        : result == GbaFwUpdateResult::WriteError ? T("Write failed", "写入失败") : T("Check failed", "校验不对");
    mini_snprintf(detail, sizeof(detail),
        T("%s. The rescue loader is untouched: hold L while turning the GBA card on, with longge-rescue.fw in its SD root.",
          "%s。救砖程序没动：把 longge-rescue.fw 放到 GBA 卡 SD 根目录，按住 L 开机。"), what);
    ui::Alert(T("Update failed", "升级失败"), detail, ui::AlertKind::Error);
}

void GbaSlotProcess::Launch()
{
    if (_dsiMode)
    {
        ui::Play(ui::Sfx::Error);
        ui::Alert(T("No GBA mode", "不能切到 GBA 模式"), T("Not in DSi mode", "DSi 模式下不行"), ui::AlertKind::Warning);
        return;
    }
    _cart = GbaCart::Detect();
    if (!_cart.present)
    {
        ui::Play(ui::Sfx::Error);
        ui::Alert(T("No GBA cart", "没有 GBA 卡带"), T("Insert one and try again", "插好卡带再试"), ui::AlertKind::Warning);
        _redrawTop = true;
        return;
    }

    if (!strncmp(_game, "nor:", 4) && _cart.longgeVersion < LONGGE_NOR_LAUNCH_VERSION)
    {
        ui::Play(ui::Sfx::Error);
        ui::Alert(T("Firmware too old", "固件版本太旧"),
            T("Starting a NOR game from here needs Longge SC v0.67", "从这里启动 NOR 游戏需要 Longge SC v0.67"),
            ui::AlertKind::Warning);
        return;
    }

    if (!strncmp(_game, "gba:", 4) && _cart.longgeVersion < LONGGE_LAUNCH_VERSION)
    {
        ui::Play(ui::Sfx::Error);
        ui::Alert(T("Firmware too old", "固件版本太旧"),
            T("Opening a file from here needs Longge SC v0.65", "从这里直接打开文件需要 Longge SC v0.65"),
            ui::AlertKind::Warning);
        return;
    }

    _changed = true; // keep what was used, also the defaults
    SaveSettings();

    // the picked game's save to the DS card first, while the SD card is still ours
    bool isGame = false;
    if (!strncmp(_game, "gba:", 4))
    {
        const char* ext = strrchr(_game, '.');
        isGame = ext && (!strcasecmp(ext, ".gba") || !strcasecmp(ext, ".gb") || !strcasecmp(ext, ".gbc"));
    }
    if (_cart.superFw && isGame && _saveBackup)
    {
        ui::Busy(T("Backing up the save", "正在备份存档"), path_name(_game));
        bool ok = MountGba();
        GbaSaveBackupResult backup = {};
        if (ok)
            backup = gbaSaves_backup(_game);
        ui::EndPanel();
        if (!ok || backup.error)
        {
            UnmountGba();
            if (!ui::Confirm(T("Save backup failed", "存档备份出错"), T("Start the GBA anyway?", "还要照样启动吗？"),
                T("Start", "照样启动"), T("Cancel", "取消")))
                return;
        }
    }
    ui::Play(ui::Sfx::Launch);
    // the SD card goes back to the firmware: the card ends in flash mode
    UnmountGba();
    // (the cart's header again: the SD card mode may have left the bus busy)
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
    ui::HideCursor();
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
            copyUtf8(bottomLeft, sizeof(bottomLeft), _zh ? "时间没传到卡上" : "clock not passed on");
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

void GbaSlotProcess::RescueFirmware(GbaBrowser& browser)
{
    if (_dsiMode)
        return;
    // no power cut in the middle: a low battery may stop the console mid-write
    if (gbaIpc_getBatteryLow() == 1)
    {
        ui::Alert(T("Battery low", "电量低"), T("Charge the console first: a cut write leaves the card as it is",
            "先给主机充电：写到一半断电，卡还是坏的"), ui::AlertKind::Warning);
        return;
    }

    // the flash chip itself, by its own ID and CFI: no header needed
    UnmountGba();
    ui::Busy(T("Looking at the flash", "正在识别闪存"));
    GbaFlashInfo flash = gbaFlash_identify();
    ui::EndPanel();
    if (!flash.ok || flash.regions != 1 || !flash.blockSize || flash.size < GBA_FW_MAX_SIZE
        || (GBA_FW_MAX_SIZE % flash.blockSize) != 0)
    {
        ui::Alert(T("No flash found", "认不到闪存芯片"),
            T("The card doesn't answer: try its contacts, without its SD card. If it still fails, it's the hardware.",
              "卡没有应答：擦擦金手指、拔掉 SD 卡再试。还不行就是硬件问题，写不了。"), ui::AlertKind::Error);
        return;
    }

    static char paths[7][FILE_PATH_MAX];
    ui::Busy(T("Looking for .fw files", "正在找 .fw 文件"));
    int count = FindFirmwareFiles(paths, 7);
    ui::EndPanel();
    if (!count)
    {
        UnmountGba();
        ui::Alert(T("No .fw file", "没找到 .fw 文件"),
            T("Put it in the DS card root or /_pico/longge", "放到 DS 卡的根目录或 /_pico/longge"), ui::AlertKind::Warning);
        return;
    }
    ui::SheetItem options[7];
    static char labels[7][80];
    for (int i = 0; i < count; i++)
    {
        mini_snprintf(labels[i], sizeof(labels[i]), "%s %s",
            strncmp(paths[i], "gba:", 4) == 0 ? T("GBA:", "GBA 卡：") : T("DS:", "DS 卡："), path_name(paths[i]));
        options[i] = { labels[i], UiIcon::Chip, false, false };
    }
    int choice = ui::Choose(T("Which firmware?", "用哪个固件？"), options, count);
    if (choice < 0)
    {
        UnmountGba();
        return;
    }

    ui::Busy(T("Reading the file", "正在读文件"), path_name(paths[choice]));
    u32 size = 0;
    const char* error = nullptr;
    GbaFwSource* image = loadFirmware(paths[choice], size, error, _zh);
    UnmountGba();
    ui::EndPanel();
    if (!image)
    {
        ui::Alert(T("Can't use this file", "这个文件不能用"), error, ui::AlertKind::Error);
        return;
    }

    char detail[160];
    mini_snprintf(detail, sizeof(detail), T("Flash %08lx, %lu MiB: the first %lu KiB are rewritten", "闪存 %08lx，%lu MiB：重写开头 %lu KiB"),
        (unsigned long)flash.deviceId, (unsigned long)(flash.size >> 20), (unsigned long)((size + 1023) >> 10));
    if (!ui::Confirm(T("Write the whole firmware?", "强制写入完整固件？"), detail, T("Write", "写入"), T("Cancel", "取消"))
        || !ui::Confirm(T("Sure? Don't turn off or pull the card", "真的写？中途别关机、别拔卡"),
            path_name(paths[choice]), T("Yes, write", "确定写入"), T("Cancel", "取消"), true))
    {
        delete image;
        return;
    }

    static const char* steps[2][3] = {
        { "Erasing", "Writing", "Checking" },
        { "擦除", "写入", "校验" } };
    browser.SetOperation(T("Writing the firmware", "正在写入固件"), false);
    GbaFwUpdateResult result = gbaFw_writeFull(*image, size, flash, &browser, steps[_zh ? 1 : 0]);
    delete image;
    if (result == GbaFwUpdateResult::Ok)
    {
        _cart = GbaCart::Detect();
        ui::Alert(T("Firmware written", "固件写好了"),
            T("Turn the GBA card on to check it", "插到 GBA 上开机试试"), ui::AlertKind::Done);
        return;
    }
    const char* what = result == GbaFwUpdateResult::EraseError ? T("Erase failed", "擦除失败")
        : result == GbaFwUpdateResult::WriteError ? T("Write failed", "写入失败") : T("Check failed", "校验不对");
    ui::Alert(T("Not written", "没写好"), what, ui::AlertKind::Error);
}
