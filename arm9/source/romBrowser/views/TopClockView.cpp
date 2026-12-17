#include "common.h"
#include <string.h>
#include <algorithm>
#include <nds/arm9/cache.h>
#include <libtwl/gfx/gfx.h>
#include <libtwl/gfx/gfxBackground.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/dma/dmaNitro.h>
#include "gui/font/FallbackFont.h"
#include "core/math/RgbMixer.h"
#include "core/StringUtil.h"
#include "themes/material/MaterialColorScheme.h"
#include "themes/IFontRepository.h"
#include "core/mini-printf.h"
#include "clockDigits.h"
#include "TopClockView.h"
#include "backlightIpc.h"

// The digits are 16x32 cells (see tools/gen_clock_digits.py) with the glyphs on rows 6 to 25.
#define DIGIT_CELL_HEIGHT   32
#define DIGIT_ADVANCE       16
#define COLON_ADVANCE       8
#define COLON_GLYPH         10
#define DATE_Y              34
#define INITIALS_Y          56
#define NUMBERS_Y           70
// a column is two tiles wide, so a column's color never shares a tile with its neighbor's
#define COLUMN_WIDTH        16

// where the layer lives in the sub engine's BG VRAM (VRAM C)
#define CLOCK_MAP_OFFSET    0x9000
#define CLOCK_MAP_BASE      (CLOCK_MAP_OFFSET / 0x800)
#define CLOCK_TILE_OFFSET   0x10000
#define CLOCK_TILE_BASE     (CLOCK_TILE_OFFSET / 0x4000)
#define CLOCK_TILES_X       (kWidth / 8)
#define CLOCK_TILES_Y       (kHeight / 8)
// extended palette slot 2 belongs to BG2, the first of its 16 palettes is ours
#define BATTERY_X           94
#define BATTERY_Y           10
#define BATTERY_WIDTH       22
#define BATTERY_HEIGHT      12

#define CLOCK_EXT_PALETTE   ((u16*)0x0689C000)

// Each color set is a 16 step ramp from the background to one text color, at palette
// index set * 16 + coverage. Index 0 stays clear.
enum ColorSet : u32
{
    COLOR_DIGITS = 1,
    COLOR_TEXT,
    COLOR_WEEKEND,
    COLOR_TODAY,
    COLOR_ON_TODAY,   // text on the accent: from the accent to its contrast colour
    COLOR_RULE        // the hairline under the time
};

// the week strip
#define CHIP_Y              55
#define CHIP_HEIGHT         32
#define RULE_Y              51

TopClockView::TopClockView(const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository)
    : _materialColorScheme(materialColorScheme)
    , _dateFont(fontRepository->GetFont(FontType::Medium10))
    , _initialFont(fontRepository->GetFont(FontType::Medium7_5))
    , _numberFont(fontRepository->GetFont(FontType::Regular10))
    , _todayFont(fontRepository->GetFont(FontType::Medium10))
    , _chinese(fallbackFont_isLoaded())
    , _canvas(new u8[kWidth * kHeight])
    , _lineBuffer(new u8[kWidth * 16 / 2])
    , _tiles(new(cache_align) u8[kWidth * kHeight])
{
}

void TopClockView::InitVram(const VramContext& vramContext)
{
    // tile 0 is the clear tile everything outside the canvas points at
    vu16* tiles = (vu16*)((u8*)GFX_BG_SUB + CLOCK_TILE_OFFSET);
    for (int i = 0; i < 64 / 2; i++)
        tiles[i] = 0;
    // a 128x128 layer: the canvas fills its top 12 rows of tiles, the rest stays clear
    vu16* map = (vu16*)((u8*)GFX_BG_SUB + CLOCK_MAP_OFFSET);
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
            map[y * 16 + x] = y < CLOCK_TILES_Y ? 1 + y * CLOCK_TILES_X + x : 0;
    _palettePending = true;
}

void TopClockView::DrawDigit(int glyph, int x, int y, u32 colorSet)
{
    // the digit sheet is 16 pixels wide, so 2 tiles a row of tiles, 4 bits a pixel
    const u8* sheet = (const u8*)clockDigitsTiles;
    for (int gy = 0; gy < DIGIT_CELL_HEIGHT; gy++)
    {
        int canvasY = y + gy;
        if (canvasY < 0 || canvasY >= kHeight)
            continue;
        int sheetY = glyph * DIGIT_CELL_HEIGHT + gy;
        for (int gx = 0; gx < 16; gx++)
        {
            int canvasX = x + gx;
            if (canvasX < 0 || canvasX >= kWidth)
                continue;
            u32 offset = ((sheetY >> 3) * 2 + (gx >> 3)) * 64 + ((sheetY & 7) << 3) + (gx & 7);
            u32 level = sheet[offset >> 1];
            level = (offset & 1) ? level >> 4 : level & 0xF;
            if (level)
                _canvas[canvasY * kWidth + canvasX] = colorSet * 16 + level;
        }
    }
}

void TopClockView::DrawText(const nft2_header_t* font, const char* text, int x, int y,
    int width, bool center, u32 colorSet)
{
    char16_t text16[32];
    StringUtil::Copy(text16, text, 32);

    memset(_lineBuffer.get(), 0, kWidth * 16 / 2);
    nft2_string_render_params_t renderParams;
    renderParams.x = 0;
    renderParams.y = 0;
    renderParams.width = width;
    renderParams.height = 16;
    renderParams.a5i3 = false;
    if (center)
    {
        u32 textWidth, textHeight;
        nft2_measureString(font, text16, textWidth, textHeight);
        renderParams.x = std::max(0, (width - (int)textWidth) / 2);
    }
    nft2_renderString(font, text16, _lineBuffer.get(), kWidth, &renderParams);

    // the font draws into 32x16 sprite cells of 4x2 tiles, one after another
    const u8* line = _lineBuffer.get();
    for (int py = 0; py < 16; py++)
    {
        int canvasY = y + py;
        if (canvasY < 0 || canvasY >= kHeight)
            continue;
        for (int px = 0; px < width; px++)
        {
            int canvasX = x + px;
            if (canvasX < 0 || canvasX >= kWidth)
                continue;
            u32 tileX = px >> 3;
            u32 tileY = py >> 3;
            u32 tileIdx = (tileX >> 2) * 8 + (tileY & 1) * 4 + (tileX & 3);
            u32 offset = tileIdx * 64 + ((py & 7) << 3) + (px & 7);
            u32 level = line[offset >> 1];
            level = (offset & 1) ? level >> 4 : level & 0xF;
            if (level)
                _canvas[canvasY * kWidth + canvasX] = colorSet * 16 + level;
        }
    }
}

u32 TopClockView::GetBatteryKey() const
{
    BatteryState state = battery_get();
    if (!state.valid)
        return 0;
    // a DS only says low or not, so it shows the battery only when it is low;
    // a DSi has real levels and shows it all the time
    bool shown = state.hasLevels || state.level <= 3;
    if (!shown)
        return 0;
    return state.level | (state.charging ? 1u << 4 : 0) | (1u << 5);
}

void TopClockView::DrawBattery(u32 key)
{
    if (!(key & (1u << 5)))
        return;
    int level = key & 0xF;
    bool charging = (key >> 4) & 1;
    bool low = level <= 3 && !charging;
    const u8 outline = COLOR_TEXT * 16 + 12;
    const u8 fill = (low ? COLOR_WEEKEND : COLOR_TODAY) * 16 + 15;
    const int bodyWidth = BATTERY_WIDTH - 3;
    auto put = [&](int x, int y, u8 color)
    {
        _canvas[(BATTERY_Y + y) * kWidth + BATTERY_X + x] = color;
    };
    // a rounded outline, a cap on the right
    for (int x = 1; x < bodyWidth - 1; x++)
    {
        put(x, 0, outline);
        put(x, BATTERY_HEIGHT - 1, outline);
    }
    for (int y = 1; y < BATTERY_HEIGHT - 1; y++)
    {
        put(0, y, outline);
        put(bodyWidth - 1, y, outline);
    }
    for (int y = 3; y < BATTERY_HEIGHT - 3; y++)
    {
        put(bodyWidth + 1, y, outline);
        put(bodyWidth + 2, y, outline);
    }
    // the charge, with a pixel of air inside the outline
    const int innerWidth = bodyWidth - 4;
    int filled = (innerWidth * level + 7) / 15;
    if (filled < 2)
        filled = 2;
    for (int y = 2; y < BATTERY_HEIGHT - 2; y++)
        for (int x = 0; x < filled; x++)
            put(2 + x, y, fill);
    if (charging)
    {
        // a small bolt to the right of the cap
        static const char* const kBolt[10] =
        {
            "..##", ".##.", ".##.", "##..", "####", "..##", ".##.", ".##.", "##..", "#..."
        };
        int boltX = BATTERY_WIDTH + 2;
        for (int y = 0; y < 10; y++)
            for (int x = 0; x < 4; x++)
                if (kBolt[y][x] == '#')
                    put(boltX + x, 1 + y, fill);
    }
}

void TopClockView::Redraw()
{
    memset(_canvas.get(), 0, kWidth * kHeight);

    // the time, in big digits
    int x = -1; // the glyphs have a pixel of air on their left
    DrawDigit(_now.hour / 10, x, 0, COLOR_DIGITS);
    x += DIGIT_ADVANCE;
    DrawDigit(_now.hour % 10, x, 0, COLOR_DIGITS);
    x += DIGIT_ADVANCE;
    // the colon's cell is a digit's width with the colon in the middle
    DrawDigit(COLON_GLYPH, x - (DIGIT_ADVANCE - COLON_ADVANCE) / 2, 0, COLOR_DIGITS);
    x += COLON_ADVANCE;
    DrawDigit(_now.minute / 10, x, 0, COLOR_TODAY);
    x += DIGIT_ADVANCE;
    DrawDigit(_now.minute % 10, x, 0, COLOR_TODAY);

    // the date
    static const char* const kWeekDaysChinese[7] = { "日", "一", "二", "三", "四", "五", "六" };
    static const char* const kWeekDaysEnglish[7] =
        { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const char* const kMonthsEnglish[12] =
        { "Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec" };
    char text[48];
    if (_chinese)
        mini_snprintf(text, sizeof(text), "%d月%d日  星期%s", _now.month, _now.day, kWeekDaysChinese[_now.weekDay]);
    else
        mini_snprintf(text, sizeof(text), "%s, %s %d", kWeekDaysEnglish[_now.weekDay], kMonthsEnglish[_now.month - 1], _now.day);
    DrawText(_dateFont, text, 0, DATE_Y, kWidth, false, COLOR_TEXT);

    // a hairline under the date with a short accent at its start, then the week
    for (int px = 0; px < kWidth; px++)
        _canvas[RULE_Y * kWidth + px] = COLOR_RULE * 16 + 7;
    for (int py = RULE_Y - 1; py <= RULE_Y; py++)
        for (int px = 0; px < 28; px++)
            _canvas[py * kWidth + px] = COLOR_TODAY * 16 + 15;

    // this week, Monday first, which may start in last month
    static const char* const kInitialsChinese[kDays] = { "一", "二", "三", "四", "五", "六", "日" };
    static const char* const kInitialsEnglish[kDays] = { "M", "T", "W", "T", "F", "S", "S" };
    int todayColumn = (_now.weekDay + 6) % 7;
    int year = _now.year;
    int month = _now.month;
    int day = _now.day - todayColumn;
    if (day < 1)
    {
        if (--month < 1)
        {
            month = 12;
            year--;
        }
        day += Clock::DaysInMonth(year, month);
    }
    for (int i = 0; i < kDays; i++)
    {
        bool today = i == todayColumn;
        u32 colorSet = today ? COLOR_ON_TODAY : i >= 5 ? COLOR_WEEKEND : COLOR_TEXT;
        int columnX = i * COLUMN_WIDTH;
        if (today)
        {
            // today is a rounded chip in the accent colour
            for (int py = 0; py < CHIP_HEIGHT; py++)
            {
                int inset = (py == 0 || py == CHIP_HEIGHT - 1) ? 3 : (py == 1 || py == CHIP_HEIGHT - 2) ? 2 : (py == 2 || py == CHIP_HEIGHT - 3) ? 1 : 0;
                for (int px = 1 + inset; px < COLUMN_WIDTH - 1 - inset; px++)
                    _canvas[(CHIP_Y + py) * kWidth + columnX + px] = COLOR_TODAY * 16 + 15;
            }
        }
        DrawText(_initialFont, _chinese ? kInitialsChinese[i] : kInitialsEnglish[i],
            columnX, INITIALS_Y + 3, COLUMN_WIDTH, true, colorSet);
        char number[4];
        mini_snprintf(number, sizeof(number), "%d", day);
        DrawText(today ? _todayFont : _numberFont, number, columnX, NUMBERS_Y + 3, COLUMN_WIDTH, true, colorSet);
        if (++day > Clock::DaysInMonth(year, month))
        {
            day = 1;
            if (++month > 12)
            {
                month = 1;
                year++;
            }
        }
    }

    _shownBattery = GetBatteryKey();
    DrawBattery(_shownBattery);

    // into tiles, row by row of tiles
    u8* tiles = _tiles.get();
    for (int ty = 0; ty < CLOCK_TILES_Y; ty++)
    {
        for (int tx = 0; tx < CLOCK_TILES_X; tx++)
        {
            const u8* src = &_canvas[(ty * 8) * kWidth + tx * 8];
            for (int row = 0; row < 8; row++)
            {
                memcpy(tiles, src, 8);
                tiles += 8;
                src += kWidth;
            }
        }
    }
    DC_FlushRange(_tiles.get(), kWidth * kHeight);
    _tilesPending = true;
    _shownDay = _now.day;
    _shownMinute = _now.minute;
}

void TopClockView::Update()
{
    Clock::Poll();
    u32 version = Clock::GetVersion();
    if (version != _clockVersion)
    {
        _clockVersion = version;
        _haveTime = Clock::Get(_now);
        if (_haveTime && !_tilesPending && (_now.day != _shownDay || _now.minute != _shownMinute))
            Redraw();
    }

    // the battery: ask now and then, redraw when what it shows changes
    if (--_batteryTimer <= 0)
    {
        battery_request();
        _batteryTimer = 600;
    }
    if (_haveTime && !_tilesPending && GetBatteryKey() != _shownBattery)
        Redraw();
}

void TopClockView::Draw(GraphicsContext& graphicsContext)
{
    _drawn = _haveTime;
}

void TopClockView::VBlank()
{
    if (_palettePending)
    {
        const auto& scheme = *_materialColorScheme;
        auto background = scheme.inverseOnSurface;
        mem_setVramHMapping(MEM_VRAM_H_LCDC);
        u16* palette = CLOCK_EXT_PALETTE;
        palette[0] = 0;
        RgbMixer::MakeGradientPalette(palette + COLOR_DIGITS * 16, background, scheme.onSurface);
        RgbMixer::MakeGradientPalette(palette + COLOR_TEXT * 16, background, scheme.onSurfaceVariant);
        RgbMixer::MakeGradientPalette(palette + COLOR_WEEKEND * 16, background, scheme.outline);
        RgbMixer::MakeGradientPalette(palette + COLOR_TODAY * 16, background, scheme.primary);
        RgbMixer::MakeGradientPalette(palette + COLOR_ON_TODAY * 16, scheme.primary, scheme.onPrimary);
        RgbMixer::MakeGradientPalette(palette + COLOR_RULE * 16, background, scheme.outline);
        mem_setVramHMapping(MEM_VRAM_H_SUB_BG_EXT_PLTT_SLOT_0123);
        _palettePending = false;
    }

    if (_tilesPending)
    {
        dma_ntrCopy32(3, _tiles.get(), (u8*)GFX_BG_SUB + CLOCK_TILE_OFFSET + 64, kWidth * kHeight);
        _tilesPending = false;
    }

    bool show = _drawn;
    _drawn = false;
    if (show)
    {
        // extended rotation layer, 16 bit map entries (so 256 color tiles), 128x128, no wrap
        REG_BG2CNT_SUB = (2 << 0) | (CLOCK_TILE_BASE << 2) | (CLOCK_MAP_BASE << 8);
        REG_BG2PA_SUB = 0x100;
        REG_BG2PB_SUB = 0;
        REG_BG2PC_SUB = 0;
        REG_BG2PD_SUB = 0x100;
        REG_BG2X_SUB = (-_position.x) << 8;
        REG_BG2Y_SUB = (-_position.y) << 8;
        REG_DISPCNT_SUB |= 1 << 10;
        _layerOn = true;
    }
    else if (_layerOn)
    {
        REG_DISPCNT_SUB &= ~(1 << 10);
        _layerOn = false;
    }
}
