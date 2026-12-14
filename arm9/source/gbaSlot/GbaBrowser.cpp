#include "common.h"
#include <string.h>
#include <stdlib.h>
#include "core/mini-printf.h"
#include "gui/input/PadInputSource.h"
#include "gui/input/TouchInputSource.h"
#include "VBlank.h"
#include "GbaText.h"
#include "GbaBrowser.h"

#ifndef TOP_FB
#define TOP_FB              ((vu16*)0x06200000)
#define BOTTOM_FB           ((vu16*)0x06000000)
#endif

static const u16 kBackground = Rgb15(3, 4, 6);
static const u16 kPanel = Rgb15(5, 6, 9);
static const u16 kText = Rgb15(29, 30, 31);
static const u16 kDim = Rgb15(18, 20, 23);
static const u16 kFaded = Rgb15(11, 12, 15);
static const u16 kWarn = Rgb15(31, 21, 8);
static const u16 kGood = Rgb15(12, 27, 14);

// the list on the bottom screen
#define HEADER_H    22
#define PATH_Y      24
#define LIST_Y      38
#define ROW_H       14
#define LIST_ROWS   9
#define FOOTER_Y    168
#define FOOTER_H    24
#define BTN_W       56

// What the firmware can start: GBA games and the consoles of its emulators
static const char* const kGameExtensions[] =
    { "gba", "gb", "gbc", "nes", "sms", "gg", "sg", "sv", "ngp", "ngc", "pce", "ws", "wsc", nullptr };

#define FW_RECENT    "gba:/.superfw/recent.txt"
#define FW_FAVORITES "gba:/.superfw/favorites.txt"
#define FW_ART_DIR   "gba:/.superfw/art"
#define FW_SHOT_DIR  "gba:/screenshots"
#define FAV_MAX      128

// Every Chinese text of these lists: Chinese only when all of it has glyphs
static const char kBrowserChinese[] =
    "卡游戏全部最近收藏文件管理返回操作打开选上一级没有空的这里个已选取消确定复制到删除改名新建夹"
    "全不覆盖跳过同名已经存在正在出错读写入后对不上空间满找不完成项真的能恢复再一次请输入名字"
    "好大小写格删的字符清键盘看截图张详情启动就这样用固件时间没插或不是读不了换开始按查看"
    "能把面有可以吗：，（）？！。、…·";

GbaBrowser::GbaBrowser(const nft2_header_t* font, const nft2_header_t* titleFont, u16 accent,
    bool chinese, bool gbaMounted)
    : _font(font), _titleFont(titleFont), _accent(accent), _gbaMounted(gbaMounted)
{
    _zh = chinese && gbaText_canRender(font, kBrowserChinese);
    for (int i = 0; i < 2; i++)
    {
        memset(&_panes[i], 0, sizeof(Pane));
        _panes[i].list = new GbaDirList();
    }
    strcpy(_panes[0].path, "fat:/");
    strcpy(_panes[1].path, "gba:/");
    _panes[0].available = true;
    _panes[1].available = gbaMounted;
    _lines = new GbaDirList();
    // A key or the pen still down from the press that opened this window is not a new press.
    PadInputSource pad;
    TouchInputSource touch;
    Point point(0, 0);
    _prevKeys = (u16)pad.Sample();
    _prevTouch = touch.Sample(point);
}

GbaBrowser::~GbaBrowser()
{
    delete _panes[0].list;
    delete _panes[1].list;
    delete _lines;
}

// ---------------------------------------------------------------------------
// Small helpers

void gbaFormatSize(char* dst, int size, u32 bytes)
{
    if (bytes < 1024)
        mini_snprintf(dst, size, "%u B", (unsigned)bytes);
    else if (bytes < 1024 * 1024)
        mini_snprintf(dst, size, "%u.%u K", (unsigned)(bytes >> 10), (unsigned)((bytes & 1023) * 10 >> 10));
    else if (bytes < 1024u * 1024 * 1024)
        mini_snprintf(dst, size, "%u.%u M", (unsigned)(bytes >> 20), (unsigned)(((bytes >> 10) & 1023) * 10 >> 10));
    else
        mini_snprintf(dst, size, "%u.%u G", (unsigned)(bytes >> 30), (unsigned)(((bytes >> 20) & 1023) * 10 >> 10));
}

void gbaText_drawTail(vu16* fb, int x, int y, int maxWidth, const char* utf8, u16 color,
    const nft2_header_t* font)
{
    if (gbaText_measure(font, utf8) <= maxWidth)
    {
        gbaText_draw(fb, 192, x, y, maxWidth, utf8, color, font);
        return;
    }
    char buffer[GBA_PATH_MAX + 4];
    const char* p = utf8;
    while (*p)
    {
        p++;
        while (((u8)*p & 0xC0) == 0x80)
            p++;
        mini_snprintf(buffer, sizeof(buffer), "…%s", p);
        if (gbaText_measure(font, buffer) <= maxWidth)
            break;
    }
    gbaText_draw(fb, 192, x, y, maxWidth, buffer, color, font);
}

const char* GbaBrowser::ResultText(GbaFileResult result) const
{
    switch (result)
    {
        case GbaFileResult::Ok: return T("Done", "完成");
        case GbaFileResult::Cancelled: return T("Cancelled", "已取消");
        case GbaFileResult::ReadError: return T("Can't read the file", "读不了文件");
        case GbaFileResult::WriteError: return T("Can't write the file", "写入出错");
        case GbaFileResult::VerifyError: return T("Written data reads back different", "写入后读回来对不上");
        case GbaFileResult::NoSpace: return T("The card is full", "卡的空间满了");
        case GbaFileResult::NotFound: return T("Not found", "找不到文件");
        case GbaFileResult::Exists: return T("A file or folder of that name is in the way", "已经存在同名的文件或文件夹");
    }
    return "";
}

GbaBrowser::Input GbaBrowser::ReadInput()
{
    PadInputSource pad;
    TouchInputSource touch;
    u16 keys = (u16)pad.Sample();
    Input in = {};
    in.pressed = keys & ~_prevKeys;
    in.repeat = in.pressed;
    const u16 directions = (u16)InputKey::DpadUp | (u16)InputKey::DpadDown
        | (u16)InputKey::DpadLeft | (u16)InputKey::DpadRight;
    if (keys & directions)
    {
        if (in.pressed & directions)
            _heldFrames = 0;
        else if (++_heldFrames >= 18 && (_heldFrames - 18) % 3 == 0)
            in.repeat |= keys & directions;
    }
    _prevKeys = keys;

    Point point(0, 0);
    bool touching = touch.Sample(point);
    // The touch screen can read "up" for a frame in the middle of one tap, so the pen counts as lifted only after 4 frames up.
    in.penDown = false;
    if (touching)
    {
        in.penDown = !_prevTouch;
        _prevTouch = true;
        _touchOffFrames = 0;
    }
    else if (_prevTouch && ++_touchOffFrames >= 4)
        _prevTouch = false;
    in.x = point.x;
    in.y = point.y;
    return in;
}

static bool has(u16 keys, InputKey key)
{
    return (keys & (u16)key) != 0;
}

void GbaBrowser::MoveCursor(int& cursor, int& scroll, int count, int delta)
{
    if (count <= 0)
    {
        cursor = scroll = 0;
        return;
    }
    cursor += delta;
    if (cursor < 0)
        cursor = delta < -1 ? 0 : count - 1; // a single step wraps round
    if (cursor >= count)
        cursor = delta > 1 ? count - 1 : 0;
    if (cursor < scroll)
        scroll = cursor;
    if (cursor >= scroll + LIST_ROWS)
        scroll = cursor - LIST_ROWS + 1;
    if (scroll > count - LIST_ROWS)
        scroll = count - LIST_ROWS;
    if (scroll < 0)
        scroll = 0;
}

/// @brief Up, down, left/right a page, touching a row. open: A, or a second
///        touch on the selected row.
/// @return Whether the cursor moved.
bool GbaBrowser::HandleListInput(const Input& in, int& cursor, int& scroll, int count, bool& open)
{
    int before = cursor;
    open = false;
    if (has(in.repeat, InputKey::DpadUp))
        MoveCursor(cursor, scroll, count, -1);
    else if (has(in.repeat, InputKey::DpadDown))
        MoveCursor(cursor, scroll, count, 1);
    else if (has(in.repeat, InputKey::DpadLeft))
        MoveCursor(cursor, scroll, count, -LIST_ROWS);
    else if (has(in.repeat, InputKey::DpadRight))
        MoveCursor(cursor, scroll, count, LIST_ROWS);
    if (has(in.pressed, InputKey::A) && count > 0)
        open = true;
    if (in.penDown && in.y >= LIST_Y && in.y < LIST_Y + LIST_ROWS * ROW_H && in.x < 246)
    {
        int row = scroll + (in.y - LIST_Y) / ROW_H;
        if (row < count)
        {
            if (row == cursor)
                open = true;
            cursor = row;
        }
    }
    // the scroll bar: touching it jumps there
    if (in.penDown && in.x >= 246 && in.y >= LIST_Y && in.y < LIST_Y + LIST_ROWS * ROW_H && count > 0)
    {
        int target = (in.y - LIST_Y) * count / (LIST_ROWS * ROW_H);
        MoveCursor(cursor, scroll, count, target - cursor);
    }
    return cursor != before;
}

// ---------------------------------------------------------------------------
// Drawing

void GbaBrowser::DrawPathLine(vu16* fb, int y, const char* path)
{
    gbaFill(fb, 0, y - 1, 256, 13, kBackground);
    // "fat:/x" is shown as "DS:/x", "gba:/x" as "GBA:/x"
    char shown[GBA_PATH_MAX + 8];
    if (!strncmp(path, "fat:", 4))
        mini_snprintf(shown, sizeof(shown), "%s%s", T("DS card", "DS 卡"), path + 4);
    else if (!strncmp(path, "gba:", 4))
        mini_snprintf(shown, sizeof(shown), "%s%s", T("GBA card", "GBA 卡"), path + 4);
    else
        mini_snprintf(shown, sizeof(shown), "%s", path);
    gbaText_drawTail(fb, 6, y, 244, shown, kDim, _font);
}

void GbaBrowser::DrawList(vu16* fb, int y, int rows, int count, int cursor, int scroll,
    const char* (*name)(void* ctx, int i, u32& size, bool& dir, bool& marked), void* ctx,
    const char* empty)
{
    gbaFill(fb, 0, y, 256, rows * ROW_H, kBackground);
    if (count == 0)
    {
        gbaText_draw(fb, 192, 128, y + 40, 240, empty, kFaded, _font, GbaTextAlign::Center);
        return;
    }
    for (int r = 0; r < rows && scroll + r < count; r++)
    {
        int i = scroll + r;
        int rowY = y + r * ROW_H;
        u32 size = 0;
        bool dir = false, marked = false;
        const char* text = name(ctx, i, size, dir, marked);
        bool selected = i == cursor;
        if (selected)
        {
            gbaFill(fb, 2, rowY, 242, ROW_H, gbaMix(kPanel, _accent, 70));
            gbaFill(fb, 2, rowY, 2, ROW_H, _accent);
        }
        // a folder: a small solid box, a marked entry: a tick box
        if (marked)
            gbaFill(fb, 7, rowY + 3, 8, 8, kGood);
        else if (dir)
            gbaFill(fb, 7, rowY + 4, 8, 6, gbaMix(kDim, _accent, 128));
        else
            gbaFill(fb, 9, rowY + 6, 4, 2, kFaded);
        char sizeText[16] = "";
        if (!dir && size)
            gbaFormatSize(sizeText, sizeof(sizeText), size);
        int sizeW = sizeText[0] ? gbaText_measure(_font, sizeText) + 6 : 0;
        gbaText_draw(fb, 192, 19, rowY + 1, 224 - sizeW, text, dir ? kText : (selected ? kText : kDim), _font);
        if (sizeText[0])
            gbaText_draw(fb, 192, 242, rowY + 1, 60, sizeText, kFaded, _font, GbaTextAlign::Right);
    }
    // the scroll bar
    if (count > rows)
    {
        int barH = rows * ROW_H;
        int thumb = barH * rows / count;
        if (thumb < 8)
            thumb = 8;
        int top = (barH - thumb) * scroll / (count - rows);
        gbaFill(fb, 249, y, 3, barH, kPanel);
        gbaFill(fb, 249, y + top, 3, thumb, kDim);
    }
}

void GbaBrowser::DrawFooter(vu16* fb, const char* left, const char* hint, const char* right)
{
    gbaFill(fb, 0, FOOTER_Y, 256, FOOTER_H, kBackground);
    gbaFill(fb, 0, FOOTER_Y, 256, 1, kPanel);
    if (left)
    {
        gbaFill(fb, 2, FOOTER_Y + 3, BTN_W, FOOTER_H - 5, kPanel);
        gbaText_draw(fb, 192, 2 + BTN_W / 2, FOOTER_Y + 6, BTN_W, left, kText, _font, GbaTextAlign::Center);
    }
    if (right)
    {
        gbaFill(fb, 256 - 2 - BTN_W, FOOTER_Y + 3, BTN_W, FOOTER_H - 5, gbaMix(kPanel, _accent, 110));
        gbaText_draw(fb, 192, 256 - 2 - BTN_W / 2, FOOTER_Y + 6, BTN_W, right, kText, _font, GbaTextAlign::Center);
    }
    gbaText_draw(fb, 192, 128, FOOTER_Y + 6, 256 - 2 * BTN_W - 12, hint, kFaded, _font, GbaTextAlign::Center);
}

static bool footerLeft(int x, int y)
{
    return y >= FOOTER_Y && x < 2 + BTN_W;
}

static bool footerRight(int x, int y)
{
    return y >= FOOTER_Y && x >= 256 - 2 - BTN_W;
}

// ---------------------------------------------------------------------------
// Dialogs, all on the bottom screen

static void drawDialogFrame(vu16* fb, int y, int h, u16 accent)
{
    // the page behind goes dark
    for (int row = 0; row < 192; row++)
    {
        vu16* line = fb + row * 256;
        for (int x = 0; x < 256; x++)
            line[x] = 0x8000 | ((line[x] >> 2) & 0x1CE7);
    }
    gbaFill(fb, 8, y, 240, h, kPanel);
    gbaFill(fb, 8, y, 240, 2, accent);
}

void GbaBrowser::Busy(const char* title, const char* detail)
{
    vu16* fb = BOTTOM_FB;
    gbaFill(fb, 8, 64, 240, 60, kPanel);
    gbaFill(fb, 8, 64, 240, 2, _accent);
    gbaText_draw(fb, 192, 128, 74, 228, title, kText, _font, GbaTextAlign::Center);
    if (detail)
        gbaText_draw(fb, 192, 128, 96, 228, detail, kDim, _font, GbaTextAlign::Center);
}

int GbaBrowser::Choose(const char* title, const char* const* options, int count, int selected)
{
    vu16* fb = BOTTOM_FB;
    const int optionH = 18;
    int h = 30 + count * optionH + 8;
    int y = (192 - h) / 2;
    drawDialogFrame(fb, y, h, _accent);
    gbaText_draw(fb, 192, 128, y + 8, 228, title, kText, _font, GbaTextAlign::Center);
    bool redraw = true;
    while (true)
    {
        if (redraw)
        {
            for (int i = 0; i < count; i++)
            {
                int oy = y + 30 + i * optionH;
                u16 back = i == selected ? gbaMix(kPanel, _accent, 110) : gbaMix(kPanel, kBackground, 128);
                gbaFill(fb, 20, oy, 216, optionH - 2, back);
                gbaText_draw(fb, 192, 128, oy + 2, 210, options[i], kText, _font, GbaTextAlign::Center);
            }
            redraw = false;
        }
        VBlank::Wait();
        Input in = ReadInput();
        if (has(in.repeat, InputKey::DpadUp))
        {
            selected = (selected + count - 1) % count;
            redraw = true;
        }
        else if (has(in.repeat, InputKey::DpadDown))
        {
            selected = (selected + 1) % count;
            redraw = true;
        }
        else if (has(in.pressed, InputKey::A))
            return selected;
        else if (has(in.pressed, InputKey::B))
            return -1;
        if (in.penDown)
        {
            if (in.y < y || in.y >= y + h)
                return -1; // touching outside closes it
            int i = (in.y - y - 30) / optionH;
            if (in.y >= y + 30 && i >= 0 && i < count)
                return i;
        }
    }
}

bool GbaBrowser::Confirm(const char* question, const char* detail, const char* yes, const char* no)
{
    vu16* fb = BOTTOM_FB;
    int y = 52, h = 88;
    drawDialogFrame(fb, y, h, _accent);
    gbaText_draw(fb, 192, 128, y + 10, 228, question, kText, _font, GbaTextAlign::Center);
    if (detail)
        gbaText_drawTail(fb, 18, y + 30, 220, detail, kDim, _font);
    const int bw = 100, by = y + h - 30;
    int selected = 1; // "no" first: nothing happens on a stray A
    bool redraw = true;
    while (true)
    {
        if (redraw)
        {
            gbaFill(fb, 20, by, bw, 22, selected == 0 ? gbaMix(kPanel, _accent, 140) : kBackground);
            gbaFill(fb, 136, by, bw, 22, selected == 1 ? gbaMix(kPanel, _accent, 140) : kBackground);
            gbaText_draw(fb, 192, 20 + bw / 2, by + 4, bw, yes, kText, _font, GbaTextAlign::Center);
            gbaText_draw(fb, 192, 136 + bw / 2, by + 4, bw, no, kText, _font, GbaTextAlign::Center);
            redraw = false;
        }
        VBlank::Wait();
        Input in = ReadInput();
        if (has(in.repeat, InputKey::DpadLeft) || has(in.repeat, InputKey::DpadRight))
        {
            selected ^= 1;
            redraw = true;
        }
        else if (has(in.pressed, InputKey::A))
            return selected == 0;
        else if (has(in.pressed, InputKey::B))
            return false;
        if (in.penDown && in.y >= by && in.y < by + 22)
        {
            if (in.x >= 20 && in.x < 20 + bw)
                return true;
            if (in.x >= 136 && in.x < 136 + bw)
                return false;
        }
    }
}

// Splits text into lines of at most width pixels (at '\n' and between UTF-8 characters)
static int wrapLines(const nft2_header_t* font, const char* text, char (*lines)[128], int maxLines, int width)
{
    int count = 0;
    while (*text && count < maxLines)
    {
        int len = 0;
        int fit = 0;
        while (text[len] && text[len] != '\n' && len < 126)
        {
            int next = len + 1;
            while ((text[next] & 0xC0) == 0x80)
                next++;
            memcpy(lines[count], text, next);
            lines[count][next] = 0;
            if (gbaText_measure(font, lines[count]) > width)
                break;
            len = next;
            fit = next;
        }
        if (!fit && text[0] && text[0] != '\n')
        {
            // one character wider than the line: take it anyway
            fit = 1;
            while ((text[fit] & 0xC0) == 0x80)
                fit++;
        }
        memcpy(lines[count], text, fit);
        lines[count][fit] = 0;
        count++;
        text += fit;
        if (*text == '\n')
            text++;
    }
    return count;
}

void GbaBrowser::Alert(const char* title, const char* detail)
{
    vu16* fb = BOTTOM_FB;
    static char lines[6][128];
    int count = detail ? wrapLines(_font, detail, lines, 6, 220) : 0;
    int h = 80 + (count > 1 ? (count - 1) * 15 : 0);
    int y = (192 - h) / 2;
    drawDialogFrame(fb, y, h, _accent);
    gbaText_draw(fb, 192, 128, y + 10, 228, title, kText, _font, GbaTextAlign::Center);
    for (int i = 0; i < count; i++)
        gbaText_draw(fb, 192, 18, y + 30 + i * 15, 220, lines[i], kDim, _font);
    gbaFill(fb, 78, y + h - 28, 100, 20, gbaMix(kPanel, _accent, 140));
    gbaText_draw(fb, 192, 128, y + h - 25, 100, T("OK", "确定"), kText, _font, GbaTextAlign::Center);
    while (true)
    {
        VBlank::Wait();
        Input in = ReadInput();
        if (has(in.pressed, InputKey::A) || has(in.pressed, InputKey::B) || in.penDown)
            return;
    }
}

// The keyboard: ten keys a row, then Shift, Space, Delete, Cancel and OK
static const char* const kKeyRows[2][4] =
{
    { "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm_.(" },
    { "!#$%&'@+=)", "QWERTYUIOP", "ASDFGHJKL~", "ZXCVBNM,;[" }
};
#define KEY_W   24
#define KEY_H   20
#define KEYS_X  8
#define KEYS_Y  60

bool GbaBrowser::EditText(const char* title, char* text, int textSize)
{
    vu16* fb = BOTTOM_FB;
    int row = 1, col = 0, shift = 0;
    char edit[GBA_PATH_MAX];
    mini_snprintf(edit, sizeof(edit), "%s", text);
    int maxLength = textSize - 1 < (int)sizeof(edit) - 1 ? textSize - 1 : (int)sizeof(edit) - 1;
    if (maxLength > 200)
        maxLength = 200; // a name, not a path
    bool redraw = true;
    while (true)
    {
        if (redraw)
        {
            gbaFill(fb, 0, 0, 256, 192, kBackground);
            gbaFill(fb, 0, 0, 256, HEADER_H, kPanel);
            gbaText_draw(fb, 192, 128, 4, 240, title, kText, _font, GbaTextAlign::Center);
            gbaFill(fb, 6, 28, 244, 22, kPanel);
            char shown[GBA_PATH_MAX + 4];
            mini_snprintf(shown, sizeof(shown), "%s|", edit);
            gbaText_drawTail(fb, 10, 32, 236, shown, kText, _font);
            for (int r = 0; r < 5; r++)
            {
                int count = r < 4 ? 10 : 5;
                for (int c = 0; c < count; c++)
                {
                    int x, w;
                    if (r < 4)
                    {
                        x = KEYS_X + c * KEY_W;
                        w = KEY_W - 2;
                    }
                    else
                    {
                        x = KEYS_X + c * 48;
                        w = 46;
                    }
                    int y = KEYS_Y + r * KEY_H;
                    bool selected = row == r && col == c;
                    gbaFill(fb, x, y, w, KEY_H - 2, selected ? gbaMix(kPanel, _accent, 140) : kPanel);
                    char label[16];
                    if (r < 4)
                    {
                        label[0] = kKeyRows[shift][r][c];
                        label[1] = 0;
                    }
                    else
                    {
                        const char* special[5] = { shift ? T("abc", "小写") : T("ABC", "大写"),
                            T("Space", "空格"), T("Del", "删字"), T("Cancel", "取消"), T("OK", "好") };
                        mini_snprintf(label, sizeof(label), "%s", special[c]);
                    }
                    gbaText_draw(fb, 192, x + w / 2, y + 3, w, label, kText, _font, GbaTextAlign::Center);
                }
            }
            gbaText_draw(fb, 192, 128, 166, 250,
                T("B: delete  X: case  START: OK  Y: cancel", "B 删字  X 大小写  START 确定  Y 取消"),
                kFaded, _font, GbaTextAlign::Center);
            redraw = false;
        }
        VBlank::Wait();
        Input in = ReadInput();
        int press = -1; // 0..39 a character, 40.. the specials
        if (has(in.repeat, InputKey::DpadUp))
        {
            row = (row + 4) % 5;
            redraw = true;
        }
        else if (has(in.repeat, InputKey::DpadDown))
        {
            row = (row + 1) % 5;
            redraw = true;
        }
        else if (has(in.repeat, InputKey::DpadLeft))
        {
            col = (col + (row < 4 ? 9 : 4)) % (row < 4 ? 10 : 5);
            redraw = true;
        }
        else if (has(in.repeat, InputKey::DpadRight))
        {
            col = (col + 1) % (row < 4 ? 10 : 5);
            redraw = true;
        }
        if (row == 4 && col > 4)
            col = 4;
        if (has(in.pressed, InputKey::A))
            press = row < 4 ? row * 10 + col : 40 + col;
        else if (has(in.repeat, InputKey::B))
            press = 42;
        else if (has(in.pressed, InputKey::X))
            press = 40;
        else if (has(in.pressed, InputKey::Start))
            press = 44;
        else if (has(in.pressed, InputKey::Y))
            press = 43;
        if (in.penDown && in.y >= KEYS_Y && in.y < KEYS_Y + 5 * KEY_H && in.x >= KEYS_X)
        {
            int r = (in.y - KEYS_Y) / KEY_H;
            int c = r < 4 ? (in.x - KEYS_X) / KEY_W : (in.x - KEYS_X) / 48;
            if (c < (r < 4 ? 10 : 5))
            {
                row = r;
                col = c;
                press = r < 4 ? r * 10 + c : 40 + c;
            }
        }
        if (press < 0)
            continue;
        redraw = true;
        int length = strlen(edit);
        if (press < 40)
        {
            if (length < maxLength)
            {
                edit[length] = kKeyRows[shift][press / 10][press % 10];
                edit[length + 1] = 0;
            }
        }
        else if (press == 40)
            shift ^= 1;
        else if (press == 41)
        {
            if (length < maxLength)
            {
                edit[length] = ' ';
                edit[length + 1] = 0;
            }
        }
        else if (press == 42)
        {
            // one whole character, also a Chinese one
            while (length > 0 && ((u8)edit[length - 1] & 0xC0) == 0x80)
                length--;
            if (length > 0)
                length--;
            edit[length] = 0;
        }
        else if (press == 43)
            return false;
        else if (press == 44)
        {
            // no empty names, no leading or trailing spaces
            char* start = edit;
            while (*start == ' ')
                start++;
            int end = strlen(start);
            while (end > 0 && start[end - 1] == ' ')
                start[--end] = 0;
            if (!*start)
                continue;
            mini_snprintf(text, textSize, "%s", start);
            return true;
        }
    }
}

bool GbaBrowser::Progress(const char* name, u32 done, u32 total, int item, int items)
{
    // stop on B (checked every time, drawn a few times a second)
    PadInputSource pad;
    u16 keys = (u16)pad.Sample();
    bool cancel = _cancellable && (keys & (u16)InputKey::B) && !(_prevKeys & (u16)InputKey::B);
    _prevKeys = keys;
    if (cancel)
    {
        if (Confirm(T("Stop here?", "停在这里吗？"), T("What is done stays", "已经完成的保留"),
            T("Stop", "停止"), T("Go on", "继续")))
            return false;
        _lastProgressFrame = -100;
    }

    // (called once a 64 KB chunk or once a file: drawn every time)

    vu16* fb = BOTTOM_FB;
    gbaFill(fb, 8, 54, 240, 84, kPanel);
    gbaFill(fb, 8, 54, 240, 2, _accent);
    char line[96];
    if (items > 1)
        mini_snprintf(line, sizeof(line), "%s  %d / %d", _operation, item + 1, items);
    else
        mini_snprintf(line, sizeof(line), "%s", _operation);
    gbaText_draw(fb, 192, 128, 62, 228, line, kText, _font, GbaTextAlign::Center);
    gbaText_drawTail(fb, 18, 82, 220, name, kDim, _font);
    int width = total ? (int)((u64)done * 216 / total) : 0;
    gbaFill(fb, 20, 102, 216, 8, kBackground);
    gbaFill(fb, 20, 102, width, 8, _accent);
    if (total > 1)
    {
        char a[16], b[16];
        gbaFormatSize(a, sizeof(a), done);
        gbaFormatSize(b, sizeof(b), total);
        mini_snprintf(line, sizeof(line), "%s / %s", a, b);
        gbaFill(fb, 18, 114, 220, 12, kPanel);
        gbaText_draw(fb, 192, 20, 114, 120, line, kFaded, _font);
    }
    if (_cancellable)
        gbaText_draw(fb, 192, 236, 114, 110, T("B: stop", "B 停止"), kFaded, _font, GbaTextAlign::Right);
    return true;
}

GbaConflict GbaBrowser::Conflict(const char* targetPath, bool isDir)
{
    (void)isDir;
    if (_conflictAll == 1)
        return GbaConflict::Overwrite;
    if (_conflictAll == 2)
        return GbaConflict::Skip;
    const char* options[5] = { T("Overwrite", "覆盖"), T("Overwrite all", "全部覆盖"),
        T("Skip", "跳过"), T("Skip all", "全部跳过"), T("Cancel", "取消") };
    char title[96];
    mini_snprintf(title, sizeof(title), "%s", T("Already there:", "已经有同名文件："));
    int choice = Choose(title, options, 5, 2);
    // (the file name stays on the progress panel behind the question)
    _lastProgressFrame = -100;
    switch (choice)
    {
        case 0: return GbaConflict::Overwrite;
        case 1: _conflictAll = 1; return GbaConflict::Overwrite;
        case 2: return GbaConflict::Skip;
        case 3: _conflictAll = 2; return GbaConflict::Skip;
        default: return GbaConflict::Cancel;
    }
    (void)targetPath;
}

// ---------------------------------------------------------------------------
// The file manager

static const char* paneName(void* ctx, int i, u32& size, bool& dir, bool& marked)
{
    GbaDirList* list = (GbaDirList*)ctx;
    const GbaDirEntry& e = list->At(i);
    size = e.size;
    dir = e.dir;
    marked = e.marked;
    return list->Name(i);
}

void GbaBrowser::LoadPane(Pane& pane, const char* const* extensions)
{
    pane.loaded = true;
    if (!pane.available)
        return;
    if (!pane.list->Load(pane.path, extensions))
    {
        // the folder is gone: back to the root
        strcpy(pane.path + 4, "/");
        pane.list->Load(pane.path, extensions);
    }
    if (pane.cursor >= pane.list->Count())
        pane.cursor = pane.list->Count() - 1;
    if (pane.cursor < 0)
        pane.cursor = 0;
    MoveCursor(pane.cursor, pane.scroll, pane.list->Count(), 0);
}

void GbaBrowser::EnterSelected(Pane& pane, const char* const* extensions)
{
    if (pane.list->Count() == 0 || !pane.list->At(pane.cursor).dir)
        return;
    char path[GBA_PATH_MAX];
    gbaPath_join(path, sizeof(path), pane.path, pane.list->Name(pane.cursor));
    strcpy(pane.path, path);
    pane.cursor = pane.scroll = 0;
    LoadPane(pane, extensions);
}

bool GbaBrowser::GoUp(Pane& pane, const char* const* extensions)
{
    char name[GBA_PATH_MAX];
    mini_snprintf(name, sizeof(name), "%s", gbaPath_name(pane.path));
    if (!gbaPath_up(pane.path))
        return false;
    pane.cursor = pane.scroll = 0;
    LoadPane(pane, extensions);
    // back on the folder we came from
    int i = pane.list->Find(name);
    if (i >= 0)
        MoveCursor(pane.cursor, pane.scroll, pane.list->Count(), i);
    return true;
}

void GbaBrowser::DrawManage()
{
    vu16* fb = BOTTOM_FB;
    gbaFill(fb, 0, 0, 256, HEADER_H, kPanel);
    const char* tabs[2] = { T("DS card", "DS 卡"), T("GBA card", "GBA 卡") };
    for (int i = 0; i < 2; i++)
    {
        int x = 2 + i * 82;
        bool active = i == _active;
        gbaFill(fb, x, 2, 80, HEADER_H - 2, active ? gbaMix(kPanel, _accent, 120) : kPanel);
        if (active)
            gbaFill(fb, x, HEADER_H - 2, 80, 2, _accent);
        gbaText_draw(fb, 192, x + 40, 5, 78, tabs[i],
            (i == 1 && !_panes[1].available) ? kFaded : kText, _font, GbaTextAlign::Center);
    }
    Pane& pane = _panes[_active];
    int marked = pane.available ? pane.list->MarkedCount() : 0;
    char right[32] = "";
    if (marked)
        mini_snprintf(right, sizeof(right), T("%d marked", "已选 %d 个"), marked);
    gbaFill(fb, 168, 2, 86, HEADER_H - 2, kPanel);
    gbaText_draw(fb, 192, 252, 5, 84, right, kGood, _font, GbaTextAlign::Right);

    if (!pane.available)
    {
        gbaFill(fb, 0, PATH_Y - 1, 256, FOOTER_Y - PATH_Y + 1, kBackground);
        gbaText_draw(fb, 192, 128, 70, 240, T("No Supercard SD card here", "没插 Supercard，或者读不了它的 SD 卡"),
            kWarn, _font, GbaTextAlign::Center);
        gbaText_draw(fb, 192, 128, 90, 240, T("L/R: back to the DS card", "按 L/R 换回 DS 卡"),
            kDim, _font, GbaTextAlign::Center);
    }
    else
    {
        DrawPathLine(fb, PATH_Y, pane.path);
        DrawList(fb, LIST_Y, LIST_ROWS, pane.list->Count(), pane.cursor, pane.scroll, paneName, pane.list,
            T("Empty folder", "空文件夹"));
    }
    DrawFooter(fb, T("Back", "返回"), T("A open L/R card SEL mark", "A 打开 L/R 换卡 SEL 选"),
        T("Y: More", "Y 操作"));
}

void GbaBrowser::DrawManageTop()
{
    vu16* fb = TOP_FB;
    gbaFill(fb, 0, 0, 256, 192, kBackground);
    gbaFill(fb, 0, 0, 256, 24, gbaMix(kBackground, _accent, 70));
    gbaFill(fb, 0, 24, 256, 1, _accent);
    gbaText_draw(fb, 192, 10, 5, 200, T("Files", "文件管理"), kText, _titleFont);

    Pane& pane = _panes[_active];
    Pane& other = _panes[_active ^ 1];
    int y = 32;
    if (pane.available && pane.list->Count() > 0)
    {
        const GbaDirEntry& e = pane.list->At(pane.cursor);
        gbaText_draw(fb, 192, 10, y, 236, pane.list->Name(pane.cursor), kText, _font);
        y += 16;
        char line[64];
        if (e.dir)
            mini_snprintf(line, sizeof(line), "%s", T("Folder", "文件夹"));
        else
        {
            char size[16];
            gbaFormatSize(size, sizeof(size), e.size);
            mini_snprintf(line, sizeof(line), T("File, %s (%u bytes)", "文件，%s（%u 字节）"), size, (unsigned)e.size);
        }
        gbaText_draw(fb, 192, 10, y, 236, line, kDim, _font);
    }
    y = 72;
    gbaText_draw(fb, 192, 10, y, 236, T("Copies go to:", "复制到："), kDim, _font);
    if (other.available)
        DrawPathLine(fb, y + 16, other.path);
    else
        gbaText_draw(fb, 192, 10, y + 16, 236, T("(no card there)", "（那边没有卡）"), kFaded, _font);

    gbaFill(fb, 0, 118, 256, 1, kPanel);
    static const char* const helpEn[] = {
        "A: open the folder  B: up a level",
        "L / R: DS card / GBA card",
        "SELECT: mark  X: copy to the other card",
        "Y: copy, delete, rename, new folder",
        "START: back to the GBA page" };
    static const char* const helpZh[] = {
        "A 打开文件夹  B 上一级",
        "L / R 换 DS 卡 / GBA 卡",
        "SELECT 选中  X 复制到另一张卡",
        "Y 复制、删除、改名、新建文件夹",
        "START 返回" };
    for (int i = 0; i < 5; i++)
        gbaText_draw(fb, 192, 10, 124 + i * 13, 240, _zh ? helpZh[i] : helpEn[i], kFaded, _font);
}

void GbaBrowser::Manage()
{
    for (int i = 0; i < 2; i++)
        LoadPane(_panes[i], nullptr);
    if (_active == 1 && !_panes[1].available)
        _active = 0;
    DrawManage();
    DrawManageTop();
    int topDelay = 0;
    while (true)
    {
        VBlank::Wait();
        _frame++;
        if (topDelay > 0 && --topDelay == 0)
            DrawManageTop();
        Input in = ReadInput();
        Pane& pane = _panes[_active];
        bool redraw = false;

        if (has(in.pressed, InputKey::Start) || (in.penDown && footerLeft(in.x, in.y)))
            return;
        if (has(in.pressed, InputKey::L) || has(in.pressed, InputKey::R)
            || (in.penDown && in.y < HEADER_H && in.x < 166))
        {
            int target = in.penDown ? (in.x < 84 ? 0 : 1) : (_active ^ 1);
            if (target != _active)
            {
                _active = target;
                if (!_panes[_active].loaded)
                    LoadPane(_panes[_active], nullptr);
                redraw = true;
            }
        }
        else if (has(in.pressed, InputKey::B))
        {
            if (pane.available && GoUp(pane, nullptr))
                redraw = true;
        }
        else if (has(in.pressed, InputKey::Y) || (in.penDown && footerRight(in.x, in.y)))
        {
            ManageActions();
            redraw = true;
        }
        else if (has(in.pressed, InputKey::X) && pane.available && _panes[_active ^ 1].available)
        {
            CopyMarked();
            redraw = true;
        }
        else if (has(in.pressed, InputKey::Select) && pane.available && pane.list->Count() > 0)
        {
            GbaDirEntry& e = pane.list->At(pane.cursor);
            e.marked = !e.marked;
            MoveCursor(pane.cursor, pane.scroll, pane.list->Count(), 1);
            redraw = true;
        }
        else if (pane.available)
        {
            bool open = false;
            if (HandleListInput(in, pane.cursor, pane.scroll, pane.list->Count(), open))
                redraw = true;
            if (open && pane.list->Count() > 0)
            {
                if (pane.list->At(pane.cursor).dir)
                    EnterSelected(pane, nullptr);
                else
                {
                    GbaDirEntry& e = pane.list->At(pane.cursor);
                    e.marked = !e.marked; // A on a file marks it
                }
                redraw = true;
            }
        }
        if (redraw)
        {
            DrawManage();
            topDelay = 4;
        }
    }
}

void GbaBrowser::ManageActions()
{
    Pane& pane = _panes[_active];
    if (!pane.available)
        return;
    int marked = pane.list->MarkedCount();
    bool any = marked > 0 || pane.list->Count() > 0;
    char copyLabel[48];
    mini_snprintf(copyLabel, sizeof(copyLabel), "%s",
        _active == 0 ? T("Copy to the GBA card", "复制到 GBA 卡") : T("Copy to the DS card", "复制到 DS 卡"));
    const char* options[6];
    int ids[6];
    int count = 0;
    if (any && _panes[_active ^ 1].available)
    {
        ids[count] = 0;
        options[count++] = copyLabel;
    }
    if (any)
    {
        ids[count] = 1;
        options[count++] = T("Delete", "删除");
    }
    if (pane.list->Count() > 0 && marked <= 1)
    {
        ids[count] = 2;
        options[count++] = T("Rename", "改名");
    }
    ids[count] = 3;
    options[count++] = T("New folder", "新建文件夹");
    if (pane.list->Count() > 0)
    {
        ids[count] = 4;
        options[count++] = marked ? T("Unmark all", "全不选") : T("Mark all", "全选");
    }
    ids[count] = 5;
    options[count++] = T("Cancel", "取消");

    char title[64];
    if (marked)
        mini_snprintf(title, sizeof(title), T("%d marked", "已选 %d 个"), marked);
    else if (pane.list->Count() > 0)
        mini_snprintf(title, sizeof(title), "%s", pane.list->Name(pane.cursor));
    else
        mini_snprintf(title, sizeof(title), "%s", T("This folder", "这个文件夹"));
    int choice = Choose(title, options, count);
    if (choice < 0)
        return;
    switch (ids[choice])
    {
        case 0: CopyMarked(); break;
        case 1: DeleteMarked(); break;
        case 2: RenameSelected(); break;
        case 3: NewFolder(); break;
        case 4:
            for (int i = 0; i < pane.list->Count(); i++)
                pane.list->At(i).marked = !marked;
            break;
    }
}

void GbaBrowser::CopyMarked()
{
    Pane& pane = _panes[_active];
    Pane& other = _panes[_active ^ 1];
    if (!pane.available || !other.available || pane.list->Count() == 0)
        return;
    int marked = pane.list->MarkedCount();
    int items = marked ? marked : 1;
    char question[96];
    if (marked)
        mini_snprintf(question, sizeof(question), T("Copy %d items?", "复制这 %d 项？"), marked);
    else
        mini_snprintf(question, sizeof(question), "%s", T("Copy this?", "复制这一项？"));
    char detail[GBA_PATH_MAX + 16];
    mini_snprintf(detail, sizeof(detail), "→ %s%s",
        _active == 0 ? T("GBA card", "GBA 卡") : T("DS card", "DS 卡"), other.path + 4);
    if (!Confirm(question, detail, T("Copy", "复制"), T("Cancel", "取消")))
        return;

    _operation = T("Copying", "正在复制");
    _cancellable = true;
    _conflictAll = 0;
    _lastProgressFrame = -100;
    DrawManage();
    GbaFileResult result = GbaFileResult::Ok;
    int item = 0;
    char source[GBA_PATH_MAX];
    for (int i = 0; i < pane.list->Count() && result == GbaFileResult::Ok; i++)
    {
        if (marked ? !pane.list->At(i).marked : i != pane.cursor)
            continue;
        gbaPath_join(source, sizeof(source), pane.path, pane.list->Name(i));
        result = gbaFiles_copy(source, other.path, *this, item++, items);
    }
    pane.list->ClearMarks();
    LoadPane(other, nullptr);
    if (result != GbaFileResult::Ok)
        Alert(result == GbaFileResult::Cancelled ? T("Stopped", "已停止") : T("Copy failed", "复制出错"),
            result == GbaFileResult::Cancelled ? T("What was copied stays", "已经复制的保留") : ResultText(result));
}

void GbaBrowser::DeleteMarked()
{
    Pane& pane = _panes[_active];
    if (!pane.available || pane.list->Count() == 0)
        return;
    int marked = pane.list->MarkedCount();
    int items = marked ? marked : 1;
    char question[96];
    if (marked)
        mini_snprintf(question, sizeof(question), T("Delete %d items?", "删除这 %d 项？"), marked);
    else
        mini_snprintf(question, sizeof(question), "%s", T("Delete this?", "删除这一项？"));
    const char* detail = marked ? T("Folders go with everything in them", "文件夹连同里面的东西一起删")
        : pane.list->Name(pane.cursor);
    if (!Confirm(question, detail, T("Delete", "删除"), T("Cancel", "取消")))
        return;
    // the second question: this can't be undone
    if (!Confirm(T("Really delete?", "真的删除吗？"), T("This can't be undone", "删了就不能恢复"),
        T("Delete", "删除"), T("Keep", "不删了")))
        return;

    _operation = T("Deleting", "正在删除");
    _cancellable = true;
    _lastProgressFrame = -100;
    DrawManage();
    GbaFileResult result = GbaFileResult::Ok;
    int item = 0;
    char path[GBA_PATH_MAX];
    for (int i = 0; i < pane.list->Count() && result == GbaFileResult::Ok; i++)
    {
        if (marked ? !pane.list->At(i).marked : i != pane.cursor)
            continue;
        gbaPath_join(path, sizeof(path), pane.path, pane.list->Name(i));
        result = gbaFiles_delete(path, *this, item++, items);
    }
    LoadPane(pane, nullptr);
    // the other side shows the same folder sometimes (never across cards, but cheap)
    if (result != GbaFileResult::Ok)
        Alert(T("Delete stopped", "删除没做完"), ResultText(result));
}

void GbaBrowser::RenameSelected()
{
    Pane& pane = _panes[_active];
    if (!pane.available || pane.list->Count() == 0)
        return;
    int index = pane.cursor;
    if (pane.list->MarkedCount() == 1)
        for (int i = 0; i < pane.list->Count(); i++)
            if (pane.list->At(i).marked)
                index = i;
    char name[GBA_PATH_MAX];
    mini_snprintf(name, sizeof(name), "%s", pane.list->Name(index));
    char oldName[GBA_PATH_MAX];
    strcpy(oldName, name);
    if (!EditText(T("New name", "新名字"), name, sizeof(name)) || !strcmp(name, oldName))
        return;
    if (strchr(name, '/') || strchr(name, '\\') || strchr(name, ':'))
    {
        Alert(T("A name can't have / \\ :", "名字里不能有 / \\ :"), nullptr);
        return;
    }
    char from[GBA_PATH_MAX], to[GBA_PATH_MAX];
    gbaPath_join(from, sizeof(from), pane.path, oldName);
    gbaPath_join(to, sizeof(to), pane.path, name);
    // (FatFs renames inside the volume; the target path keeps no volume)
    const char* toInVolume = strchr(to, ':') ? strchr(to, ':') + 1 : to;
    FRESULT res = f_rename(from, toInVolume);
    LoadPane(pane, nullptr);
    int i = pane.list->Find(name);
    if (i >= 0)
        MoveCursor(pane.cursor, pane.scroll, pane.list->Count(), i - pane.cursor);
    if (res != FR_OK)
        Alert(T("Can't rename", "改名没成功"), res == FR_EXIST ? ResultText(GbaFileResult::Exists) : nullptr);
}

void GbaBrowser::NewFolder()
{
    Pane& pane = _panes[_active];
    if (!pane.available)
        return;
    char name[GBA_PATH_MAX];
    mini_snprintf(name, sizeof(name), "%s", T("New folder", "新文件夹"));
    if (!EditText(T("Folder name", "文件夹名字"), name, sizeof(name)))
        return;
    if (strchr(name, '/') || strchr(name, '\\') || strchr(name, ':'))
    {
        Alert(T("A name can't have / \\ :", "名字里不能有 / \\ :"), nullptr);
        return;
    }
    char path[GBA_PATH_MAX];
    gbaPath_join(path, sizeof(path), pane.path, name);
    FRESULT res = f_mkdir(path);
    LoadPane(pane, nullptr);
    int i = pane.list->Find(name);
    if (i >= 0)
        MoveCursor(pane.cursor, pane.scroll, pane.list->Count(), i - pane.cursor);
    if (res != FR_OK)
        Alert(T("Can't make the folder", "新建文件夹没成功"), res == FR_EXIST ? ResultText(GbaFileResult::Exists) : nullptr);
}

// ---------------------------------------------------------------------------
// The game picker

static const char* lineName(void* ctx, int i, u32& size, bool& dir, bool& marked)
{
    GbaDirList* list = (GbaDirList*)ctx;
    size = 0;
    dir = false;
    marked = false;
    return gbaPath_name(list->Name(i));
}

bool GbaBrowser::LoadLines(int tab)
{
    _lineCursor = _lineScroll = 0;
    if (tab == 1)
        return _lines->LoadLines(FW_RECENT, "gba:", "nor:");
    return _lines->LoadLines(FW_FAVORITES, "gba:", "NOR:");
}

/// @brief Adds the game to the firmware's favourites, or takes it out. Lines
///        of NOR games are kept as they are.
bool GbaBrowser::ToggleFavorite(const char* path)
{
    const char* inVolume = path + 4; // "gba:/x" -> "/x"
    GbaDirList* all = new GbaDirList();
    all->LoadLines(FW_FAVORITES, "", nullptr);
    // (NOR lines don't start with '/', LoadLines leaves them out: read them again raw)
    static char sRaw[16 * 1024];
    UINT rawLength = 0;
    FIL fil;
    if (f_open(&fil, FW_FAVORITES, FA_READ) == FR_OK)
    {
        f_read(&fil, sRaw, sizeof(sRaw) - 1, &rawLength);
        f_close(&fil);
    }
    sRaw[rawLength] = 0;

    int found = all->Find(inVolume);
    if (found < 0 && all->Count() >= FAV_MAX)
    {
        delete all;
        Alert(T("The favourites are full", "收藏满了"), nullptr);
        return false;
    }
    gbaFiles_mkdirs("gba:/.superfw");
    bool ok = f_open(&fil, FW_FAVORITES, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK;
    if (ok)
    {
        UINT written;
        // the NOR lines first, as they were
        char* line = sRaw;
        while (ok && *line)
        {
            char* end = line;
            while (*end && *end != '\n')
                end++;
            int length = end - line;
            if (length > 0 && line[0] != '/')
                ok = f_write(&fil, line, length, &written) == FR_OK && f_write(&fil, "\n", 1, &written) == FR_OK;
            line = *end ? end + 1 : end;
        }
        for (int i = 0; ok && i < all->Count(); i++)
        {
            if (i == found)
                continue;
            ok = f_write(&fil, all->Name(i), strlen(all->Name(i)), &written) == FR_OK
                && f_write(&fil, "\n", 1, &written) == FR_OK;
        }
        if (ok && found < 0)
            ok = f_write(&fil, inVolume, strlen(inVolume), &written) == FR_OK
                && f_write(&fil, "\n", 1, &written) == FR_OK;
        ok = f_close(&fil) == FR_OK && ok;
    }
    delete all;
    if (!ok)
        Alert(T("Can't save the favourites", "收藏没存上"), nullptr);
    return ok;
}

const char* GbaBrowser::PickSelectedPath(char* buffer, int size)
{
    if (_tab == 0)
    {
        Pane& pane = _panes[1];
        if (!pane.available || pane.list->Count() == 0)
            return nullptr;
        gbaPath_join(buffer, size, pane.path, pane.list->Name(pane.cursor));
        return buffer;
    }
    if (_lines->Count() == 0)
        return nullptr;
    mini_snprintf(buffer, size, "%s", _lines->Name(_lineCursor));
    return buffer;
}

void GbaBrowser::DrawPick()
{
    vu16* fb = BOTTOM_FB;
    gbaFill(fb, 0, 0, 256, HEADER_H, kPanel);
    const char* tabs[3] = { T("All", "全部"), T("Recent", "最近"), T("Favourites", "收藏") };
    for (int i = 0; i < 3; i++)
    {
        int x = 2 + i * 62;
        bool active = i == _tab;
        gbaFill(fb, x, 2, 60, HEADER_H - 2, active ? gbaMix(kPanel, _accent, 120) : kPanel);
        if (active)
            gbaFill(fb, x, HEADER_H - 2, 60, 2, _accent);
        gbaText_draw(fb, 192, x + 30, 5, 58, tabs[i], kText, _font, GbaTextAlign::Center);
    }
    gbaFill(fb, 190, 2, 64, HEADER_H - 2, kPanel);
    gbaText_draw(fb, 192, 252, 5, 62, T("Games", "选游戏"), kDim, _font, GbaTextAlign::Right);

    if (_tab == 0)
    {
        Pane& pane = _panes[1];
        DrawPathLine(fb, PATH_Y, pane.path);
        DrawList(fb, LIST_Y, LIST_ROWS, pane.list->Count(), pane.cursor, pane.scroll, paneName, pane.list,
            T("No games here", "这里没有游戏"));
    }
    else
    {
        gbaFill(fb, 0, PATH_Y - 1, 256, 13, kBackground);
        gbaText_draw(fb, 192, 6, PATH_Y, 244,
            _tab == 1 ? T("Played last on the GBA card", "在 GBA 卡上最近玩过的")
                      : T("The GBA card's favourites (X adds or removes)", "GBA 卡上的收藏（X 加入或去掉）"),
            kDim, _font);
        DrawList(fb, LIST_Y, LIST_ROWS, _lines->Count(), _lineCursor, _lineScroll, lineName, _lines,
            _tab == 1 ? T("Nothing played yet", "还没有玩过的") : T("No favourites yet", "还没有收藏"));
    }
    DrawFooter(fb, T("Back", "返回"), T("A pick  X fav  L/R list", "A 选 X 收藏 L/R 换"),
        T("Start", "启动"));
}

/// @brief The screenshots the firmware took of this game, newest first:
///        "/screenshots/<ROM name> 001.bmp". With nth, the path of the index-th.
int GbaBrowser::ScreenshotCount(const char* romPath, char* nth, int nthSize, int index)
{
    char base[GBA_PATH_MAX];
    mini_snprintf(base, sizeof(base), "%s", gbaPath_name(romPath));
    char* dot = strrchr(base, '.');
    if (dot && dot > base)
        *dot = 0;
    int baseLength = strlen(base);
    // the highest number first: names are "<base> NNN.bmp"
    int numbers[64];
    int count = 0;
    DIR dir;
    FILINFO* info = (FILINFO*)malloc(sizeof(FILINFO));
    if (!info)
        return 0;
    if (f_opendir(&dir, FW_SHOT_DIR) == FR_OK)
    {
        while (f_readdir(&dir, info) == FR_OK && info->fname[0])
        {
            const char* n = info->fname;
            int length = strlen(n);
            if (length != baseLength + 8 || strncmp(n, base, baseLength) || n[baseLength] != ' '
                || strcasecmp(n + baseLength + 4, ".bmp"))
                continue;
            int value = (n[baseLength + 1] - '0') * 100 + (n[baseLength + 2] - '0') * 10 + (n[baseLength + 3] - '0');
            if (count < 64)
                numbers[count++] = value;
        }
        f_closedir(&dir);
    }
    free(info);
    // newest (highest) first
    for (int i = 1; i < count; i++)
        for (int j = i; j > 0 && numbers[j] > numbers[j - 1]; j--)
        {
            int t = numbers[j];
            numbers[j] = numbers[j - 1];
            numbers[j - 1] = t;
        }
    if (nth && index >= 0 && index < count)
        mini_snprintf(nth, nthSize, FW_SHOT_DIR "/%s %03d.bmp", base, numbers[index]);
    return count;
}

/// @brief A 24 bit BMP (the firmware's screenshots, 240x160) onto the top screen.
static bool drawBmp(vu16* fb, const char* path)
{
    FIL fil;
    if (f_open(&fil, path, FA_READ) != FR_OK)
        return false;
    u8 header[54];
    UINT got = 0;
    bool ok = f_read(&fil, header, 54, &got) == FR_OK && got == 54 && header[0] == 'B' && header[1] == 'M';
    int width = 0, height = 0, bpp = 0;
    u32 offset = 0;
    if (ok)
    {
        offset = header[10] | header[11] << 8 | header[12] << 16 | header[13] << 24;
        width = header[18] | header[19] << 8 | header[20] << 16 | header[21] << 24;
        height = header[22] | header[23] << 8 | header[24] << 16 | header[25] << 24;
        bpp = header[28] | header[29] << 8;
        ok = bpp == 24 && width > 0 && width <= 256 && height != 0 && height >= -192 && height <= 192;
    }
    if (ok)
    {
        bool bottomUp = height > 0;
        if (!bottomUp)
            height = -height;
        int x0 = (256 - width) / 2, y0 = (192 - height) / 2;
        int stride = (width * 3 + 3) & ~3;
        static u8 sRow[256 * 3 + 4];
        f_lseek(&fil, offset);
        for (int r = 0; r < height && ok; r++)
        {
            ok = f_read(&fil, sRow, stride, &got) == FR_OK && (int)got == stride;
            int y = y0 + (bottomUp ? height - 1 - r : r);
            vu16* line = fb + y * 256 + x0;
            for (int x = 0; x < width && ok; x++)
                line[x] = Rgb15(sRow[x * 3 + 2] >> 3, sRow[x * 3 + 1] >> 3, sRow[x * 3] >> 3);
        }
    }
    f_close(&fil);
    return ok;
}

/// @brief The firmware's cover for the game code ("/.superfw/art/A/B/CODE.img",
///        see tools/cover-convert.py in Longge SC), drawn twice as big.
static bool drawCover(vu16* fb, int x0, int y0, const char* gameCode)
{
    char path[64];
    mini_snprintf(path, sizeof(path), FW_ART_DIR "/%c/%c/%s.img", gameCode[0], gameCode[1], gameCode);
    FIL fil;
    if (f_open(&fil, path, FA_READ) != FR_OK)
        return false;
    static u8 sData[12 + 64 * 2 + 72 * 72];
    UINT got = 0;
    f_read(&fil, sData, sizeof(sData), &got);
    f_close(&fil);
    if (got < 12 || memcmp(sData, "SFWA", 4))
        return false;
    int w = sData[4] | sData[5] << 8;
    int h = sData[6] | sData[7] << 8;
    int n = sData[8] | sData[9] << 8;
    if (w < 2 || w > 72 || h < 1 || h > 72 || n < 1 || n > 64 || got < (UINT)(12 + n * 2 + w * h))
        return false;
    const u8* pal = sData + 12;
    const u8* pix = sData + 12 + n * 2;
    for (int y = 0; y < h; y++)
    {
        for (int x = 0; x < w; x++)
        {
            int i = pix[y * w + x];
            u16 c = i < n ? (u16)(0x8000 | pal[i * 2] | pal[i * 2 + 1] << 8) : 0x8000;
            vu16* p = fb + (y0 + y * 2) * 256 + x0 + x * 2;
            p[0] = c;
            p[1] = c;
            p[256] = c;
            p[257] = c;
        }
    }
    return true;
}

void GbaBrowser::DrawPickTop(const char* path)
{
    vu16* fb = TOP_FB;
    gbaFill(fb, 0, 0, 256, 192, kBackground);
    if (!path)
    {
        gbaText_draw(fb, 192, 128, 88, 240, T("Pick a game on the bottom screen", "在下屏选游戏"),
            kDim, _font, GbaTextAlign::Center);
        return;
    }
    if (_topShot >= 0)
    {
        char shot[GBA_PATH_MAX];
        int count = ScreenshotCount(path, shot, sizeof(shot), _topShot);
        if (_topShot < count && drawBmp(fb, shot))
        {
            char line[48];
            mini_snprintf(line, sizeof(line), T("Screenshot %d / %d  (Y: next)", "截图 %d / %d（Y 看下一张）"),
                _topShot + 1, count);
            gbaFill(fb, 0, 178, 256, 14, kBackground);
            gbaText_draw(fb, 192, 128, 179, 250, line, kDim, _font, GbaTextAlign::Center);
            return;
        }
        _topShot = -1;
        gbaFill(fb, 0, 0, 256, 192, kBackground);
    }

    gbaFill(fb, 0, 0, 256, 24, gbaMix(kBackground, _accent, 70));
    gbaFill(fb, 0, 24, 256, 1, _accent);
    gbaText_draw(fb, 192, 10, 5, 236, gbaPath_name(path), kText, _titleFont);

    // the ROM header of a GBA game: title and game code
    char title[13] = "", code[5] = "";
    FILINFO info;
    bool exists = f_stat(path, &info) == FR_OK;
    if (exists && !strcasecmp(gbaPath_ext(path), "gba"))
    {
        FIL fil;
        if (f_open(&fil, path, FA_READ) == FR_OK)
        {
            u8 header[16];
            UINT got = 0;
            if (f_lseek(&fil, 0xA0) == FR_OK && f_read(&fil, header, 16, &got) == FR_OK && got == 16)
            {
                for (int i = 0; i < 12; i++)
                    title[i] = header[i] >= 0x20 && header[i] < 0x7F ? header[i] : 0;
                for (int i = 0; i < 4; i++)
                    code[i] = header[12 + i] >= 0x20 && header[12 + i] < 0x7F ? header[12 + i] : 0;
            }
            f_close(&fil);
        }
    }
    bool cover = code[0] && code[1] && drawCover(fb, 8, 32, code);
    int x = cover ? 160 : 10;
    int w = 246 - x;
    int y = 36;
    char line[96];
    if (!exists)
    {
        gbaText_draw(fb, 192, x, y, w, T("Not on the card any more", "卡上已经没有这个文件"), kWarn, _font);
        return;
    }
    if (title[0])
    {
        gbaText_draw(fb, 192, x, y, w, title, kText, _font);
        y += 16;
        gbaText_draw(fb, 192, x, y, w, code, kDim, _font);
        y += 16;
    }
    char size[16];
    gbaFormatSize(size, sizeof(size), (u32)info.fsize);
    gbaText_draw(fb, 192, x, y, w, size, kDim, _font);
    y += 16;
    int shots = ScreenshotCount(path, nullptr, 0, 0);
    if (shots > 0)
    {
        mini_snprintf(line, sizeof(line), T("%d screenshots (Y)", "截图 %d 张（按 Y 看）"), shots);
        gbaText_draw(fb, 192, x, y, w, line, kDim, _font);
        y += 16;
    }
    // the folder, under the picture
    char folder[GBA_PATH_MAX];
    mini_snprintf(folder, sizeof(folder), "%s", path);
    gbaPath_up(folder);
    DrawPathLine(fb, 182 - 14, folder);
    gbaText_draw(fb, 192, 10, 150, 240,
        T("A: use this game  START: start it now", "A 用这个游戏  START 现在就启动"), kFaded, _font);
}

GbaBrowser::PickResult GbaBrowser::Pick(char* path, int pathSize)
{
    Pane& pane = _panes[1];
    if (!pane.available)
        return PICK_CANCEL;
    // start in the folder of the game picked before, on it
    char start[GBA_PATH_MAX] = "";
    if (path[0] && !strncmp(path, "gba:/", 5))
    {
        mini_snprintf(pane.path, sizeof(pane.path), "%s", path);
        mini_snprintf(start, sizeof(start), "%s", gbaPath_name(path));
        if (!gbaPath_up(pane.path))
            strcpy(pane.path, "gba:/");
    }
    pane.cursor = pane.scroll = 0;
    LoadPane(pane, kGameExtensions);
    int i = start[0] ? pane.list->Find(start) : -1;
    if (i >= 0)
        MoveCursor(pane.cursor, pane.scroll, pane.list->Count(), i);
    _tab = 0;
    _topShot = -1;

    char selected[GBA_PATH_MAX];
    DrawPick();
    int topDelay = 6;
    while (true)
    {
        VBlank::Wait();
        _frame++;
        if (topDelay > 0 && --topDelay == 0)
        {
            const char* p = PickSelectedPath(selected, sizeof(selected));
            bool isDir = _tab == 0 && pane.list->Count() > 0 && pane.list->At(pane.cursor).dir;
            DrawPickTop(isDir ? nullptr : p);
        }
        Input in = ReadInput();
        bool redraw = false;

        if (has(in.pressed, InputKey::L) || has(in.pressed, InputKey::R)
            || (in.penDown && in.y < HEADER_H && in.x < 188))
        {
            int target = in.penDown ? (in.x - 2) / 62
                : (_tab + (has(in.pressed, InputKey::L) ? 2 : 1)) % 3;
            if (target > 2)
                target = 2;
            if (target != _tab)
            {
                _tab = target;
                if (_tab != 0)
                    LoadLines(_tab);
                _topShot = -1;
                redraw = true;
            }
        }
        else if (has(in.pressed, InputKey::B) || (in.penDown && footerLeft(in.x, in.y)))
        {
            if (_tab == 0 && has(in.pressed, InputKey::B) && GoUp(pane, kGameExtensions))
                redraw = true;
            else
                return PICK_CANCEL;
        }
        else if (has(in.pressed, InputKey::Y))
        {
            const char* p = PickSelectedPath(selected, sizeof(selected));
            bool isDir = _tab == 0 && pane.list->Count() > 0 && pane.list->At(pane.cursor).dir;
            if (p && !isDir)
            {
                int count = ScreenshotCount(p, nullptr, 0, 0);
                _topShot = _topShot + 1 < count ? _topShot + 1 : -1;
                DrawPickTop(p);
            }
        }
        else if (has(in.pressed, InputKey::X))
        {
            const char* p = PickSelectedPath(selected, sizeof(selected));
            bool isDir = _tab == 0 && pane.list->Count() > 0 && pane.list->At(pane.cursor).dir;
            if (p && !isDir)
            {
                bool wasFavorite = false;
                if (_tab == 2)
                    wasFavorite = true;
                else
                {
                    GbaDirList* favs = new GbaDirList();
                    favs->LoadLines(FW_FAVORITES, "gba:", "NOR:");
                    wasFavorite = favs->Find(p) >= 0;
                    delete favs;
                }
                Busy(T("Saving the favourites", "正在存收藏"), nullptr);
                if (ToggleFavorite(p))
                {
                    if (_tab == 2)
                        LoadLines(2);
                    Busy(wasFavorite ? T("Taken out of the favourites", "已经从收藏去掉")
                                     : T("Added to the favourites", "已经加入收藏"), nullptr);
                    for (int f = 0; f < 40; f++)
                        VBlank::Wait();
                }
                redraw = true;
            }
        }
        else
        {
            bool open = false;
            bool launch = has(in.pressed, InputKey::Start) || (in.penDown && footerRight(in.x, in.y));
            bool moved;
            if (_tab == 0)
                moved = HandleListInput(in, pane.cursor, pane.scroll, pane.list->Count(), open);
            else
                moved = HandleListInput(in, _lineCursor, _lineScroll, _lines->Count(), open);
            if (moved)
            {
                _topShot = -1;
                redraw = true;
            }
            if (open || launch)
            {
                if (_tab == 0 && pane.list->Count() > 0 && pane.list->At(pane.cursor).dir)
                {
                    if (open)
                    {
                        EnterSelected(pane, kGameExtensions);
                        redraw = true;
                    }
                }
                else
                {
                    const char* p = PickSelectedPath(selected, sizeof(selected));
                    if (p)
                    {
                        if (!gbaPath_exists(p))
                        {
                            Alert(T("Not on the card any more", "卡上已经没有这个文件"), p);
                            redraw = true;
                        }
                        else
                        {
                            mini_snprintf(path, pathSize, "%s", p);
                            return launch ? PICK_LAUNCH : PICK_CHOSEN;
                        }
                    }
                }
            }
        }
        if (redraw)
        {
            DrawPick();
            topDelay = 6;
        }
    }
}
