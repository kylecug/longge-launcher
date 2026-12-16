#include "common.h"
#include <string.h>
#include "core/mini-printf.h"
#include "GbaPages.h"

using namespace ui;

namespace pages
{

// ---------------------------------------------------------------------------
// Home

#define HERO_X  8
#define HERO_Y  26
#define HERO_W  240
#define HERO_H  64
#define TILE_Y  98
#define TILE_W  57
#define TILE_H  50
#define TILE_STEP 61

void HomeFocusRect(int focus, int& x, int& y, int& w, int& h)
{
    if (focus == HOME_PLAY)
    {
        x = HERO_X; y = HERO_Y; w = HERO_W; h = HERO_H;
        return;
    }
    x = 8 + (focus - 1) * TILE_STEP;
    y = TILE_Y;
    w = TILE_W;
    h = TILE_H;
}

int HomeHit(int px, int py)
{
    for (int i = 0; i < HOME_COUNT; i++)
    {
        int x, y, w, h;
        HomeFocusRect(i, x, y, w, h);
        if (HitTest(px, py, x, y, w, h))
            return i;
    }
    return -1;
}

int HomeHints(const HomeModel& m, Hint* hints)
{
    int n = 0;
    hints[n++] = { "B", m.powerOff ? T("Power off", "关机") : T("Back", "返回"), HINT_BACK, false, false };
    if (m.game && m.focus == HOME_PLAY)
        hints[n++] = { "X", T("Menu instead", "改回菜单"), HINT_MENU, false, false };
    else if (m.focus != HOME_PLAY)
        hints[n++] = { "A", T("Open", "打开"), HINT_OPEN, false, true };
    hints[n++] = { "START", T("Start GBA", "启动 GBA"), HINT_LAUNCH, m.canLaunch, true };
    return n;
}

void DrawHome(UiCanvas& c, const HomeModel& m)
{
    const Theme& t = gTheme;
    Background(c);
    StatusBar(c, UiIcon::Home, "Longge DS");

    // the game that starts
    Card(c, HERO_X, HERO_Y, HERO_W, HERO_H, 10, t.surface, true);
    c.RoundRect(HERO_X + 10, HERO_Y + 10, 44, 44, 9, uiBlend(t.surface, t.accent, 7));
    Icon(c, m.game ? UiIcon::Game : UiIcon::List, 24, HERO_X + 20, HERO_Y + 20, t.accent);
    Text(c, Font::Body, HERO_X + 64, HERO_Y + 6, T("Starts with", "启动后进入"), t.text3, 140);
    Text(c, Font::Title, HERO_X + 64, HERO_Y + 22, m.game ? m.game : T("Firmware menu", "固件菜单"),
        t.text, 132);
    Text(c, Font::Body, HERO_X + 64, HERO_Y + 42, m.note ? m.note : m.cart,
        (m.note ? m.noteWarn : m.cartWarn) ? t.warn : t.text2, 132);
    // the play button
    int cx = HERO_X + HERO_W - 30, cy = HERO_Y + HERO_H / 2;
    bool pressed = In().touching && HitTest(In().x, In().y, HERO_X, HERO_Y, HERO_W, HERO_H);
    u16 play = m.canLaunch ? (pressed ? uiBlend(t.accent, 0x8000, 8) : t.accent) : t.line;
    c.Circle(cx, cy, 17, play);
    Icon(c, UiIcon::Play, 16, cx - 7, cy - 8, m.canLaunch ? t.onAccent : t.text3);

    // the four tiles
    static const UiIcon icons[4] = { UiIcon::Game, UiIcon::Folder, UiIcon::Sliders, UiIcon::Gear };
    const char* labels[4] = { T("Games", "选游戏"), T("Files", "文件"), T("Settings", "设置"), T("Tools", "工具") };
    for (int i = 0; i < 4; i++)
    {
        int x, y, w, h;
        HomeFocusRect(i + 1, x, y, w, h);
        bool disabled = i == 0 && !m.gbaCard;
        bool down = In().touching && HitTest(In().x, In().y, x, y, w, h);
        Card(c, x, y, w, h, 9, down ? t.surfaceHi : t.surface);
        Icon(c, icons[i], 24, x + (w - 24) / 2, y + 7, disabled ? t.text3 : t.accent);
        Text(c, Font::Body, x + w / 2, y + 32, labels[i], disabled ? t.text3 : t.text, w - 4, Align::Center);
    }
    if (m.quick)
        Text(c, Font::Body, 128, 152, m.quick, t.text3, 240, Align::Center);
    DrawHomeHints(c, m);
}

void DrawHomeHints(UiCanvas& c, const HomeModel& m)
{
    Hint hints[4];
    int n = HomeHints(m, hints);
    HintBar(c, hints, n);
}

int HomeCursorRadius(int focus)
{
    return focus == HOME_PLAY ? 10 : 9;
}

static void infoRow(UiCanvas& c, int x, int y, int labelW, const char* label, const char* value, u16 color, int valueW)
{
    Text(c, Font::Body, x, y, label, gTheme.text3, labelW);
    Text(c, Font::Body, x + labelW, y, value, color, valueW);
}

static void drawHomeTopClock(UiCanvas& c, const HomeTopModel& m);
static void drawHomeTopInfo(UiCanvas& c, const HomeTopModel& m);
static void drawHomeTopFocus(UiCanvas& c, const HomeTopModel& m);

void HomeTopBand(int parts, int& y, int& h)
{
    int y0 = parts & TOP_CLOCK ? 0 : parts & TOP_INFO ? 82 : 134;
    int y1 = parts & TOP_FOCUS ? 192 : parts & TOP_INFO ? 134 : 82;
    y = y0;
    h = y1 - y0;
}

void DrawHomeTop(UiCanvas& c, const HomeTopModel& m, int parts)
{
    int by, bh;
    HomeTopBand(parts, by, bh);
    Background(c, by, bh);
    if (parts & TOP_CLOCK)
        drawHomeTopClock(c, m);
    if (parts & TOP_INFO)
        drawHomeTopInfo(c, m);
    if (parts & TOP_FOCUS)
        drawHomeTopFocus(c, m);
}

static void drawHomeTopClock(UiCanvas& c, const HomeTopModel& m)
{
    const Theme& t = gTheme;
    char clock[8];
    ClockText(clock, sizeof(clock));
    Digits(c, clock, 128, 10, t.text, false, Align::Center);
    Text(c, Font::Title, 128, 49, m.date, t.text2, 240, Align::Center);
    if (m.birthdayToday)
    {
        char wish[64];
        if (m.name && *m.name)
            mini_snprintf(wish, sizeof(wish), T("Happy birthday, %s!", "生日快乐，%s！"), m.name);
        else
            mini_snprintf(wish, sizeof(wish), "%s", T("Happy birthday!", "生日快乐！"));
        Text(c, Font::Body, 128, 66, wish, t.accent, 240, Align::Center);
    }
}

static void drawHomeTopInfo(UiCanvas& c, const HomeTopModel& m)
{
    const Theme& t = gTheme;
    // the console and the cart
    Card(c, 8, 84, 240, 46, 8);
    int lw = Chinese() ? 34 : 48;
    infoRow(c, 18, 89, lw, T("Name", "名字"), m.name && *m.name ? m.name : "-", t.text, 76);
    infoRow(c, 132, 89, lw, T("Console", "主机"), m.model, t.text, 112 - lw);
    infoRow(c, 18, 108, lw, T("Cart", "卡带"), m.cart, m.cartWarn ? t.warn : t.text, 220 - lw);
}

static void drawHomeTopFocus(UiCanvas& c, const HomeTopModel& m)
{
    const Theme& t = gTheme;
    // what the focused item does
    const char* title = "";
    const char* help = "";
    switch (m.focus)
    {
        case HOME_PLAY:
            title = T("Start GBA", "启动 GBA");
            help = T("A or START switches the DS to GBA mode. Turn it off to come back.",
                "按 A 或 START 切到 GBA 模式。想回来就关机重开。");
            break;
        case HOME_GAMES:
            title = T("Games", "选游戏");
            help = m.gbaCard ? T("Pick the game the cart opens; covers and screenshots show up here.",
                "选好游戏，卡带启动就直接进它。封面和截图会显示在这里。")
                : T("Needs a Supercard with an SD card in the GBA slot.", "要在 GBA 槽插着带 SD 卡的 Supercard。");
            break;
        case HOME_FILES:
            title = T("Files", "文件");
            help = T("Copy, delete and rename files on the DS card and the GBA card.",
                "在 DS 卡和 GBA 卡之间复制、删除、改名。");
            break;
        case HOME_SETTINGS:
            title = T("Settings", "设置");
            help = T("Screen, brightness, border, save backup and sounds.", "GBA 画面、亮度、边框、存档备份和按键音。");
            break;
        case HOME_TOOLS:
            title = T("Tools", "工具");
            help = T("USB drive, and the GBA card's firmware: check, back up, update.",
                "USB 模式，还有 GBA 卡的固件：检查、备份、升级。");
            break;
    }
    Text(c, Font::Body, 12, 140, title, t.accent, 232);
    char lines[2][128];
    int n = Wrap(Font::Body, help, lines, 2, 232);
    for (int i = 0; i < n; i++)
        Text(c, Font::Body, 12, 157 + i * 15, lines[i], t.text2, 232);
    (void)m.screen;
    (void)m.brightness;
    (void)m.border;
    (void)m.version;
}

// ---------------------------------------------------------------------------
// Settings

#define SET_X 8
#define SET_W 240
#define SET_H 21

void SettingRect(int row, int& x, int& y, int& w, int& h)
{
    x = SET_X;
    w = SET_W;
    h = SET_H;
    y = 24 + row * 23 + (row >= SET_SAVE_BACKUP ? 6 : 0);
}

int SettingHit(int px, int py)
{
    for (int i = 0; i < SET_COUNT; i++)
    {
        int x, y, w, h;
        SettingRect(i, x, y, w, h);
        if (HitTest(px, py, x, y - 1, w, h + 2))
            return i;
    }
    return -1;
}

static void segGeometry(int row, int& x, int& w, int& count)
{
    if (row == SET_SCREEN)
    {
        w = 96;
        count = 2;
    }
    else
    {
        w = 112;
        count = 4;
    }
    x = SET_X + SET_W - 4 - w;
}

int SettingSegX(int row, int value)
{
    int x, w, count;
    segGeometry(row, x, w, count);
    return x + 2 + value * ((w - 4) / count);
}

int SettingSegHit(int row, int px, int py)
{
    int x, w, count, rx, ry, rw, rh;
    segGeometry(row, x, w, count);
    SettingRect(row, rx, ry, rw, rh);
    if (!HitTest(px, py, x, ry, w, rh))
        return -1;
    int i = (px - x - 2) / ((w - 4) / count);
    return i < 0 ? 0 : i >= count ? count - 1 : i;
}

static const char* settingLabel(int row)
{
    switch (row)
    {
        case SET_SCREEN: return T("GBA screen", "GBA 画面");
        case SET_BRIGHTNESS: return T("Brightness", "亮度");
        case SET_BORDER: return T("Border", "边框");
        case SET_BORDER_INFO: return T("Info on the border", "边框上的信息");
        case SET_SAVE_BACKUP: return T("Back up the save first", "启动前备份存档");
        case SET_SOUNDS: return T("Key sounds", "按键音");
    }
    return "";
}

void SettingBand(int row, int& y, int& h)
{
    int x, w;
    SettingRect(row, x, y, w, h);
    y -= 1;
    h += 2;
}

static void drawSettingRow(UiCanvas& c, const SettingsModel& m, int row)
{
    const Theme& t = gTheme;
    int x, y, w, h;
    SettingRect(row, x, y, w, h);
    bool disabled = (row == SET_BORDER_INFO && !m.border);
    Card(c, x, y, w, h, 6);
    Text(c, Font::Body, x + 10, y + 3, settingLabel(row), disabled ? t.text3 : t.text, 120);
    switch (row)
    {
        case SET_SCREEN:
        {
            const char* labels[2] = { T("Top", "上屏"), T("Bottom", "下屏") };
            int sx, sw, count;
            segGeometry(row, sx, sw, count);
            Segmented(c, sx, y + 2, sw, h - 4, labels, 2, m.bottom ? 1 : 0, m.seg16[0]);
            break;
        }
        case SET_BRIGHTNESS:
        {
            if (!m.hasLevels)
            {
                Text(c, Font::Body, x + w - 10, y + 3, T("on/off only", "只能开关"), t.text3, 110, Align::Right);
                break;
            }
            const char* labels[4] = { "1", "2", "3", "4" };
            int sx, sw, count;
            segGeometry(row, sx, sw, count);
            Segmented(c, sx, y + 2, sw, h - 4, labels, 4, m.level, m.seg16[1]);
            break;
        }
        default:
            Toggle(c, x + w - 8 - TOGGLE_W, y + (h - TOGGLE_H) / 2, m.toggle16[row], !disabled);
            break;
    }
}

void DrawSettings(UiCanvas& c, const SettingsModel& m, int only)
{
    if (only >= 0)
    {
        int y, h;
        SettingBand(only, y, h);
        Background(c, y, h);
        drawSettingRow(c, m, only);
        return;
    }
    Background(c);
    StatusBar(c, UiIcon::Sliders, T("Settings", "设置"));
    for (int row = 0; row < SET_COUNT; row++)
        drawSettingRow(c, m, row);
    Hint hints[] = {
        { "B", T("Back", "返回"), 1, false, false },
        { "A", T("Change", "切换"), 2, false, true } };
    HintBar(c, hints, 2);
}

void SettingsCursor(const SettingsModel& m)
{
    int x, y, w, h;
    SettingRect(m.focus, x, y, w, h);
    SetCursor(x, Px(m.hy16), w, h, 6);
}

static void drawScreens(UiCanvas& c, const SettingsModel& m, int x, int y)
{
    // the console, two screens; the GBA picture on the chosen one
    const Theme& t = gTheme;
    const int sw = 64, sh = 48;
    c.RoundRect(x - 8, y - 6, sw + 16, sh * 2 + 18, 8, t.surface);
    for (int s = 0; s < 2; s++)
    {
        int sy = y + s * (sh + 6);
        bool gba = (s == 1) == m.bottom;
        c.Fill(x, sy, sw, sh, UiRgb(1, 1, 2));
        if (!gba)
        {
            c.Fill(x + 6, sy + 8, sw - 12, 3, t.line);
            c.Fill(x + 6, sy + 15, sw - 22, 3, t.line);
            continue;
        }
        if (m.border)
        {
            c.Fill(x, sy, sw, sh, uiBlend(UiRgb(2, 2, 4), t.accent, 6));
            if (m.borderInfo)
            {
                c.Fill(x + 2, sy + 1, 16, 2, t.text3);
                c.Fill(x + sw - 14, sy + 1, 12, 2, t.text3);
                c.Fill(x + 2, sy + sh - 3, 20, 2, t.text3);
            }
        }
        // 240x160 of 256x192, in proportion
        int gw = 56, gh = 37;
        int gx = x + (sw - gw) / 2, gy = sy + (sh - gh) / 2;
        int light = m.hasLevels ? 14 + m.level * 6 : 32;
        c.Fill(gx, gy, gw, gh, uiBlend(UiRgb(1, 1, 2), t.accent, light));
        Text(c, Font::Small, gx + gw / 2, gy + gh / 2 - 5, "GBA", t.onAccent, gw, Align::Center);
    }
}

void DrawSettingsTop(UiCanvas& c, const SettingsModel& m)
{
    const Theme& t = gTheme;
    Background(c);
    const char* help = "";
    switch (m.focus)
    {
        case SET_SCREEN:
            help = T("Which screen shows the GBA game. On a DS without a top screen, keep the bottom one.",
                "GBA 游戏显示在哪块屏。上屏坏了的 DS 就选下屏。");
            break;
        case SET_BRIGHTNESS:
            help = m.hasLevels ? T("The backlight in GBA mode. It changes right away, so you can judge it now.",
                "GBA 模式下的背光。一调就生效，现在就能看效果。")
                : T("The original DS can only turn its backlight on or off.", "初代 DS 的背光只能开关，调不了亮度。");
            break;
        case SET_BORDER:
            help = T("A frame around the GBA picture, which is a little smaller than the screen.",
                "GBA 画面比屏幕小一圈，四周画上边框。");
            break;
        case SET_BORDER_INFO:
            help = T("The date, weekday, name and battery on the border. No time: nothing can update it in GBA mode.",
                "在边框上显示日期、星期、名字和电量。不显示时间：GBA 模式下边框不会刷新，时间会停住。");
            break;
        case SET_SAVE_BACKUP:
            help = T("Before a game starts, its save is copied to /_pico/longge/saves on the DS card.",
                "启动游戏前，先把它的存档复制一份到 DS 卡的 /_pico/longge/saves。");
            break;
        case SET_SOUNDS:
            help = T("The sounds of the keys and the pen in these menus.", "这些菜单里按键和点屏的声音。");
            break;
    }
    Text(c, Font::Title, 12, 12, settingLabel(m.focus), t.text, 232);
    char lines[3][128];
    int n = Wrap(Font::Body, help, lines, 3, 232);
    for (int i = 0; i < n; i++)
        Text(c, Font::Body, 12, 34 + i * 15, lines[i], t.text2, 232);
    drawScreens(c, m, 96, 82);
}

// ---------------------------------------------------------------------------
// Tools

void ToolsList(UiList& list)
{
    list.SetView(8, 24, 240, 144, 36);
}

void DrawTools(UiCanvas& c, const UiList& list, const ToolItem* items, int count, bool listOnly)
{
    const Theme& t = gTheme;
    if (listOnly)
        Background(c, list.Y(), list.H());
    else
    {
        Background(c);
        StatusBar(c, UiIcon::Gear, T("Tools", "工具"));
    }
    c.SetClip(0, list.Y(), 256, list.H());
    for (int i = 0; i < count; i++)
    {
        int y = list.RowY(i);
        if (y + 33 <= list.Y() || y >= list.Y() + list.H())
            continue;
        const ToolItem& item = items[i];
        Card(c, 8, y, 240, 33, 8);
        c.RoundRect(16, y + 5, 24, 24, 6, uiBlend(t.surface, item.danger ? t.warn : t.accent, 6));
        Icon(c, item.icon, 16, 20, y + 9, item.disabled ? t.text3 : item.danger ? t.warn : t.accent);
        Text(c, Font::Body, 50, y + 3, item.title, item.disabled ? t.text3 : t.text, 180);
        Text(c, Font::Body, 50, y + 17, item.detail, t.text3, 186);
        Icon(c, UiIcon::Next, 12, 230, y + 11, t.text3);
    }
    c.ResetClip();
    if (listOnly)
        return;
    Hint hints[] = {
        { "B", T("Back", "返回"), 1, false, false },
        { "A", T("Open", "打开"), 2, false, true } };
    HintBar(c, hints, 2);
}

void ToolsCursor(const UiList& list)
{
    SetCursor(8, list.CursorY(), 240, 33, 8, list.Y(), list.H());
}

void DrawToolsTop(UiCanvas& c, const ToolItem& item, const char* firmware, const char* flash)
{
    const Theme& t = gTheme;
    Background(c);
    c.RoundRect(12, 12, 32, 32, 8, uiBlend(t.surface, item.danger ? t.warn : t.accent, 8));
    Icon(c, item.icon, 24, 16, 16, item.danger ? t.warn : t.accent);
    Text(c, Font::Title, 54, 19, item.title, t.text, 190);
    char lines[5][128];
    int n = Wrap(Font::Body, item.help, lines, 5, 232);
    for (int i = 0; i < n; i++)
        Text(c, Font::Body, 12, 56 + i * 15, lines[i], t.text2, 232);
    Card(c, 8, 140, 240, 44, 8);
    int lw = Chinese() ? 40 : 60;
    infoRow(c, 18, 146, lw, T("Firmware", "固件"), firmware ? firmware : "-", t.text, 220 - lw);
    infoRow(c, 18, 164, lw, T("Flash", "闪存"), flash ? flash : T("not read yet", "还没读"), t.text2, 220 - lw);
}

// ---------------------------------------------------------------------------
// Lists

void ListView(UiList& list)
{
    // whole rows only: a cut row at the edge looks broken
    list.SetView(4, 38, 248, (HINT_Y - 38) / 18 * 18, 18);
}

void DrawRows(UiCanvas& c, const ListModel& m)
{
    const Theme& t = gTheme;
    UiList& list = *m.list;
    Background(c, list.Y(), list.H());
    if (list.Count() == 0)
    {
        Icon(c, UiIcon::Folder, 24, 116, 70, t.text3);
        Text(c, Font::Body, 128, 100, m.empty, t.text2, 240, Align::Center);
        if (m.emptyHelp)
        {
            char lines[2][128];
            int n = Wrap(Font::Body, m.emptyHelp, lines, 2, 220);
            for (int i = 0; i < n; i++)
                Text(c, Font::Body, 128, 118 + i * 15, lines[i], t.text3, 240, Align::Center);
        }
        return;
    }
    c.SetClip(list.X(), list.Y(), list.W(), list.H());
    int rows = list.VisibleRows() + 2;
    for (int i = list.FirstRow(); i < list.Count() && i < list.FirstRow() + rows; i++)
    {
        int y = list.RowY(i);
        Row row = {};
        m.rows(m.ctx, i, row);
        int x = list.X() + 8;
        if (m.checkboxes)
        {
            if (row.marked)
            {
                c.RoundRect(x, y + 3, 12, 12, 3, t.accent);
                Icon(c, UiIcon::Check, 12, x, y + 3, t.onAccent);
            }
            else
                c.RoundRectStroke(x, y + 3, 12, 12, 3, t.text3, 20);
            x += 17;
        }
        u16 iconColor = row.icon == UiIcon::Folder ? t.warn : t.accent;
        Icon(c, row.icon, 12, x, y + 3, row.dim ? t.text3 : iconColor);
        x += 17;
        int right = list.X() + list.W() - 10;
        if (row.badge)
            right -= Badge(c, right, y + 4, row.badge, t.surface, t.text2, Align::Right) + 4;
        if (row.star)
        {
            Icon(c, UiIcon::Star, 12, right - 12, y + 3, t.warn);
            right -= 16;
        }
        Text(c, Font::Body, x, y + 2, row.name, row.dim ? t.text3 : t.text, right - x);
    }
    c.ResetClip();
    list.DrawScrollBar(c);
}

void ListCursor(const UiList& list)
{
    if (list.Count() == 0)
    {
        HideCursor();
        return;
    }
    SetCursor(list.X() + 2, list.CursorY(), list.W() - 8, list.RowH() - 1, 5, list.Y(), list.H());
}

int TabX(int count, int index)
{
    int w = count * 50;
    return 4 + 2 + index * ((w - 4) / count);
}

int TabHit(int count, int px, int py)
{
    int w = count * 50;
    if (!HitTest(px, py, 4, 0, w, STATUS_H))
        return -1;
    int i = (px - 6) / ((w - 4) / count);
    return i < 0 ? 0 : i >= count ? count - 1 : i;
}

void TabBar(UiCanvas& c, const char* const* tabs, int count, int selected, int pos16, const bool* disabled)
{
    StatusBar(c, UiIcon::Game, "");
    Segmented(c, 4, 2, count * 50, 16, tabs, count, selected, pos16, disabled);
}

void PathLine(UiCanvas& c, const char* path, const char* right, bool rightAccent)
{
    const Theme& t = gTheme;
    int rightW = 0;
    if (right && *right)
    {
        rightW = TextWidth(Font::Body, right) + 12;
        c.RoundRect(250 - rightW, 22, rightW, 14, 7, rightAccent ? t.accent : t.surface);
        Text(c, Font::Body, 250 - rightW / 2, 22, right, rightAccent ? t.onAccent : t.text2, rightW, Align::Center);
    }
    Icon(c, UiIcon::Folder, 12, 8, 23, t.text3);
    TextTail(c, Font::Body, 24, 22, path, t.text3, 222 - rightW - 6);
}

void DisplayPath(char* dst, int size, const char* path)
{
    const char* card = !strncmp(path, "gba:", 4) ? T("GBA card", "GBA 卡") : T("DS card", "DS 卡");
    const char* rest = strchr(path, ':') ? strchr(path, ':') + 1 : path;
    while (*rest == '/')
        rest++;
    int n = mini_snprintf(dst, size, "%s", card);
    while (*rest && n < size - 8)
    {
        n += mini_snprintf(dst + n, size - n, " › ");
        while (*rest && *rest != '/' && n < size - 1)
            dst[n++] = *rest++;
        dst[n] = 0;
        while (*rest == '/')
            rest++;
    }
}

// ---------------------------------------------------------------------------
// The top screen of the lists

void DrawGameTop(UiCanvas& c, const GameInfo& g)
{
    const Theme& t = gTheme;
    Background(c);
    Text(c, Font::Title, 10, 8, g.name, t.text, 236);
    // the cover, or a stand-in
    Card(c, 8, 30, 148, 148, 10, t.surface, true);
    if (g.cover)
        c.Blit(g.cover, g.coverW, g.coverH, 8 + (148 - g.coverW * 2) / 2, 30 + (148 - g.coverH * 2) / 2, 2, 1);
    else
    {
        Icon(c, UiIcon::Game, 24, 70, 82, t.text3);
        Text(c, Font::Title, 82, 112, g.system ? g.system : "", t.text3, 140, Align::Center);
    }
    int x = 166, w = 82, y = 32;
    if (g.missing)
    {
        char lines[3][128];
        int n = Wrap(Font::Body, T("Not on the card any more", "卡上已经没有这个文件"), lines, 3, w);
        for (int i = 0; i < n; i++)
            Text(c, Font::Body, x, y + i * 15, lines[i], t.warn, w);
        return;
    }
    auto field = [&] (const char* label, const char* value, u16 color)
    {
        if (!value || !*value)
            return;
        Text(c, Font::Body, x, y, label, t.text3, w);
        Text(c, Font::Body, x, y + 14, value, color, w);
        y += 30;
    };
    field(T("Title", "标题"), g.title, t.text);
    field(T("Code", "代码"), g.code, t.text);
    field(T("Size", "大小"), g.size, t.text);
    if (g.shots > 0)
    {
        char shots[32];
        mini_snprintf(shots, sizeof(shots), T("%d (Y)", "%d 张（Y 看）"), g.shots);
        field(T("Screenshots", "截图"), shots, t.text);
    }
    if (g.favorite)
    {
        Icon(c, UiIcon::Star, 12, x, y + 1, t.warn);
        Text(c, Font::Body, x + 16, y, T("Favourite", "已收藏"), t.warn, w - 16);
    }
}

void DrawShotTop(UiCanvas& c, const u16* image, int w, int h, int index, int count)
{
    const Theme& t = gTheme;
    Background(c);
    int x = (256 - w) / 2, y = (176 - h) / 2;
    c.Blit(image, w, h, x, y);
    char line[64];
    mini_snprintf(line, sizeof(line), T("Screenshot %d / %d  ·  Y: next", "截图 %d / %d  ·  Y 下一张"), index + 1, count);
    Text(c, Font::Body, 128, 176, line, t.text2, 250, Align::Center);
}

void DrawFolderTop(UiCanvas& c, const char* folder, int items, const char* help)
{
    const Theme& t = gTheme;
    Background(c);
    c.RoundRect(104, 40, 48, 48, 12, uiBlend(t.surface, t.warn, 6));
    Icon(c, UiIcon::Folder, 24, 116, 52, t.warn);
    Text(c, Font::Title, 128, 100, folder, t.text, 236, Align::Center);
    if (items >= 0)
    {
        char line[32];
        mini_snprintf(line, sizeof(line), T("%d items", "%d 项"), items);
        Text(c, Font::Body, 128, 120, line, t.text2, 236, Align::Center);
    }
    if (help)
    {
        char lines[2][128];
        int n = Wrap(Font::Body, help, lines, 2, 232);
        for (int i = 0; i < n; i++)
            Text(c, Font::Body, 128, 150 + i * 15, lines[i], t.text3, 236, Align::Center);
    }
}

static void keyHelp(UiCanvas& c, int x, int y, const char* key, const char* text)
{
    int w = KeyGlyph(c, key, x, y + 1, gTheme.text3, gTheme.bgBottom);
    Text(c, Font::Body, x + w + 5, y, text, gTheme.text2, 110);
}

void DrawFilesTop(UiCanvas& c, const FileInfo& f)
{
    const Theme& t = gTheme;
    Background(c);
    Card(c, 8, 8, 240, 70, 10, t.surface, true);
    if (f.name)
    {
        c.RoundRect(18, 18, 32, 32, 8, uiBlend(t.surface, f.dir ? t.warn : t.accent, 6));
        Icon(c, f.dir ? UiIcon::Folder : UiIcon::File, 24, 22, 22, f.dir ? t.warn : t.accent);
        char lines[2][128];
        int n = Wrap(Font::Body, f.name, lines, 2, 186);
        for (int i = 0; i < n; i++)
            Text(c, Font::Body, 58, 17 + i * 15, lines[i], t.text, 186);
        Text(c, Font::Body, 58, 56, f.dir ? T("Folder", "文件夹") : f.size, t.text3, 186);
    }
    else
        Text(c, Font::Body, 128, 36, T("Nothing here", "这里是空的"), t.text3, 220, Align::Center);

    Card(c, 8, 86, 240, 44, 10);
    Icon(c, UiIcon::Copy, 12, 18, 92, t.text3);
    char line[48];
    if (f.marked > 0)
        mini_snprintf(line, sizeof(line), T("%d marked, copies go to", "已选 %d 项，复制到"), f.marked);
    else
        mini_snprintf(line, sizeof(line), "%s", T("Copies go to", "复制到"));
    Text(c, Font::Body, 34, 90, line, t.text3, 206);
    if (f.target)
        TextTail(c, Font::Body, 18, 108, f.target, t.text, 222);
    else
        Text(c, Font::Body, 18, 108, T("(no card on the other side)", "（另一边没有卡）"), t.text3, 222);

    keyHelp(c, 12, 140, "SELECT", T("Mark", "选中"));
    keyHelp(c, 132, 140, "X", T("Copy across", "复制过去"));
    keyHelp(c, 12, 160, "Y", T("More", "更多操作"));
    keyHelp(c, 132, 160, "L", T("R  Other card", "R 换卡"));
    (void)f.card;
    (void)f.path;
}

// ---------------------------------------------------------------------------
// USB

void DrawUsb(UiCanvas& c, const UsbModel& m)
{
    const Theme& t = gTheme;
    Background(c);
    StatusBar(c, UiIcon::Usb, T("USB mode", "USB 模式"));
    Card(c, 8, 28, 240, 66, 10, t.surface, true);
    u16 state = m.mounted ? t.good : t.warn;
    c.Circle(36, 61, 18, uiBlend(t.surface, state, 8));
    Icon(c, UiIcon::Usb, 24, 24, 49, state);
    const char* title = !m.started ? T("Starting", "正在打开")
        : m.mounted ? T("Connected", "电脑已连上") : T("Plug in the cable", "插上 USB 线");
    const char* detail = !m.started ? "" : m.mounted
        ? T("The DS card is a USB drive. Eject it on the PC before unplugging.", "DS 卡现在是 U 盘。拔线前先在电脑里弹出。")
        : T("Use an A-to-C cable; C-to-C cables don't work.", "用 A 转 C 的线，C 转 C 的线不认。");
    Text(c, Font::Title, 64, 36, title, t.text, 176);
    char lines[2][128];
    int n = Wrap(Font::Body, detail, lines, 2, 176);
    for (int i = 0; i < n; i++)
        Text(c, Font::Body, 64, 56 + i * 15, lines[i], t.text2, 176);

    Card(c, 8, 100, 240, 66, 10);
    char line[64];
    if (m.monitor)
        mini_snprintf(line, sizeof(line), T("Debug channel open, %d commands", "调试通道已打开，收到 %d 条命令"), m.commands);
    else
        mini_snprintf(line, sizeof(line), "%s", T("Debug channel: not open", "调试通道：没有打开"));
    Text(c, Font::Body, 16, 103, line, m.monitor ? t.accent : t.text3, 224);
    for (int i = 0; i < 3; i++)
        if (m.lines[i])
            Text(c, Font::Body, 16, 118 + i * 15, m.lines[i], m.lineWarn[i] ? t.warn : t.text2, 224);

    Hint hints[] = { { "B", T("Power off", "关机"), 1, true, true } };
    HintBar(c, hints, 1);
}

void DrawUsbTop(UiCanvas& c, const UsbModel& m)
{
    const Theme& t = gTheme;
    Background(c);
    u16 state = m.mounted ? t.good : t.warn;
    c.Circle(128, 70, 30, uiBlend(t.bgBottom, state, 8));
    Icon(c, UiIcon::Usb, 24, 116, 58, state);
    Text(c, Font::Title, 128, 112, T("USB mode", "USB 模式"), t.text, 240, Align::Center);
    Text(c, Font::Body, 128, 132, m.mounted ? T("The DS card is a USB drive", "DS 卡现在是 U 盘")
        : T("Waiting for the PC", "等电脑连上"), t.text2, 240, Align::Center);
}

} // namespace pages
