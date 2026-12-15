#include "common.h"
#include <string.h>
#include "core/mini-printf.h"
#include "UiDialogs.h"

namespace ui
{

// ---------------------------------------------------------------------------
// The page behind a dialog: darkened once, copied back every frame. Dialogs
// can open over dialogs (a question over a progress panel), so a few levels.

#define BACKDROP_LEVELS 3
static UiCanvas* sBackdrop[BACKDROP_LEVELS];
static int sDepth = 0;

static UiCanvas& pushBackdrop()
{
    CoverPage();
    int level = sDepth < BACKDROP_LEVELS ? sDepth : BACKDROP_LEVELS - 1;
    if (level == 0)
        sBackdrop[0] = &Scratch();
    else if (!sBackdrop[level])
        sBackdrop[level] = new UiCanvas();
    sBackdrop[level]->DimFrom(Bottom(), 18);
    sDepth++;
    return *sBackdrop[level];
}

static UiCanvas& topBackdrop()
{
    int level = sDepth - 1;
    if (level < 0) level = 0;
    if (level >= BACKDROP_LEVELS) level = BACKDROP_LEVELS - 1;
    return *sBackdrop[level];
}

static void popBackdrop(bool restore)
{
    if (sDepth <= 0)
        return;
    // the page as it was, undimmed, is gone: the caller redraws it; until then
    // the dimmed picture stays (a dialog over a dialog gets its own back)
    (void)restore;
    sDepth--;
}

static int sPanelDepth = -1; // the busy / progress panel's backdrop level, -1 none

// the intro: the card rises and fades in over a few frames
#define INTRO_FRAMES 6

static int introOffset(int frame)
{
    if (frame >= INTRO_FRAMES)
        return 0;
    int left = INTRO_FRAMES - frame;
    return left * left * 14 / (INTRO_FRAMES * INTRO_FRAMES);
}

static int introAlpha(int frame)
{
    return frame >= INTRO_FRAMES ? 32 : 8 + frame * 24 / INTRO_FRAMES;
}

static void dialogCard(UiCanvas& c, int x, int y, int w, int h, int alpha)
{
    if (alpha >= 32)
        c.Shadow(x, y, w, h, 10, 14);
    c.RoundRect(x, y, w, h, 10, gTheme.surfaceHi, alpha);
    c.RoundRectStroke(x, y, w, h, 10, gTheme.line, alpha);
}

/// @brief A button with an optional key glyph; focused: a ring around it.
static void button(UiCanvas& c, int x, int y, int w, int h, const char* label, const char* keyName,
    u16 back, u16 fore, bool focused, bool pressed)
{
    const Theme& t = gTheme;
    if (focused)
        c.RoundRectStroke(x - 2, y - 2, w + 4, h + 4, h / 2 + 2, t.text, 26);
    c.RoundRect(x, y, w, h, h / 2, pressed ? uiBlend(back, 0x8000, 8) : back);
    int labelW = TextWidth(Font::Body, label);
    int glyphW = keyName ? KeyGlyphWidth(keyName) + 4 : 0;
    int left = x + (w - labelW - glyphW) / 2;
    if (keyName)
        left += KeyGlyph(c, keyName, left, y + (h - 13) / 2, uiBlend(back, fore, 12), back) + 4;
    Text(c, Font::Body, left, y + (h - 14) / 2, label, fore, w - 8);
}

// ---------------------------------------------------------------------------
// Confirm

struct ConfirmLayout
{
    int x, y, w, h;
    int lines;
    char text[3][128];
    int buttonY, noX, yesX, buttonW;
};

static void layoutConfirm(ConfirmLayout& l, const char* detail)
{
    l.w = 228;
    l.x = (256 - l.w) / 2;
    l.lines = detail && *detail ? Wrap(Font::Body, detail, l.text, 3, l.w - 28) : 0;
    l.h = 16 + 16 + (l.lines ? 6 + l.lines * 15 : 0) + 14 + 26 + 14;
    l.y = (HINT_Y + 10 - l.h) / 2;
    if (l.y < 10) l.y = 10;
    l.buttonW = 96;
    l.buttonY = l.y + l.h - 14 - 26;
    l.noX = l.x + 14;
    l.yesX = l.x + l.w - 14 - l.buttonW;
}

static void drawConfirm(UiCanvas& c, const ConfirmLayout& l, const char* title, const char* yes, const char* no,
    bool danger, int focus, int frame)
{
    const Theme& t = gTheme;
    int y = l.y + introOffset(frame);
    int alpha = introAlpha(frame);
    dialogCard(c, l.x, y, l.w, l.h, alpha);
    if (alpha < 32)
        return;
    Text(c, Font::Title, 128, y + 14, title, t.text, l.w - 24, Align::Center);
    for (int i = 0; i < l.lines; i++)
        Text(c, Font::Body, 128, y + 36 + i * 15, l.text[i], t.text2, l.w - 24, Align::Center);
    const Input& in = In();
    int by = l.buttonY + (y - l.y);
    bool pressNo = in.touching && HitTest(in.x, in.y, l.noX, by, l.buttonW, 26);
    bool pressYes = in.touching && HitTest(in.x, in.y, l.yesX, by, l.buttonW, 26);
    // only the focused button is filled, so that it is clear which one A
    // presses (a red "delete" that only looked chosen was pressed as "no")
    u16 yesColor = danger ? t.danger : t.accent;
    if (focus == 0)
    {
        button(c, l.noX, by, l.buttonW, 26, no, "A", uiBlend(t.surfaceHi, t.text, 12), t.text, true, pressNo);
        button(c, l.yesX, by, l.buttonW, 26, yes, nullptr, t.surface, yesColor, false, pressYes);
    }
    else
    {
        button(c, l.noX, by, l.buttonW, 26, no, "B", t.surface, t.text2, false, pressNo);
        button(c, l.yesX, by, l.buttonW, 26, yes, "A", yesColor,
            danger ? UiRgb(31, 31, 31) : t.onAccent, true, pressYes);
    }
}

void DrawConfirmFrame(const char* title, const char* detail, const char* yes, const char* no, bool danger, int focus)
{
    ConfirmLayout l;
    layoutConfirm(l, detail);
    UiCanvas& c = Bottom();
    c.DimFrom(c, 18);
    drawConfirm(c, l, title, yes, no, danger, focus, INTRO_FRAMES);
    Invalidate(false);
}

bool Confirm(const char* title, const char* detail, const char* yes, const char* no, bool danger)
{
    ConfirmLayout l;
    layoutConfirm(l, detail);
    UiCanvas& back = pushBackdrop();
    UiCanvas& c = Bottom();
    int focus = 0; // "no" first
    int frame = 0;
    bool redraw = true;
    int result = -1;
    Play(danger ? Sfx::Error : Sfx::Open);
    SyncInput();
    while (result < 0)
    {
        if (redraw || frame <= INTRO_FRAMES)
        {
            c.CopyFrom(back);
            drawConfirm(c, l, title, yes, no, danger, focus, frame);
            Invalidate(false);
            redraw = false;
        }
        Frame();
        frame++;
        const Input& in = In();
        if (Repeat(key::Left) || Repeat(key::Right))
        {
            focus ^= 1;
            Play(Sfx::Move);
            redraw = true;
        }
        else if (Pressed(key::A))
            result = focus;
        else if (Pressed(key::B))
            result = 0;
        if (in.penDown || in.penUp)
            redraw = true;
        if (in.penUp && frame > INTRO_FRAMES)
        {
            if (HitTest(in.downX, in.downY, l.noX, l.buttonY, l.buttonW, 26))
                result = 0;
            else if (HitTest(in.downX, in.downY, l.yesX, l.buttonY, l.buttonW, 26))
                result = 1;
        }
    }
    Play(result ? Sfx::Select : Sfx::Back);
    c.CopyFrom(back);
    popBackdrop(true);
    SyncInput();
    return result == 1;
}

// ---------------------------------------------------------------------------
// The sheet of choices

struct SheetLayout
{
    int x, y, w, h, rowH, rowsY;
};

static void layoutSheet(SheetLayout& l, int count)
{
    l.x = 6;
    l.w = 244;
    l.rowH = count * 24 <= 140 ? 24 : 140 / count;
    l.h = 26 + count * l.rowH + 8;
    l.y = 192 - l.h;
    l.rowsY = l.y + 24;
}

static void drawSheet(UiCanvas& c, const SheetLayout& l, const char* title, const SheetItem* items, int count,
    int highlightY, int selected, int frame)
{
    const Theme& t = gTheme;
    // slides up from below the screen
    int off = frame >= INTRO_FRAMES ? 0 : (INTRO_FRAMES - frame) * (INTRO_FRAMES - frame) * l.h / (INTRO_FRAMES * INTRO_FRAMES);
    int y = l.y + off;
    c.Shadow(l.x, y, l.w, l.h + 12, 12, 16);
    c.RoundRect(l.x, y, l.w, l.h + 12, 12, t.surfaceHi);
    c.RoundRect(128 - 14, y + 5, 28, 3, 1, t.line);
    Text(c, Font::Body, l.x + 14, y + 8, title, t.text2, l.w - 28);
    int rowsY = l.rowsY + off;
    Highlight(c, l.x + 6, highlightY + off, l.w - 12, l.rowH - 2, 7);
    for (int i = 0; i < count; i++)
    {
        int ry = rowsY + i * l.rowH;
        const SheetItem& item = items[i];
        u16 color = item.disabled ? t.text3 : item.danger ? t.danger : (i == selected ? t.text : t.text2);
        u16 iconColor = item.disabled ? t.text3 : item.danger ? t.danger : t.accent;
        int textY = ry + (l.rowH - 2 - 14) / 2;
        Icon(c, item.icon, 16, l.x + 14, ry + (l.rowH - 2 - 16) / 2, iconColor);
        Text(c, Font::Body, l.x + 38, textY, item.label, color, l.w - 52);
    }
}

void DrawSheetFrame(const char* title, const SheetItem* items, int count, int selected)
{
    SheetLayout l;
    layoutSheet(l, count);
    UiCanvas& c = Bottom();
    c.DimFrom(c, 18);
    drawSheet(c, l, title, items, count, l.rowsY + selected * l.rowH, selected, INTRO_FRAMES);
    Invalidate(false);
}

int Choose(const char* title, const SheetItem* items, int count, int selected)
{
    if (count <= 0)
        return -1;
    SheetLayout l;
    layoutSheet(l, count);
    UiCanvas& back = pushBackdrop();
    UiCanvas& c = Bottom();
    if (selected < 0 || selected >= count || items[selected].disabled)
        selected = 0;
    int highlight16 = (l.rowsY + selected * l.rowH) << 4;
    int frame = 0;
    int result = -2;
    bool redraw = true;
    Play(Sfx::Open);
    SyncInput();
    while (result == -2)
    {
        int target16 = (l.rowsY + selected * l.rowH) << 4;
        int eased = Ease(highlight16, target16, 4);
        if (eased != highlight16)
        {
            highlight16 = eased;
            redraw = true;
        }
        if (redraw || frame <= INTRO_FRAMES)
        {
            c.CopyFrom(back);
            drawSheet(c, l, title, items, count, Px(highlight16), selected, frame);
            Invalidate(false);
            redraw = false;
        }
        Frame();
        frame++;
        const Input& in = In();
        int before = selected;
        if (Repeat(key::Up))
        {
            do selected = (selected + count - 1) % count; while (items[selected].disabled && selected != before);
        }
        else if (Repeat(key::Down))
        {
            do selected = (selected + 1) % count; while (items[selected].disabled && selected != before);
        }
        else if (Pressed(key::A) && !items[selected].disabled)
            result = selected;
        else if (Pressed(key::B))
            result = -1;
        if (selected != before)
        {
            Play(Sfx::Move);
            redraw = true;
        }
        if (in.penDown && frame > 2)
        {
            if (in.y < l.y)
                result = -1; // touching above the sheet closes it
            else
            {
                int i = (in.y - l.rowsY) / l.rowH;
                if (in.y >= l.rowsY && i >= 0 && i < count && !items[i].disabled)
                {
                    selected = i;
                    highlight16 = (l.rowsY + i * l.rowH) << 4;
                    c.CopyFrom(back);
                    drawSheet(c, l, title, items, count, Px(highlight16), selected, INTRO_FRAMES);
                    Invalidate(false);
                    Frame(); // shows the touched row before it closes
                    result = i;
                }
            }
        }
    }
    Play(result >= 0 ? Sfx::Select : Sfx::Back);
    c.CopyFrom(back);
    popBackdrop(true);
    SyncInput();
    return result;
}

// ---------------------------------------------------------------------------
// Alert

struct AlertLayout
{
    int x, y, w, h, lines, buttonY;
    char text[6][128];
};

static void layoutAlert(AlertLayout& l, const char* detail)
{
    l.w = 228;
    l.x = (256 - l.w) / 2;
    l.lines = detail && *detail ? Wrap(Font::Body, detail, l.text, 6, l.w - 28) : 0;
    l.h = 14 + 28 + 8 + 16 + (l.lines ? 4 + l.lines * 15 : 0) + 12 + 26 + 12;
    l.y = (HINT_Y + 10 - l.h) / 2;
    if (l.y < 4) l.y = 4;
    l.buttonY = l.y + l.h - 12 - 26;
}

static void drawAlert(UiCanvas& c, const AlertLayout& l, const char* title, AlertKind kind, int frame)
{
    const Theme& t = gTheme;
    int y = l.y + introOffset(frame);
    int alpha = introAlpha(frame);
    dialogCard(c, l.x, y, l.w, l.h, alpha);
    if (alpha < 32)
        return;
    u16 color = kind == AlertKind::Done ? t.good : kind == AlertKind::Warning ? t.warn
        : kind == AlertKind::Error ? t.danger : t.accent;
    UiIcon icon = kind == AlertKind::Done ? UiIcon::Check : kind == AlertKind::Info ? UiIcon::Info : UiIcon::Warning;
    c.Circle(128, y + 28, 14, color, 8);
    Icon(c, icon, 16, 120, y + 20, color);
    Text(c, Font::Title, 128, y + 50, title, t.text, l.w - 24, Align::Center);
    for (int i = 0; i < l.lines; i++)
        Text(c, Font::Body, 128, y + 70 + i * 15, l.text[i], t.text2, l.w - 24, Align::Center);
    const Input& in = In();
    int by = l.buttonY + (y - l.y);
    bool pressed = in.touching && HitTest(in.x, in.y, l.x + 50, by, l.w - 100, 26);
    button(c, l.x + 50, by, l.w - 100, 26, T("OK", "好"), "A", t.accent, t.onAccent, false, pressed);
}

void DrawAlertFrame(const char* title, const char* detail, AlertKind kind)
{
    AlertLayout l;
    layoutAlert(l, detail);
    UiCanvas& c = Bottom();
    c.DimFrom(c, 18);
    drawAlert(c, l, title, kind, INTRO_FRAMES);
    Invalidate(false);
}

void Alert(const char* title, const char* detail, AlertKind kind)
{
    static AlertLayout l; // (six lines of text: not on the small stack)
    layoutAlert(l, detail);
    // a busy or progress panel under it goes: the alert replaces it
    UiCanvas& back = sPanelDepth >= 0 && sDepth == sPanelDepth + 1 ? topBackdrop() : pushBackdrop();
    bool pushed = !(sPanelDepth >= 0 && sDepth == sPanelDepth + 1);
    UiCanvas& c = Bottom();
    Play(kind == AlertKind::Error || kind == AlertKind::Warning ? Sfx::Error : Sfx::Open);
    SyncInput();
    int frame = 0;
    bool redraw = true;
    while (true)
    {
        if (redraw || frame <= INTRO_FRAMES)
        {
            c.CopyFrom(back);
            drawAlert(c, l, title, kind, frame);
            Invalidate(false);
            redraw = false;
        }
        Frame();
        frame++;
        const Input& in = In();
        if (Pressed(key::A) || Pressed(key::B) || Pressed(key::Start))
            break;
        if (in.penDown)
            redraw = true;
        if (in.penUp && frame > INTRO_FRAMES)
            break;
    }
    Play(Sfx::Select);
    c.CopyFrom(back);
    if (pushed)
        popBackdrop(true);
    SyncInput();
}

// ---------------------------------------------------------------------------
// Busy and progress panels

static int sProgressFrame;

static UiCanvas& panelBackdrop()
{
    if (sPanelDepth < 0 || sDepth != sPanelDepth + 1)
    {
        pushBackdrop();
        sPanelDepth = sDepth - 1;
        sProgressFrame = 0;
        Bottom().CopyFrom(topBackdrop()); // the whole page dims once
        Invalidate(false);
    }
    return topBackdrop();
}

void Busy(const char* title, const char* detail)
{
    UiCanvas& back = panelBackdrop();
    UiCanvas& c = Bottom();
    const Theme& t = gTheme;
    int w = 200, h = detail ? 64 : 48;
    int x = (256 - w) / 2, y = (HINT_Y - h) / 2 + 4;
    c.CopyRect(back, 0, y - 8, 256, h + 16);
    dialogCard(c, x, y, w, h, 32);
    Spinner(c, x + 26, y + h / 2, t.accent);
    Text(c, Font::Body, x + 46, y + (detail ? 15 : 17), title, t.text, w - 56);
    if (detail)
        Text(c, Font::Body, x + 46, y + 34, detail, t.text3, w - 56);
    Invalidate(false, y - 8, h + 16);
    Present();
}

void EndPanel()
{
    if (sPanelDepth < 0)
        return;
    while (sDepth > sPanelDepth)
        popBackdrop(true);
    Bottom().CopyFrom(*sBackdrop[sPanelDepth < BACKDROP_LEVELS ? sPanelDepth : BACKDROP_LEVELS - 1]);
    sPanelDepth = -1;
}

static bool sCancelLatch;

bool CancelPressed()
{
    Poll();
    if (Pressed(key::B))
        sCancelLatch = true;
    bool pressed = sCancelLatch;
    sCancelLatch = false;
    return pressed;
}

void Progress(const char* operation, const char* name, u32 done, u32 total, int item, int items, bool cancellable)
{
    UiCanvas& back = panelBackdrop();
    UiCanvas& c = Bottom();
    const Theme& t = gTheme;
    int w = 228, h = 92;
    int x = (256 - w) / 2, y = (HINT_Y - h) / 2 + 4;
    c.CopyRect(back, 0, y - 8, 256, h + 16);
    dialogCard(c, x, y, w, h, 32);
    char line[96];
    Text(c, Font::Title, x + 14, y + 10, operation, t.text, 150);
    if (items > 1)
    {
        mini_snprintf(line, sizeof(line), "%d / %d", item + 1, items);
        Text(c, Font::Body, x + w - 14, y + 11, line, t.text2, 70, Align::Right);
    }
    if (name)
        TextTail(c, Font::Body, x + 14, y + 31, name, t.text2, w - 28);
    ProgressBar(c, x + 14, y + 52, w - 28, 6, done, total);
    if (total > 1)
    {
        char a[16], b[16];
        auto size = [] (char* dst, int n, u32 bytes)
        {
            if (bytes < 1024) mini_snprintf(dst, n, "%u B", (unsigned)bytes);
            else if (bytes < 1024 * 1024) mini_snprintf(dst, n, "%u.%u K", (unsigned)(bytes >> 10), (unsigned)((bytes & 1023) * 10 >> 10));
            else mini_snprintf(dst, n, "%u.%u M", (unsigned)(bytes >> 20), (unsigned)(((bytes >> 10) & 1023) * 10 >> 10));
        };
        size(a, sizeof(a), done);
        size(b, sizeof(b), total);
        mini_snprintf(line, sizeof(line), "%s / %s", a, b);
        Text(c, Font::Body, x + 14, y + 66, line, t.text3, 130);
    }
    if (cancellable)
    {
        int gx = x + w - 14 - TextWidth(Font::Body, T("Stop", "停止")) - KeyGlyphWidth("B") - 4;
        gx += KeyGlyph(c, "B", gx, y + 67, t.text3, t.surfaceHi) + 4;
        Text(c, Font::Body, gx, y + 66, T("Stop", "停止"), t.text3);
    }
    Invalidate(false, y - 8, h + 16);
    Present();
    sProgressFrame++;
}

// ---------------------------------------------------------------------------
// The keyboard: ten keys a row, then Shift, Space, Delete, Cancel and OK

static const char* const kKeyRows[2][4] =
{
    { "1234567890", "qwertyuiop", "asdfghjkl-", "zxcvbnm_.(" },
    { "!#$%&'@+=)", "QWERTYUIOP", "ASDFGHJKL~", "ZXCVBNM,;[" }
};
#define KEY_W   24
#define KEY_H   23
#define KEYS_X  8
#define KEYS_Y  54

static void keyRect(int row, int col, int& x, int& y, int& w, int& h)
{
    y = KEYS_Y + row * KEY_H;
    h = KEY_H - 3;
    if (row < 4)
    {
        x = KEYS_X + col * KEY_W;
        w = KEY_W - 3;
    }
    else
    {
        x = KEYS_X + col * 48;
        w = 45;
    }
}

static void drawKeyboard(UiCanvas& c, const char* title, const char* text, int row, int col, bool shift,
    int hx16, int hy16, int hw16)
{
    const Theme& t = gTheme;
    Background(c);
    StatusBar(c, UiIcon::Pencil, title);
    // the field, with a blinking caret
    Card(c, 8, 25, 240, 24, 7, t.surfaceHi);
    c.RoundRectStroke(8, 25, 240, 24, 7, t.accent, 20);
    int textW = TextWidth(Font::Body, text);
    int shownW = textW > 222 ? 222 : textW;
    TextTail(c, Font::Body, 16, 30, text, t.text, 222);
    if ((FrameCount() / 30) & 1)
        c.Fill(16 + shownW + 1, 30, 1, 14, t.accent);
    else
        c.Fill(16 + shownW + 1, 30, 1, 14, t.accent, 4);

    const Input& in = In();
    for (int r = 0; r < 5; r++)
    {
        int count = r < 4 ? 10 : 5;
        for (int k = 0; k < count; k++)
        {
            int x, y, w, h;
            keyRect(r, k, x, y, w, h);
            bool down = in.touching && HitTest(in.x, in.y, x, y, w, h);
            bool special = r == 4;
            u16 back = down ? t.line : special ? t.surface : t.surfaceHi;
            if (r == 4 && k == 4)
                back = down ? uiBlend(t.accent, 0x8000, 8) : t.accent;
            c.RoundRect(x, y, w, h, 5, back);
            char label[16];
            u16 color = t.text;
            if (r < 4)
            {
                label[0] = kKeyRows[shift ? 1 : 0][r][k];
                label[1] = 0;
            }
            else
            {
                const char* special5[5] = { shift ? T("abc", "小写") : T("ABC", "大写"),
                    T("Space", "空格"), T("Del", "删字"), T("Cancel", "取消"), T("OK", "好") };
                mini_snprintf(label, sizeof(label), "%s", special5[k]);
                color = k == 4 ? t.onAccent : t.text2;
            }
            Text(c, Font::Body, x + w / 2, y + (h - 14) / 2, label, color, w - 2, Align::Center);
        }
    }
    // the cursor
    c.RoundRectStroke(Px(hx16) - 1, Px(hy16) - 1, Px(hw16) + 2, KEY_H - 1, 6, t.accent);
    c.RoundRectStroke(Px(hx16) - 2, Px(hy16) - 2, Px(hw16) + 4, KEY_H + 1, 7, t.accent, 12);

    Hint hints[] = {
        { "B", T("Delete", "删字"), 1, false, false },
        { "X", T("Case", "大小写"), 2, false, false },
        { "Y", T("Cancel", "取消"), 3, false, false },
        { "START", T("OK", "确定"), 4, true, true } };
    HintBar(c, hints, 4);
}

void DrawKeyboardFrame(const char* title, const char* text, int row, int col, bool shift)
{
    int x, y, w, h;
    keyRect(row, col, x, y, w, h);
    drawKeyboard(Bottom(), title, text, row, col, shift, x << 4, y << 4, w << 4);
    Invalidate(false);
}

bool EditText(const char* title, char* text, int textSize)
{
    int row = 1, col = 0;
    bool shift = false;
    char edit[256];
    mini_snprintf(edit, sizeof(edit), "%s", text);
    int maxLength = textSize - 1 < (int)sizeof(edit) - 1 ? textSize - 1 : (int)sizeof(edit) - 1;
    if (maxLength > 200)
        maxLength = 200; // a name, not a path
    int x, y, w, h;
    keyRect(row, col, x, y, w, h);
    int hx16 = x << 4, hy16 = y << 4, hw16 = w << 4;
    UiCanvas& c = Bottom();
    Transition(1);
    SyncInput();
    bool redraw = true;
    int lastBlink = -1;
    int result = -1;
    while (result < 0)
    {
        keyRect(row, col, x, y, w, h);
        int nx = Ease(hx16, x << 4, 4), ny = Ease(hy16, y << 4, 4), nw = Ease(hw16, w << 4, 4);
        if (nx != hx16 || ny != hy16 || nw != hw16)
        {
            hx16 = nx;
            hy16 = ny;
            hw16 = nw;
            redraw = true;
        }
        int blink = (FrameCount() / 30) & 1;
        if (redraw || blink != lastBlink)
        {
            drawKeyboard(c, title, edit, row, col, shift, hx16, hy16, hw16);
            Invalidate(false);
            redraw = false;
            lastBlink = blink;
        }
        Frame();
        const Input& in = In();
        int press = -1; // 0..39 a character, 40.. the specials
        int oldRow = row, oldCol = col;
        if (Repeat(key::Up))
            row = (row + 4) % 5;
        else if (Repeat(key::Down))
            row = (row + 1) % 5;
        else if (Repeat(key::Left))
            col = (col + (row < 4 ? 9 : 4)) % (row < 4 ? 10 : 5);
        else if (Repeat(key::Right))
            col = (col + 1) % (row < 4 ? 10 : 5);
        // between the long bottom keys and the rows above: keep the place
        if (row != oldRow)
        {
            if (oldRow == 4 && row != 4)
                col = col * 2;
            else if (row == 4 && oldRow != 4)
                col = col / 2;
        }
        if (row == 4 && col > 4)
            col = 4;
        if (row != oldRow || col != oldCol)
        {
            Play(Sfx::Move);
            redraw = true;
        }
        if (Pressed(key::A))
            press = row < 4 ? row * 10 + col : 40 + col;
        else if (Repeat(key::B))
            press = 42;
        else if (Pressed(key::X))
            press = 40;
        else if (Pressed(key::Start))
            press = 44;
        else if (Pressed(key::Y))
            press = 43;
        if (in.penDown)
        {
            redraw = true;
            int hint = -1;
            Hint hints[] = {
                { "B", T("Delete", "删字"), 1, false, false },
                { "X", T("Case", "大小写"), 2, false, false },
                { "Y", T("Cancel", "取消"), 3, false, false },
                { "START", T("OK", "确定"), 4, true, true } };
            hint = HintTapped(hints, 4);
            if (hint == 1) press = 42;
            else if (hint == 2) press = 40;
            else if (hint == 3) press = 43;
            else if (hint == 4) press = 44;
            for (int r = 0; r < 5 && press < 0; r++)
            {
                for (int k = 0; k < (r < 4 ? 10 : 5); k++)
                {
                    keyRect(r, k, x, y, w, h);
                    if (HitTest(in.x, in.y, x - 1, y - 1, w + 3, h + 3))
                    {
                        row = r;
                        col = k;
                        press = r < 4 ? r * 10 + k : 40 + k;
                        break;
                    }
                }
            }
        }
        if (in.penUp)
            redraw = true;
        if (press < 0)
            continue;
        redraw = true;
        int length = strlen(edit);
        if (press < 40)
        {
            if (length < maxLength)
            {
                edit[length] = kKeyRows[shift ? 1 : 0][press / 10][press % 10];
                edit[length + 1] = 0;
                Play(Sfx::Toggle);
            }
            else
                Play(Sfx::Error);
        }
        else if (press == 40)
        {
            shift = !shift;
            Play(Sfx::Tab);
        }
        else if (press == 41)
        {
            if (length < maxLength)
            {
                edit[length] = ' ';
                edit[length + 1] = 0;
                Play(Sfx::Toggle);
            }
        }
        else if (press == 42)
        {
            // one whole character, also a Chinese one
            while (length > 0 && ((u8)edit[length - 1] & 0xC0) == 0x80)
                length--;
            if (length > 0)
            {
                length--;
                Play(Sfx::Back);
            }
            edit[length] = 0;
        }
        else if (press == 43)
            result = 0;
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
            {
                Play(Sfx::Error);
                continue;
            }
            mini_snprintf(text, textSize, "%s", start);
            result = 1;
        }
    }
    Play(result ? Sfx::Select : Sfx::Back);
    SyncInput();
    return result == 1;
}

} // namespace ui
