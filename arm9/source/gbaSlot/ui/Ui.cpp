#include <malloc.h>
#include "common.h"
#include <string.h>
#include <stdlib.h>
#include "core/mini-printf.h"
#include "../GbaText.h"
#include "Ui.h"
#include "gui/input/KeyRepeat.h"

#ifndef UI_HOST
#include <nds/arm9/cache.h>
#include <libtwl/dma/dmaNitro.h>
#include <libtwl/ipc/ipcFifoSystem.h>
#include <../../libtwl7/include/libtwl/sound/soundChannel.h>
#include "ipcChannels.h"
#include "soundIpcCommand.h"
#include "gui/input/PadInputSource.h"
#include "gui/input/TouchInputSource.h"
#include "VBlank.h"
#include "rtcIpc.h"
#include "core/TickCounter.h"
#define REG_MASTER_BRIGHT_A (*(vu16*)0x0400006C)
#define REG_MASTER_BRIGHT_B (*(vu16*)0x0400106C)
#else
// the host build that renders the pages to pictures
void uiHost_waitFrame();
u16 uiHost_keys();
bool uiHost_touch(int& x, int& y);
void uiHost_present(bool top, const u16* pixels);
void uiHost_clock(int& hour, int& minute);
void uiHost_brightness(int level);
void uiHost_bottomOffset(int x);
void uiHost_bottomBrightness(int level);
void uiHost_sound(const s8* samples, int length, int rate);
#endif

#include "UiAssets.inc"

namespace ui
{

Theme gTheme;

static const nft2_header_t* sFonts[3];
static bool sZh;
static UiCanvas* sTop;
static UiCanvas* sBottom;
static UiCanvas* sScratch;
static UiCanvas* sBackground;
static u32 sFrame;
static int sDirty[2][2]; // per screen: first and last row + 1 (0, 0: clean)

static Input sIn;
static u16 sPrevKeys;
static int sKeyHeld;
static bool sPen;        // debounced
static int sPenOff;

static bool sSounds = true;
static int (*sBattery)() = nullptr;
static char sClock[8] = "--:--";
static u32 sClockFrame = 0xFFFFFFFF;

static void initCursor();
static void refreshStatus();

static char sToast[96];
static bool sToastWarn;
static int sToastFrames;
static int sToastDrawn; // how far up the toast was drawn, 0: not drawn

// ---------------------------------------------------------------------------
// Setup

void Init(const nft2_header_t* body, const nft2_header_t* title, const nft2_header_t* small,
    u16 accent, bool chinese)
{
    sFonts[0] = body;
    sFonts[1] = title;
    sFonts[2] = small ? small : body;
    sZh = chinese;

    Theme& t = gTheme;
    t.bgTop = UiRgb(4, 5, 8);
    t.bgBottom = UiRgb(1, 2, 3);
    t.surface = UiRgb(6, 7, 10);
    t.surfaceHi = UiRgb(9, 10, 14);
    t.line = UiRgb(11, 12, 16);
    t.text = UiRgb(30, 30, 31);
    t.text2 = UiRgb(20, 21, 24);
    t.text3 = UiRgb(12, 13, 16);
    t.accent = accent | 0x8000;
    t.accentDeep = uiBlend(UiRgb(4, 5, 8), accent, 12);
    // dark text on a light accent, white on a dark one
    int luma = (accent & 31) * 3 + ((accent >> 5) & 31) * 6 + ((accent >> 10) & 31);
    t.onAccent = luma > 180 ? UiRgb(2, 2, 3) : UiRgb(31, 31, 31);
    t.danger = UiRgb(31, 10, 9);
    t.warn = UiRgb(31, 23, 7);
    t.good = UiRgb(10, 27, 14);

    if (!sTop)
    {
        sTop = new UiCanvas();
        sBottom = new UiCanvas();
        sScratch = new UiCanvas();
        sBackground = new UiCanvas();
    }
    // a dark gradient with a hint of the accent at the top
    sBackground->GradientV(0, 0, 256, 192, uiBlend(t.bgTop, t.accent, 2), t.bgBottom);
    sTop->CopyFrom(*sBackground);
    sBottom->CopyFrom(*sBackground);
    Invalidate(true);
    Invalidate(false);
    initCursor();
    SyncInput();
}

void UseColors(u16 fg, u16 bg, u16 ft, u16 hi, u16 hiBlend, u16 sh)
{
    // the launcher's classic theme (the same six colours SuperFW has), so the dialogs of the GBA slot jobs
    // look like the page they came from
    (void)hi;
    Theme& t = gTheme;
    t.bgTop = uiBlend(bg, fg, 5);
    t.bgBottom = bg | 0x8000;
    t.surface = uiBlend(bg, fg, 12);
    t.surfaceHi = uiBlend(bg, fg, 20);
    t.line = fg | 0x8000;
    t.text = ft | 0x8000;
    t.text2 = uiBlend(ft, sh, 14);
    t.text3 = sh | 0x8000;
    t.accent = hiBlend | 0x8000;
    t.accentDeep = uiBlend(hiBlend, 0, 10);
    int luma = (hiBlend & 31) * 3 + ((hiBlend >> 5) & 31) * 6 + ((hiBlend >> 10) & 31);
    t.onAccent = luma > 180 ? UiRgb(2, 2, 3) : UiRgb(31, 31, 31);
    sBackground->GradientV(0, 0, 256, 192, uiBlend(t.bgTop, t.accent, 2), t.bgBottom);
    sTop->CopyFrom(*sBackground);
    sBottom->CopyFrom(*sBackground);
    Invalidate(true);
    Invalidate(false);
    initCursor();
}

UiCanvas& Top() { return *sTop; }
UiCanvas& Bottom() { return *sBottom; }
UiCanvas& Scratch() { return *sScratch; }
bool Chinese() { return sZh; }
const char* T(const char* en, const char* zh) { return sZh ? zh : en; }
u32 FrameCount() { return sFrame; }

// ---------------------------------------------------------------------------
// Frames

void Invalidate(bool top, int y, int h)
{
    int* d = sDirty[top ? 1 : 0];
    if (y < 0) { h += y; y = 0; }
    if (y + h > 192) h = 192 - y;
    if (h <= 0)
        return;
    if (d[1] <= d[0])
    {
        d[0] = y;
        d[1] = y + h;
        return;
    }
    if (y < d[0]) d[0] = y;
    if (y + h > d[1]) d[1] = y + h;
}

// ---------------------------------------------------------------------------
// The cursor: sprites of the 2D engine over the page picture. Moving it only
// writes the sprite table at the vertical blank; the page isn't redrawn. Its
// shape (two sets of 4 bit sprites: a see-through fill and an edge) is drawn
// into the sprite memory only when its size changes, into the half that
// isn't shown.

#define CUR_MAX_W   256
#define CUR_MAX_H   64
#define CUR_CHUNKS  4                       // 64 pixels wide each
#define CUR_CHUNK_BYTES 2048                // 64 x 64 at 4 bits
#define CUR_SET_BYTES (CUR_CHUNKS * CUR_CHUNK_BYTES)
#define CUR_BUF_BYTES (2 * CUR_SET_BYTES)   // fill, edge
// The frame meter (bottom centre: the busiest frame's work in ms over the last
// second, and the frames missed): a tuning aid, off in releases
#ifndef UI_FRAME_METER
#define UI_FRAME_METER 0
#endif
#define METER_OFFSET  (2 * CUR_BUF_BYTES)   // after the two halves
#define OAM_METER   0
#define OAM_EDGE    1
#define OAM_FILL    (1 + CUR_CHUNKS)
#define OAM_USED    (1 + 2 * CUR_CHUNKS)
#define METER_X     112
#define METER_Y     184

struct CursorShape { int w, h, r; };
struct CursorState { int x, y, w, h, r, clipY, clipH; bool visible; };

static CursorState sCur;           // where the pages want it
static CursorShape sShape[2];      // what each half of the sprite memory holds
static int sShapeShown = -1;       // the half the sprite table shows
static int sShapeWanted = -1;      // the half the next frame shows
static int sBgOffset;              // the transition's slide of the page
static bool sCursorChanged = true;
static u32 sStage[2][CUR_CHUNKS][CUR_CHUNK_BYTES / 4]; // [fill, edge][chunk]

#ifndef UI_HOST
#define OBJ_VRAM   ((vu32*)0x06400000)
#define OAM        ((vu16*)0x07000000)
#define REG_WIN0H  (*(vu16*)0x04000040)
#define REG_WIN1H  (*(vu16*)0x04000042)
#define REG_WIN0V  (*(vu16*)0x04000044)
#define REG_WIN1V  (*(vu16*)0x04000046)
#define REG_WININ  (*(vu16*)0x04000048)
#define REG_WINOUT (*(vu16*)0x0400004A)
#define REG_BLDCNT (*(vu16*)0x04000050)
#define REG_BLDALPHA (*(vu16*)0x04000052)
#define OBJ_PALETTE ((vu16*)0x05000200)
#endif

static inline void stagePixel(int set, int x, int y, u32 v)
{
    u32* row = sStage[set][x >> 6] + (((y >> 3) * 8 + ((x & 63) >> 3)) * 8 + (y & 7));
    *row |= v << ((x & 7) * 4);
}

static void stageSpan(int set, int y, int a, int b, u32 v)
{
    if (a < 0) a = 0;
    if (b > CUR_MAX_W) b = CUR_MAX_W;
    while (a < b && (a & 7))
        stagePixel(set, a++, y, v);
    while (a + 8 <= b)
    {
        sStage[set][a >> 6][((y >> 3) * 8 + ((a & 63) >> 3)) * 8 + (y & 7)] = v * 0x11111111;
        a += 8;
    }
    while (a < b)
        stagePixel(set, a++, y, v);
}

static int clampRadius(int w, int h, int r)
{
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r > UI_MAX_RADIUS) r = UI_MAX_RADIUS;
    return r <= 1 ? 0 : r;
}

/// @brief Draws a shape into one half of the sprite memory.
static void buildShape(int half, int w, int h, int r)
{
    memset(sStage, 0, sizeof(sStage));
    r = clampRadius(w, h, r);
    const u8* outer = r ? uiCornerTable(r) : nullptr;
    const u8* inner = r > 1 ? uiCornerTable(r - 1) : nullptr;
    for (int y = 0; y < h; y++)
    {
        // the row of a corner, counted from the nearer edge, or -1
        int j = y < r ? y : y >= h - r ? h - 1 - y : -1;
        if (j < 0)
        {
            stageSpan(0, y, 0, w, 1);
            stagePixel(1, 0, y, 15);
            stagePixel(1, w - 1, y, 15);
            if (r == 0 && (y == 0 || y == h - 1))
                stageSpan(1, y, 0, w, 15);
            continue;
        }
        // the fill: the pixels more than half covered
        int inset = r;
        for (int i = 0; i < r; i++)
            if (outer[j * r + i] >= 16)
            {
                inset = i;
                break;
            }
        stageSpan(0, y, inset, w - inset, 1);
        // the edge: the ring between the outer arc and the arc a pixel in,
        // its coverage as the colour (the palette fades it into the card)
        for (int i = 0; i < r; i++)
        {
            int o = outer[j * r + i];
            int in = (i >= 1 && j >= 1 && inner) ? inner[(j - 1) * (r - 1) + (i - 1)] : 0;
            int v = ((o - in) * 15 + 16) >> 5;
            if (v <= 0)
                continue;
            if (v > 15) v = 15;
            stagePixel(1, i, y, v);
            stagePixel(1, w - 1 - i, y, v);
        }
        if (j == 0)
            stageSpan(1, y, r, w - r, 15);
    }
#ifndef UI_HOST
    int chunks = (w + 63) >> 6;
    int bytes = (h <= 32 ? 1024 : 2048);
    for (int set = 0; set < 2; set++)
        for (int k = 0; k < chunks; k++)
        {
            vu32* dst = OBJ_VRAM + (half * CUR_BUF_BYTES + set * CUR_SET_BYTES + k * CUR_CHUNK_BYTES) / 4;
            const u32* src = sStage[set][k];
            for (int i = 0; i < bytes / 4; i++)
                dst[i] = src[i];
        }
#endif
    sShape[half] = { w, h, r };
}

static bool sameShape(const CursorShape& s, int w, int h, int r)
{
    return s.w == w && s.h == h && s.r == clampRadius(w, h, r);
}

void SetCursor(int x, int y, int w, int h, int r, int clipY, int clipH)
{
    if (w < 2) w = 2;
    if (w > CUR_MAX_W) w = CUR_MAX_W;
    if (h < 2) h = 2;
    if (h > CUR_MAX_H) h = CUR_MAX_H;
    CursorState next = { x, y, w, h, r, clipY, clipH, true };
    if (memcmp(&next, &sCur, sizeof(next)) != 0)
        sCursorChanged = true;
    sCur = next;
    if (sShapeShown >= 0 && sameShape(sShape[sShapeShown], w, h, r))
    {
        sShapeWanted = sShapeShown;
        return;
    }
    int other = sShapeShown >= 0 ? sShapeShown ^ 1 : 0;
    if (!sameShape(sShape[other], w, h, r))
        buildShape(other, w, h, r);
    sShapeWanted = other;
}

#ifndef UI_HOST
static void hideCursorSprites()
{
    for (int i = OAM_EDGE; i < OAM_USED; i++)
        OAM[i * 4] = 0x0200; // not shown
}
#endif

void HideCursor()
{
    if (sCur.visible)
        sCursorChanged = true;
    sCur.visible = false;
#ifndef UI_HOST
    hideCursorSprites();
#endif
}

static void initCursor()
{
    sShape[0] = sShape[1] = { 0, 0, 0 };
    sShapeShown = sShapeWanted = -1;
    sCur.visible = false;
    sCursorChanged = true;
#ifndef UI_HOST
    for (int i = 0; i < 128; i++)
    {
        OAM[i * 4] = 0x0200;
        OAM[i * 4 + 1] = 0;
        OAM[i * 4 + 2] = 0;
    }
    const Theme& t = gTheme;
    // bank 0: the fill; bank 1: the edge, faded into the card by coverage;
    // bank 2: the frame meter
    OBJ_PALETTE[1] = t.accent & 0x7FFF;
    u16 edge = uiBlend(uiBlend(t.surface, t.accent, 9), t.accent, 26);
    for (int v = 1; v < 16; v++)
        OBJ_PALETTE[16 + v] = uiBlend(t.surface, edge, (v * 32 + 7) / 15) & 0x7FFF;
    OBJ_PALETTE[32 + 1] = UiRgb(31, 31, 31) & 0x7FFF;
    OBJ_PALETTE[32 + 2] = UiRgb(1, 1, 2) & 0x7FFF;
    OBJ_PALETTE[32 + 3] = UiRgb(31, 20, 6) & 0x7FFF;
    // the fill is see-through over the page (BG3 and the backdrop)
    REG_BLDCNT = (1 << 11) | (1 << 13);
    REG_BLDALPHA = 5 | (11 << 8);
    // window 0: where the cursor may show; window 1: the meter
    REG_WININ = 0x3F | (0x3F << 8);
    REG_WINOUT = 0x08 | 0x20;
    REG_WIN0H = 255;
    REG_WIN0V = 192;
    REG_WIN1H = (METER_X << 8) | (METER_X + 32);
    REG_WIN1V = (METER_Y << 8) | (METER_Y + 8);
    // bitmap BG3, sprites with 1D tiles in steps of 64 bytes, both windows
    *(vu32*)0x04000000 = 0x10000 | 5 | (1 << 11) | (1 << 12) | (1 << 4) | (1 << 20) | (1 << 13)
        | (UI_FRAME_METER ? (1 << 14) : 0);
#endif
}

/// @brief Writes the sprite table: called in the vertical blank.
static void commitCursor()
{
#ifndef UI_HOST
    if (!sCur.visible || sShapeWanted < 0)
    {
        hideCursorSprites();
        return;
    }
    int y0 = sCur.clipY < 0 ? 0 : sCur.clipY;
    int y1 = sCur.clipY + sCur.clipH > 192 ? 192 : sCur.clipY + sCur.clipH;
    if (y1 < y0) y1 = y0;
    REG_WIN0V = (y0 << 8) | y1;
    const CursorShape& s = sShape[sShapeWanted];
    int chunks = (s.w + 63) >> 6;
    bool tall = s.h > 32;
    // shape: square 64x64 or wide 64x32; size 3
    u16 shape = tall ? 0 : (1 << 14);
    for (int k = 0; k < CUR_CHUNKS; k++)
    {
        for (int set = 0; set < 2; set++)
        {
            int index = (set == 1 ? OAM_EDGE : OAM_FILL) + k;
            if (k >= chunks)
            {
                OAM[index * 4] = 0x0200;
                continue;
            }
            int x = sCur.x + k * 64 - sBgOffset;
            u32 offset = sShapeWanted * CUR_BUF_BYTES + set * CUR_SET_BYTES + k * CUR_CHUNK_BYTES;
            // the fill blends (mode 1), the edge is solid
            OAM[index * 4] = (sCur.y & 255) | (set == 0 ? (1 << 10) : 0) | shape;
            OAM[index * 4 + 1] = (x & 511) | (3 << 14);
            OAM[index * 4 + 2] = (offset / 64) | ((set == 0 ? 0 : 1) << 12);
        }
    }
    sShapeShown = sShapeWanted;
#endif
}

// ---- the frame meter: the longest a frame's work took in the last second,
//      and how many frames missed their blank (for photos of a slow page)

static const u8 sMeterFont[13][5] = {
    { 7, 5, 5, 5, 7 }, { 2, 6, 2, 2, 7 }, { 7, 1, 7, 4, 7 }, { 7, 1, 3, 1, 7 }, { 5, 5, 7, 1, 1 },
    { 7, 4, 7, 1, 7 }, { 7, 4, 7, 5, 7 }, { 7, 1, 1, 2, 2 }, { 7, 5, 7, 5, 7 }, { 7, 5, 7, 1, 7 },
    { 0, 0, 0, 0, 2 }, { 0, 0, 0, 0, 0 }, { 0, 0, 7, 0, 0 } }; // 0-9 . space -

#ifndef UI_HOST
static u64 sWorkStart;
static u32 sWorkMax, sShownMax = 0xFFFFFFFF;
static int sMissed, sShownMissed = -1, sMeterFrames;

static void drawMeter(u32 ticks, int missed)
{
    // ticks of 523.66 kHz -> tenths of a millisecond
    u32 tenths = (ticks * 10 + 261) / 524;
    if (tenths > 999) tenths = 999;
    char text[8];
    int n = 0;
    if (tenths >= 100)
        text[n++] = '0' + tenths / 100;
    text[n++] = '0' + (tenths / 10) % 10;
    text[n++] = '.';
    text[n++] = '0' + tenths % 10;
    text[n++] = ' ';
    if (missed > 9) missed = 9;
    text[n++] = '0' + missed;
    u32 tiles[4][8];
    for (int t = 0; t < 4; t++)
        for (int r = 0; r < 8; r++)
            tiles[t][r] = 0x22222222; // the dark box
    // red when a frame took too long
    u32 color = (tenths > 167 || missed) ? 3 : 1;
    for (int i = 0; i < n; i++)
    {
        int glyph = text[i] == '.' ? 10 : text[i] == ' ' ? 11 : text[i] - '0';
        int x0 = 2 + i * 4;
        for (int r = 0; r < 5; r++)
            for (int b = 0; b < 3; b++)
                if (sMeterFont[glyph][r] & (4 >> b))
                {
                    int x = x0 + b;
                    u32& row = tiles[x >> 3][r + 1];
                    row = (row & ~(15u << ((x & 7) * 4))) | (color << ((x & 7) * 4));
                }
    }
    vu32* dst = OBJ_VRAM + METER_OFFSET / 4;
    for (int t = 0; t < 4; t++)
        for (int r = 0; r < 8; r++)
            dst[t * 8 + r] = tiles[t][r];
    // wide 32x8: shape 1, size 1
    OAM[OAM_METER * 4] = METER_Y | (1 << 14);
    OAM[OAM_METER * 4 + 1] = METER_X | (1 << 14);
    OAM[OAM_METER * 4 + 2] = (METER_OFFSET / 64) | (2 << 12);
}

static void meterFrameStart()
{
    if (!UI_FRAME_METER)
        return;
    // the work of the frame that ends now
    u64 now = gTickCounter.GetValue();
    if (sWorkStart)
    {
        u32 work = (u32)(now - sWorkStart);
        if (work > sWorkMax)
            sWorkMax = work;
        if (work > 8700) // longer than a frame: the next blank is missed
            sMissed += work / 8731;
    }
}

static void meterFrameEnd()
{
    if (!UI_FRAME_METER)
        return;
    if (++sMeterFrames >= 60)
    {
        if (sWorkMax != sShownMax || sMissed != sShownMissed)
        {
            drawMeter(sWorkMax, sMissed);
            sShownMax = sWorkMax;
            sShownMissed = sMissed;
        }
        sMeterFrames = 0;
        sWorkMax = 0;
        sMissed = 0;
    }
    sWorkStart = gTickCounter.GetValue();
}
#endif

static void presentScreen(bool top)
{
    int* d = sDirty[top ? 1 : 0];
    if (d[1] <= d[0])
        return;
    UiCanvas& c = top ? *sTop : *sBottom;
#ifndef UI_HOST
    const u16* src = c.Pixels() + d[0] * 256;
    u32 bytes = (d[1] - d[0]) * 512;
    vu16* dst = (vu16*)(top ? 0x06200000 : 0x06000000) + d[0] * 256;
    DC_FlushRange(src, bytes);
    dma_ntrCopy32(3, src, dst, bytes);
#else
    if (!top && sCur.visible)
    {
        // the host has no sprites: the cursor is drawn over a copy
        static UiCanvas* sHostFrame;
        if (!sHostFrame)
            sHostFrame = new UiCanvas();
        sHostFrame->CopyFrom(c);
        sHostFrame->SetClip(0, sCur.clipY, 256, sCur.clipH);
        Highlight(*sHostFrame, sCur.x - sBgOffset, sCur.y, sCur.w, sCur.h, sCur.r);
        sHostFrame->ResetClip();
        uiHost_present(top, sHostFrame->Pixels());
    }
    else
        uiHost_present(top, c.Pixels());
#endif
    d[0] = d[1] = 0;
}

void Present()
{
    presentScreen(false);
    presentScreen(true);
}

static void readInput();

void Poll()
{
    readInput();
}

// the page transition: the bottom BG slides in and brightens
static int sTransition;   // frames left
static int sTransitionDir;
#define TRANSITION_FRAMES 7

static void setBottomOffset(int x)
{
    if (x != sBgOffset)
        sCursorChanged = true;
    sBgOffset = x;
#ifndef UI_HOST
    *(volatile s32*)0x04000038 = x << 8; // BG3 reference point X of engine A
#else
    uiHost_bottomOffset(x);
#endif
}

static void setBottomBrightness(int level)
{
#ifndef UI_HOST
    REG_MASTER_BRIGHT_A = level >= 16 ? 0 : (0x8000 | (16 - level));
#else
    uiHost_bottomBrightness(level);
#endif
}

void Transition(int dir)
{
    sTransition = TRANSITION_FRAMES;
    sTransitionDir = dir;
#ifndef UI_HOST
    // what the slide uncovers is the page colour
    *(vu16*)0x05000000 = gTheme.bgBottom;
#endif
    setBottomBrightness(6);
    setBottomOffset(-dir * 18);
}

static void stepTransition()
{
    if (sTransition <= 0)
        return;
    sTransition--;
    int t = TRANSITION_FRAMES - sTransition; // 1..N
    // ease out: fast at first
    int left = (TRANSITION_FRAMES - t) * (TRANSITION_FRAMES - t);
    int all = TRANSITION_FRAMES * TRANSITION_FRAMES;
    setBottomOffset(-sTransitionDir * 18 * left / all);
    setBottomBrightness(16 - 10 * left / all);
}

void Frame()
{
#ifndef UI_HOST
    meterFrameStart();
    VBlank::Wait();
    commitCursor();
#else
    if (sCursorChanged)
        Invalidate(false);
    uiHost_waitFrame();
#endif
    sCursorChanged = false;
    sFrame++;
    // the bottom first; the top too when it fits in the blank (else next frame)
    int bottomRows = sDirty[0][1] - sDirty[0][0];
    presentScreen(false);
    if (bottomRows <= 96)
        presentScreen(true);
    stepTransition();
    readInput();
    if (sToastFrames > 0)
        sToastFrames--;
    if ((sFrame & 31) == 0)
        refreshStatus();
#ifndef UI_HOST
    meterFrameEnd();
#endif
}

void SetBrightness(int level)
{
    // 16 full, 0 black
    if (level < 0) level = 0;
    if (level > 16) level = 16;
#ifndef UI_HOST
    u16 value = level >= 16 ? 0 : (0x8000 | (16 - level));
    REG_MASTER_BRIGHT_A = value;
    REG_MASTER_BRIGHT_B = value;
#else
    uiHost_brightness(level);
#endif
}

void FadeTo(int level, int frames)
{
    static int sLevel = 16;
    int from = sLevel;
    for (int f = 1; f <= frames; f++)
    {
        Frame();
        SetBrightness(from + (level - from) * f / frames);
    }
    sLevel = level;
}

// ---------------------------------------------------------------------------
// Input

static void sample(u16& keys, bool& touching, int& x, int& y)
{
#ifndef UI_HOST
    PadInputSource pad;
    TouchInputSource touch;
    keys = (u16)pad.Sample();
    Point point(0, 0);
    touching = touch.Sample(point);
    x = point.x;
    y = point.y;
#else
    keys = uiHost_keys();
    touching = uiHost_touch(x, y);
#endif
}

static void readInput()
{
    u16 keys;
    bool touching;
    int x, y;
    sample(keys, touching, x, y);
    // the touch bit of the keys isn't a key here
    keys &= 0x0FFF;
    Input& in = sIn;
    in.held = keys;
    in.pressed = keys & ~sPrevKeys;
    in.repeat = in.pressed;
    const u16 repeating = key::Up | key::Down | key::Left | key::Right | key::L | key::R;
    static KeyRepeat::Timer sRepeatTimer;
    if (keys & repeating)
    {
        // SuperFW's pattern, as everywhere in the launcher (gui/input/KeyRepeat.h)
        if (in.pressed & repeating)
        {
            sRepeatTimer.Press();
            sKeyHeld = 0;
        }
        else
        {
            sKeyHeld++;
            if (sRepeatTimer.Tick(KeyRepeat::kFrame60))
                in.repeat |= keys & repeating;
        }
    }
    else
        sKeyHeld = 0;
    sPrevKeys = keys;

    // The touch screen can read "up" for a frame in the middle of one tap:
    // the pen counts as lifted only after 4 frames up.
    in.penDown = false;
    in.penUp = false;
    if (touching)
    {
        if (!sPen)
        {
            in.penDown = true;
            in.downX = x;
            in.downY = y;
            in.heldFrames = 0;
        }
        else
            in.heldFrames++;
        sPen = true;
        sPenOff = 0;
        in.x = x;
        in.y = y;
    }
    else if (sPen && ++sPenOff >= 4)
    {
        sPen = false;
        in.penUp = true;
    }
    in.touching = sPen;
}

const Input& In() { return sIn; }
bool Pressed(u16 k) { return (sIn.pressed & k) != 0; }
bool Repeat(u16 k) { return (sIn.repeat & k) != 0; }

void SyncInput()
{
    u16 keys;
    bool touching;
    int x, y;
    sample(keys, touching, x, y);
    sPrevKeys = keys & 0x0FFF;
    sKeyHeld = 0;
    sPen = touching;
    sPenOff = 0;
    memset(&sIn, 0, sizeof(sIn));
    sIn.held = sPrevKeys;
    sIn.touching = touching;
    sIn.x = x;
    sIn.y = y;
}

bool HitTest(int px, int py, int x, int y, int w, int h)
{
    return px >= x && px < x + w && py >= y && py < y + h;
}

bool Tapped(int x, int y, int w, int h)
{
    return sIn.penDown && HitTest(sIn.x, sIn.y, x, y, w, h);
}

// ---------------------------------------------------------------------------
// Sounds: short PCM8 blips made at start, played on two channels in turn

#define SFX_RATE 16384
#define SFX_COUNT 8
static s8* sSfx[SFX_COUNT];
static u32 sSfxLength[SFX_COUNT]; // bytes, a multiple of 4

struct SfxTone
{
    int startHz, endHz; // a glide
    int ms;
    int volume;         // 0..127
    int decay;          // 0 flat .. 8 fast
    int delayMs;
};

// Sine from a table, a quarter wave of 64 steps
static int sine(u32 phase) // phase 0..65535 a turn; result -127..127
{
    static s8 sTable[65];
    static bool sReady = false;
    if (!sReady)
    {
        // a quarter wave by the Bhaskara approximation, close enough for blips
        for (int i = 0; i <= 64; i++)
        {
            int x = i * 180 / 128; // 0..90 degrees
            int num = 4 * x * (180 - x);
            int den = 40500 - x * (180 - x);
            sTable[i] = (s8)(127 * num / den);
        }
        sReady = true;
    }
    u32 p = (phase >> 8) & 255;
    int quadrant = p >> 6, i = p & 63;
    switch (quadrant)
    {
        case 0: return sTable[i];
        case 1: return sTable[64 - i];
        case 2: return -sTable[i];
        default: return -sTable[64 - i];
    }
}

static void makeSfx(int id, const SfxTone* tones, int count)
{
    int total = 0;
    for (int i = 0; i < count; i++)
    {
        int end = (tones[i].delayMs + tones[i].ms) * SFX_RATE / 1000;
        if (end > total)
            total = end;
    }
    total = (total + 3) & ~3;
    int* mix = (int*)calloc(total, sizeof(int));
    s8* out = (s8*)memalign(32, total);
    if (!mix || !out)
    {
        free(mix);
        free(out);
        return;
    }
    for (int t = 0; t < count; t++)
    {
        const SfxTone& tone = tones[t];
        int start = tone.delayMs * SFX_RATE / 1000;
        int n = tone.ms * SFX_RATE / 1000;
        u32 phase = 0;
        for (int i = 0; i < n && start + i < total; i++)
        {
            int hz = tone.startHz + (tone.endHz - tone.startHz) * i / n;
            phase += (u32)hz * 65536 / SFX_RATE;
            // a 2 ms attack, then the decay
            int env = 256;
            int attack = SFX_RATE / 500;
            if (i < attack)
                env = i * 256 / attack;
            int rest = (n - i) * 256 / n; // 256 .. 0
            int fall = 256 - (256 - rest) * tone.decay / 8;
            env = env * fall >> 8;
            if (n - i < attack)
                env = env * (n - i) / attack;
            mix[start + i] += sine(phase) * tone.volume * env / (127 * 256);
        }
    }
    for (int i = 0; i < total; i++)
    {
        int v = mix[i];
        out[i] = (s8)(v > 127 ? 127 : v < -127 ? -127 : v);
    }
    free(mix);
#ifndef UI_HOST
    DC_FlushRange(out, total);
#endif
    sSfx[id] = out;
    sSfxLength[id] = total;
}

static void makeAllSfx()
{
    static const SfxTone kMove[] = { { 1900, 1700, 22, 70, 6, 0 } };
    static const SfxTone kSelect[] = { { 1320, 1320, 45, 80, 5, 0 }, { 1980, 1980, 70, 70, 6, 30 } };
    static const SfxTone kBack[] = { { 1480, 1480, 40, 70, 5, 0 }, { 990, 990, 60, 70, 6, 28 } };
    static const SfxTone kError[] = { { 330, 300, 70, 100, 2, 0 }, { 330, 300, 90, 100, 4, 95 } };
    static const SfxTone kToggle[] = { { 2600, 2200, 18, 70, 7, 0 } };
    static const SfxTone kTab[] = { { 1250, 1500, 35, 70, 6, 0 } };
    static const SfxTone kLaunch[] = { { 784, 784, 110, 80, 4, 0 }, { 988, 988, 110, 80, 4, 80 },
        { 1175, 1175, 110, 80, 4, 160 }, { 1568, 1568, 260, 85, 6, 240 } };
    static const SfxTone kOpen[] = { { 900, 1600, 55, 70, 5, 0 } };
    makeSfx((int)Sfx::Move, kMove, 1);
    makeSfx((int)Sfx::Select, kSelect, 2);
    makeSfx((int)Sfx::Back, kBack, 2);
    makeSfx((int)Sfx::Error, kError, 2);
    makeSfx((int)Sfx::Toggle, kToggle, 1);
    makeSfx((int)Sfx::Tab, kTab, 1);
    makeSfx((int)Sfx::Launch, kLaunch, 4);
    makeSfx((int)Sfx::Open, kOpen, 1);
}

#ifndef UI_HOST
struct alignas(32) SfxCommands
{
    u32 count;
    u32 stop;
    snd_ipc_cmd_setup_channel_t setup;
    u32 start;
};
static SfxCommands sSfxCommands[4];
static int sSfxNext;
#endif

void Play(Sfx sfx)
{
    if (!sSounds)
        return;
    if (!sSfx[0])
        makeAllSfx();
    int id = (int)sfx;
    if (id < 0 || id >= SFX_COUNT || !sSfx[id])
        return;
#ifndef UI_HOST
    // two channels in turn, so a quick second sound doesn't cut the first
    int slot = sSfxNext;
    sSfxNext = (sSfxNext + 1) & 3;
    int channel = 10 + (slot & 1);
    SfxCommands& c = sSfxCommands[slot];
    c.count = 3;
    c.stop = SND_IPC_CMD_STOP_CHANNELS | ((1u << channel) << 8);
    c.setup.cmd = SND_IPC_CMD_SETUP_CHANNEL;
    c.setup.channel = channel;
    c.setup.sourceAddress = sSfx[id];
    c.setup.timer = (u16)-((33513982 + SFX_RATE) / (SFX_RATE * 2));
    c.setup.loopStart = 0;
    c.setup.length = sSfxLength[id] >> 2;
    c.setup.control = SOUNDCNT_VOLUME(100) | SOUNDCNT_PAN(64) | SOUNDCNT_MODE_ONCE | SOUNDCNT_FORMAT_PCM8;
    c.start = SND_IPC_CMD_START_CHANNELS | ((1u << channel) << 8);
    DC_FlushRange(&c, sizeof(c));
    ipc_sendFifoMessage(IPC_CHANNEL_SOUND, (u32)&c);
#else
    uiHost_sound(sSfx[id], sSfxLength[id], SFX_RATE);
#endif
}

void SetSounds(bool on) { sSounds = on; }
bool Sounds() { return sSounds; }

// ---------------------------------------------------------------------------
// Easing

int Ease(int current, int target, int speed)
{
    int d = target - current;
    if (d == 0)
        return target;
    int step = d * speed / 8;
    if (step == 0)
        step = d > 0 ? 1 : -1;
    // the last pixel at once: no slow crawl at the end
    if (d > -12 && d < 12)
        return target;
    return current + step;
}

// ---------------------------------------------------------------------------
// Text: rendered once, kept as 8 bit masks

#define TEXT_POOL_SIZE (160 * 1024)
#define TEXT_SLOTS 256
#define TEXT_BUFFER_H 18

struct TextEntry
{
    u32 key;
    u8* data;
    u16 width;
    u8 height;
    u8 used;
};

static TextEntry sText[TEXT_SLOTS];
static u8* sTextPool;
static u32 sTextPoolUsed;
static int sTextCount;
static u8 sTextBuffer[256 * TEXT_BUFFER_H];

static u32 hashText(const char* s, u32 seed)
{
    u32 h = 2166136261u ^ seed;
    while (*s)
    {
        h ^= (u8)*s++;
        h *= 16777619u;
    }
    return h ? h : 1;
}

void FlushTextCache()
{
    memset(sText, 0, sizeof(sText));
    sTextPoolUsed = 0;
    sTextCount = 0;
}

int LineHeight(Font font)
{
    switch (font)
    {
        case Font::Title: return 16;
        case Font::Small: return 11;
        default: return 15;
    }
}

static int measure16(const nft2_header_t* font, const char16_t* text)
{
    u32 w = 0, h = 0;
    nft2_measureString(font, text, w, h);
    return (int)w;
}

int TextWidth(Font font, const char* utf8)
{
    char16_t text[160];
    gbaText_utf8ToUtf16(utf8, text, 160);
    return measure16(sFonts[(int)font], text);
}

/// @brief The cached picture of the text, rendered on a miss.
static const TextEntry* getText(Font font, const char* utf8, u32 key)
{
    if (!sTextPool)
        sTextPool = (u8*)malloc(TEXT_POOL_SIZE);
    int slot = key & (TEXT_SLOTS - 1);
    for (int i = 0; i < TEXT_SLOTS; i++)
    {
        TextEntry& e = sText[(slot + i) & (TEXT_SLOTS - 1)];
        if (!e.used)
            break;
        if (e.key == key)
            return &e;
    }
    // render it
    char16_t text[160];
    gbaText_utf8ToUtf16(utf8, text, 160);
    const nft2_header_t* f = sFonts[(int)font];
    memset(sTextBuffer, 0, sizeof(sTextBuffer));
    nft2_string_render_params_t params;
    params.x = 0;
    params.y = 0;
    params.width = 256;
    params.height = TEXT_BUFFER_H;
    params.textWidth = 0;
    params.a5i3 = true;
    params.onlyRenderWholeGlyphs = true;
    nft2_renderString(f, text, sTextBuffer, 256, &params);
    int width = (int)params.textWidth;
    if (width > 256)
        width = 256;
    if (width < 1)
        width = 1;
    int height = TEXT_BUFFER_H;
    while (height > 1)
    {
        bool empty = true;
        for (int x = 0; x < width && empty; x++)
            empty = sTextBuffer[(height - 1) * 256 + x] == 0;
        if (!empty)
            break;
        height--;
    }
    u32 bytes = (u32)width * height;
    if (!sTextPool || sTextCount >= TEXT_SLOTS * 3 / 4 || sTextPoolUsed + bytes > TEXT_POOL_SIZE)
        FlushTextCache();
    if (!sTextPool)
        return nullptr;
    TextEntry* e = nullptr;
    for (int i = 0; i < TEXT_SLOTS; i++)
    {
        TextEntry& t = sText[(slot + i) & (TEXT_SLOTS - 1)];
        if (!t.used)
        {
            e = &t;
            break;
        }
    }
    if (!e)
        return nullptr;
    e->key = key;
    e->data = sTextPool + sTextPoolUsed;
    e->width = width;
    e->height = height;
    e->used = 1;
    for (int y = 0; y < height; y++)
        memcpy(e->data + y * width, sTextBuffer + y * 256, width);
    sTextPoolUsed += (bytes + 3) & ~3;
    sTextCount++;
    return e;
}

/// @brief The text cut to fit maxWidth with "…" at the end (front: at the start).
static void cutText(Font font, const char* utf8, int maxWidth, bool front, char* out, int outSize)
{
    const nft2_header_t* f = sFonts[(int)font];
    char16_t text[160];
    int length = gbaText_utf8ToUtf16(utf8, text, 160);
    char16_t buffer[164];
    int lo = 0, hi = length; // how many characters to keep
    while (lo < hi)
    {
        int keep = (lo + hi + 1) / 2;
        if (front)
        {
            buffer[0] = u'…';
            memcpy(buffer + 1, text + length - keep, keep * 2);
            buffer[keep + 1] = 0;
        }
        else
        {
            memcpy(buffer, text, keep * 2);
            buffer[keep] = u'…';
            buffer[keep + 1] = 0;
        }
        if (measure16(f, buffer) <= maxWidth)
            lo = keep;
        else
            hi = keep - 1;
    }
    // back to UTF-8
    int o = 0;
    auto put = [&] (char16_t c)
    {
        if (c < 0x80) { if (o + 1 < outSize) out[o++] = (char)c; }
        else if (c < 0x800)
        {
            if (o + 2 < outSize) { out[o++] = (char)(0xC0 | (c >> 6)); out[o++] = (char)(0x80 | (c & 0x3F)); }
        }
        else if (o + 3 < outSize)
        {
            out[o++] = (char)(0xE0 | (c >> 12));
            out[o++] = (char)(0x80 | ((c >> 6) & 0x3F));
            out[o++] = (char)(0x80 | (c & 0x3F));
        }
    };
    if (front)
    {
        put(u'…');
        for (int i = length - lo; i < length; i++)
            put(text[i]);
    }
    else
    {
        for (int i = 0; i < lo; i++)
            put(text[i]);
        put(u'…');
    }
    out[o] = 0;
}

static void drawText(UiCanvas& c, Font font, int x, int y, const char* utf8, u16 color,
    int maxWidth, Align align, int alpha, bool front)
{
    if (!utf8 || !*utf8 || maxWidth <= 0)
        return;
    u32 key = hashText(utf8, (u32)font * 0x9E3779B9u);
    const TextEntry* e = getText(font, utf8, key);
    if (!e)
        return;
    if (e->width > maxWidth)
    {
        u32 cutKey = hashText(utf8, ((u32)font * 0x9E3779B9u) ^ ((u32)maxWidth << 20) ^ (front ? 0x5555u : 0xAAAAu));
        // look the cut text up by its own key; render it on a miss
        char cut[480];
        int slot = cutKey & (TEXT_SLOTS - 1);
        const TextEntry* hit = nullptr;
        for (int i = 0; i < TEXT_SLOTS; i++)
        {
            TextEntry& t = sText[(slot + i) & (TEXT_SLOTS - 1)];
            if (!t.used)
                break;
            if (t.key == cutKey)
            {
                hit = &t;
                break;
            }
        }
        if (!hit)
        {
            cutText(font, utf8, maxWidth, front, cut, sizeof(cut));
            hit = getText(font, cut, cutKey);
        }
        if (!hit)
            return;
        e = hit;
    }
    int left = x;
    if (align == Align::Center)
        left = x - e->width / 2;
    else if (align == Align::Right)
        left = x - e->width;
    c.Mask8(e->data, e->width, e->width, e->height, left, y, color, alpha);
}

void Text(UiCanvas& c, Font font, int x, int y, const char* utf8, u16 color, int maxWidth, Align align, int alpha)
{
    drawText(c, font, x, y, utf8, color, maxWidth, align, alpha, false);
}

void TextTail(UiCanvas& c, Font font, int x, int y, const char* utf8, u16 color, int maxWidth)
{
    drawText(c, font, x, y, utf8, color, maxWidth, Align::Left, 32, true);
}

int Wrap(Font font, const char* text, char (*lines)[128], int maxLines, int width)
{
    int count = 0;
    while (*text && count < maxLines)
    {
        int len = 0, fit = 0, lastSpace = -1;
        while (text[len] && text[len] != '\n' && len < 126)
        {
            int next = len + 1;
            while ((text[next] & 0xC0) == 0x80)
                next++;
            if (next > 126)
                break;
            memcpy(lines[count], text, next);
            lines[count][next] = 0;
            if (TextWidth(font, lines[count]) > width)
                break;
            if (text[len] == ' ')
                lastSpace = len;
            len = next;
            fit = next;
        }
        // English: break at the last space when the line is full
        if (text[fit] && text[fit] != '\n' && lastSpace > 0 && (u8)text[fit] < 0x80 && (u8)text[fit - 1] < 0x80)
            fit = lastSpace + 1;
        if (!fit && text[0] && text[0] != '\n')
        {
            fit = 1;
            while ((text[fit] & 0xC0) == 0x80)
                fit++;
        }
        memcpy(lines[count], text, fit);
        lines[count][fit] = 0;
        // no trailing space
        int end = fit;
        while (end > 0 && lines[count][end - 1] == ' ')
            lines[count][--end] = 0;
        count++;
        text += fit;
        if (*text == '\n')
            text++;
    }
    return count;
}

// ---------------------------------------------------------------------------
// Icons and digits

void Icon(UiCanvas& c, UiIcon icon, int size, int x, int y, u16 color, int alpha)
{
    int i = (int)icon;
    if (i < 0 || i >= (int)UiIcon::Count)
        return;
    const u8* data = size >= 24 ? kIcons24[i] : size >= 16 ? kIcons16[i] : kIcons12[i];
    int s = size >= 24 ? 24 : size >= 16 ? 16 : 12;
    c.Mask4(data, s, s, x, y, color, alpha);
}

static const UiDigit* digitFor(char ch, bool mid)
{
    const UiDigit* table = mid ? kDigitsMid : kDigitsBig;
    if (ch >= '0' && ch <= '9')
        return &table[ch - '0'];
    if (ch == ':')
        return &table[10];
    if (ch == '/')
        return &table[11];
    return nullptr;
}

int DigitsWidth(const char* text, bool mid)
{
    int w = 0;
    for (const char* p = text; *p; p++)
    {
        const UiDigit* d = digitFor(*p, mid);
        w += d ? d->width : (mid ? 6 : 10);
    }
    return w;
}

int Digits(UiCanvas& c, const char* text, int x, int y, u16 color, bool mid, Align align)
{
    int w = DigitsWidth(text, mid);
    if (align == Align::Center)
        x -= w / 2;
    else if (align == Align::Right)
        x -= w;
    int h = mid ? UI_DIGITS_MID_HEIGHT : UI_DIGITS_BIG_HEIGHT;
    for (const char* p = text; *p; p++)
    {
        const UiDigit* d = digitFor(*p, mid);
        if (d)
        {
            c.Mask4(d->data, d->width, h, x, y, color);
            x += d->width;
        }
        else
            x += mid ? 6 : 10;
    }
    return w;
}

// ---------------------------------------------------------------------------
// Page parts

void Background(UiCanvas& c, int y, int h)
{
    c.CopyRect(*sBackground, 0, y, 256, h);
}

void ClockText(char* dst, int size)
{
    // the RTC is asked twice a second at most
    if (sClockFrame == 0xFFFFFFFF || sFrame - sClockFrame >= 30)
    {
        int hour = 0, minute = 0;
#ifndef UI_HOST
        rtc_datetime_t dateTime;
        rtc_readDateTime(&dateTime);
        hour = ((dateTime.time.hour & 0x30) >> 4) * 10 + (dateTime.time.hour & 0xF);
        minute = (dateTime.time.minute >> 4) * 10 + (dateTime.time.minute & 0xF);
#else
        uiHost_clock(hour, minute);
#endif
        if (hour > 23) hour = 0;
        if (minute > 59) minute = 0;
        mini_snprintf(sClock, sizeof(sClock), "%02d:%02d", hour, minute);
        sClockFrame = sFrame;
    }
    mini_snprintf(dst, size, "%s", sClock);
}

void SetBatterySource(int (*source)()) { sBattery = source; }
int BatteryLow() { return sBattery ? sBattery() : -1; }

static void drawBattery(UiCanvas& c, int x, int y, bool low)
{
    const Theme& t = gTheme;
    u16 color = low ? t.danger : t.text2;
    c.RoundRectStroke(x, y, 18, 10, 2, color);
    c.Fill(x + 18, y + 3, 2, 4, color);
    c.Fill(x + 2, y + 2, low ? 4 : 14, 6, color);
}

// the status bar's clock and battery, kept up to date while the page shows
static bool sStatusLive;
static char sStatusClock[8];
static int sStatusBattery;

static void drawStatusRight(UiCanvas& c, int& x)
{
    const Theme& t = gTheme;
    char clock[8];
    ClockText(clock, sizeof(clock));
    int battery = BatteryLow();
    x = 250;
    drawBattery(c, x - 20, 5, battery > 0);
    x -= 26;
    Text(c, Font::Body, x, 3, clock, t.text, 60, Align::Right);
    x -= TextWidth(Font::Body, clock) + 8;
    memcpy(sStatusClock, clock, sizeof(sStatusClock));
    sStatusBattery = battery;
    if (&c == sBottom)
        sStatusLive = true;
}

static void refreshStatus()
{
    if (!sStatusLive)
        return;
    char clock[8];
    ClockText(clock, sizeof(clock));
    if (!strcmp(clock, sStatusClock) && BatteryLow() == sStatusBattery)
        return;
    // the right end only: a title or tabs may be on the left
    sBottom->CopyRect(*sBackground, 186, 0, 70, STATUS_H - 1);
    int x;
    drawStatusRight(*sBottom, x);
    Invalidate(false, 0, STATUS_H);
}

void CoverPage()
{
    HideCursor();
    sStatusLive = false;
}

void StatusBar(UiCanvas& c, UiIcon icon, const char* title, const char* right)
{
    const Theme& t = gTheme;
    Background(c, 0, STATUS_H);
    c.Fill(0, STATUS_H - 1, 256, 1, t.line, 16);
    Icon(c, icon, 12, 6, 4, t.accent);
    Text(c, Font::Body, 22, 3, title, t.text, 130);

    int x;
    drawStatusRight(c, x);
    if (right && *right)
        Text(c, Font::Body, x, 3, right, t.text3, x - 150, Align::Right);
}

int KeyGlyphWidth(const char* key)
{
    if (!key[1])
        return 13; // a round button
    return TextWidth(Font::Small, key) + 8;
}

int KeyGlyph(UiCanvas& c, const char* key, int x, int y, u16 back, u16 fore)
{
    // y: the top of a 13 px high glyph
    if (!key[1])
    {
        c.RoundRect(x, y, 13, 13, 6, back);
        Text(c, Font::Small, x + 7, y + 1, key, fore, 13, Align::Center);
        return 13;
    }
    int w = KeyGlyphWidth(key);
    c.RoundRect(x, y + 1, w, 11, 5, back);
    Text(c, Font::Small, x + w / 2, y + 1, key, fore, w, Align::Center);
    return w;
}

// a hint's place, the same for drawing and touching
static void hintLayout(const Hint* hints, int count, int* xs, int* ws)
{
    int left = 6, right = 250;
    for (int i = 0; i < count; i++)
    {
        const Hint& h = hints[i];
        int w = (h.key ? KeyGlyphWidth(h.key) + 4 : 0) + TextWidth(Font::Body, h.label) + (h.primary ? 16 : 4);
        ws[i] = w;
        if (!h.right)
        {
            xs[i] = left;
            left += w + 6;
        }
    }
    for (int i = count - 1; i >= 0; i--)
    {
        if (!hints[i].right)
            continue;
        right -= ws[i];
        xs[i] = right;
        right -= 6;
    }
}

void HintBar(UiCanvas& c, const Hint* hints, int count)
{
    const Theme& t = gTheme;
    Background(c, HINT_Y, HINT_H);
    c.Fill(0, HINT_Y, 256, 1, t.line, 16);
    int xs[8], ws[8];
    if (count > 8)
        count = 8;
    hintLayout(hints, count, xs, ws);
    bool pressed = sIn.touching;
    for (int i = 0; i < count; i++)
    {
        const Hint& h = hints[i];
        int x = xs[i], y = HINT_Y + 4;
        bool down = pressed && HitTest(sIn.x, sIn.y, x, HINT_Y, ws[i], HINT_H);
        if (h.primary)
        {
            c.RoundRect(x, y, ws[i], 15, 7, down ? uiBlend(t.accent, 0x8000, 8) : t.accent);
            int gx = x + 7;
            if (h.key)
                gx += KeyGlyph(c, h.key, gx, y + 1, t.onAccent, t.accent) + 4;
            Text(c, Font::Body, gx, y, h.label, t.onAccent);
        }
        else
        {
            if (down)
                c.RoundRect(x - 2, y - 1, ws[i] + 4, 17, 7, t.surfaceHi);
            int gx = x + 2;
            if (h.key)
                gx += KeyGlyph(c, h.key, gx, y + 1, t.text3, t.bgTop) + 4;
            Text(c, Font::Body, gx, y, h.label, t.text2);
        }
    }
}

int HintTapped(const Hint* hints, int count)
{
    if (!sIn.penDown || sIn.y < HINT_Y - 2)
        return -1;
    int xs[8], ws[8];
    if (count > 8)
        count = 8;
    hintLayout(hints, count, xs, ws);
    for (int i = 0; i < count; i++)
        if (sIn.x >= xs[i] - 3 && sIn.x < xs[i] + ws[i] + 3)
            return hints[i].id;
    return -1;
}

void Card(UiCanvas& c, int x, int y, int w, int h, int r, u16 color, bool shadow)
{
    if (shadow)
        c.Shadow(x, y, w, h, r, 10);
    c.RoundRect(x, y, w, h, r, color ? color : gTheme.surface);
}

void Highlight(UiCanvas& c, int x, int y, int w, int h, int r, int strength)
{
    const Theme& t = gTheme;
    c.RoundRect(x, y, w, h, r, t.accent, 9 * strength >> 5);
    c.RoundRectStroke(x, y, w, h, r, t.accent, 26 * strength >> 5);
}

void Toggle(UiCanvas& c, int x, int y, int tt, bool enabled)
{
    const Theme& t = gTheme;
    if (tt < 0) tt = 0;
    if (tt > 16) tt = 16;
    u16 off = t.line;
    u16 track = uiBlend(off, t.accent, tt * 2);
    int alpha = enabled ? 32 : 14;
    c.RoundRect(x, y, TOGGLE_W, TOGGLE_H, 8, track, alpha);
    int knobX = x + 2 + (TOGGLE_W - 16) * tt / 16;
    c.Circle(knobX + 6, y + 8, 6, enabled ? UiRgb(31, 31, 31) : t.text3, alpha);
}

void Segmented(UiCanvas& c, int x, int y, int w, int h, const char* const* labels, int count,
    int selected, int pos16, const bool* disabled)
{
    const Theme& t = gTheme;
    c.RoundRect(x, y, w, h, h / 2, t.surface);
    int segW = (w - 4) / count;
    int selX = pos16 >= 0 ? Px(pos16) : x + 2 + selected * segW;
    c.RoundRect(selX, y + 2, segW, h - 4, (h - 4) / 2, t.accent);
    int textY = y + (h - 14) / 2;
    for (int i = 0; i < count; i++)
    {
        int sx = x + 2 + i * segW;
        // the label on the moving pill is dark, the others dim
        int overlap = selX > sx ? sx + segW - selX : selX + segW - sx;
        bool on = overlap > segW / 2;
        u16 color = disabled && disabled[i] ? t.text3 : (on ? t.onAccent : t.text2);
        Text(c, Font::Body, sx + segW / 2, textY, labels[i], color, segW - 4, Align::Center);
    }
}

int SegmentedTapped(int x, int y, int w, int h, int count)
{
    if (!Tapped(x, y, w, h))
        return -1;
    int segW = (w - 4) / count;
    int i = (sIn.x - x - 2) / segW;
    return i < 0 ? 0 : i >= count ? count - 1 : i;
}

void ScrollBar(UiCanvas& c, int x, int y, int h, int total, int visible, int offset)
{
    if (total <= visible || total <= 0)
        return;
    const Theme& t = gTheme;
    c.RoundRect(x, y, 3, h, 1, t.line, 16);
    int thumb = h * visible / total;
    if (thumb < 12)
        thumb = 12;
    int range = total - visible;
    int top = range > 0 ? (h - thumb) * offset / range : 0;
    if (top < 0) top = 0;
    if (top > h - thumb) top = h - thumb;
    c.RoundRect(x, y + top, 3, thumb, 1, t.text2);
}

void ProgressBar(UiCanvas& c, int x, int y, int w, int h, u32 done, u32 total, u16 color)
{
    const Theme& t = gTheme;
    c.RoundRect(x, y, w, h, h / 2, t.line);
    if (!total)
        return;
    int fill = (int)((u64)done * w / total);
    if (fill > w)
        fill = w;
    if (fill > 0)
        c.RoundRect(x, y, fill < h ? h : fill, h, h / 2, color ? color : t.accent);
}

void Spinner(UiCanvas& c, int cx, int cy, u16 color)
{
    // 8 dots in a ring, the head bright, a tail fading behind it
    static const s8 kDots[8][2] = { { 0, -8 }, { 6, -6 }, { 8, 0 }, { 6, 6 }, { 0, 8 }, { -6, 6 }, { -8, 0 }, { -6, -6 } };
    int head = (sFrame >> 2) & 7;
    for (int i = 0; i < 8; i++)
    {
        int age = (head - i + 8) & 7;
        int alpha = 32 - age * 4;
        c.Circle(cx + kDots[i][0], cy + kDots[i][1], 2, color, alpha < 4 ? 4 : alpha);
    }
}

int Badge(UiCanvas& c, int x, int y, const char* text, u16 back, u16 fore, Align align)
{
    int w = TextWidth(Font::Small, text) + 8;
    if (align == Align::Right)
        x -= w;
    else if (align == Align::Center)
        x -= w / 2;
    c.RoundRect(x, y, w, 11, 5, back);
    Text(c, Font::Small, x + 4, y + 1, text, fore);
    return w;
}

void Toast(const char* text, bool warning)
{
    mini_snprintf(sToast, sizeof(sToast), "%s", text);
    sToastWarn = warning;
    sToastFrames = 150;
    sToastDrawn = -1; // a new text: drawn again even where the old one was
}

bool ToastShowing() { return sToastFrames > 0; }

static int toastShown()
{
    if (sToastFrames <= 0)
        return 0;
    return sToastFrames > 140 ? 150 - sToastFrames : sToastFrames < 10 ? sToastFrames : 10;
}

bool ToastDirty()
{
    return toastShown() != sToastDrawn;
}

bool DrawToast(UiCanvas& c)
{
    sToastDrawn = toastShown();
    if (sToastFrames <= 0)
        return false;
    const Theme& t = gTheme;
    // slides up from the hint bar, then down again
    int shown = sToastDrawn;
    int w = TextWidth(Font::Body, sToast) + 34;
    if (w > 244)
        w = 244;
    int x = (256 - w) / 2;
    int y = HINT_Y - 4 - shown * 26 / 10;
    c.Shadow(x, y, w, 22, 11, 12);
    c.RoundRect(x, y, w, 22, 11, t.surfaceHi);
    c.RoundRectStroke(x, y, w, 22, 11, sToastWarn ? t.warn : t.line);
    Icon(c, sToastWarn ? UiIcon::Warning : UiIcon::Info, 12, x + 9, y + 5, sToastWarn ? t.warn : t.accent);
    Text(c, Font::Body, x + 25, y + 4, sToast, t.text, w - 32);
    return true;
}

} // namespace ui
