#include "common.h"
#include <string.h>
#include <stdlib.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/sys/sysPower.h>
#include <libtwl/ipc/ipcFifoSystem.h>
#include <libtwl/rtos/rtosIrq.h>
#include "core/Environment.h"
#include "core/mini-printf.h"
#include "fat/File.h"
#include "ipcChannels.h"
#include "rtcIpc.h"
#include "VBlank.h"
#include "gbaSlot/GbaText.h"
#include "GbaBoot.h"

#define REG_EXMEMCNT_GBA    (*(vu16*)0x04000204)
#define GBA_ROM             ((vu16*)0x08000000)

#define REG_DISPCNT_A       (*(vu32*)0x04000000)
#define REG_DISPCNT_B       (*(vu32*)0x04001000)
#define REG_BG3CNT_A        (*(vu16*)0x0400000E)
#define REG_BLDCNT_A        (*(vu16*)0x04000050)
#define REG_MASTER_BRIGHT_A (*(vu16*)0x0400006C)
#define REG_MASTER_BRIGHT_B (*(vu16*)0x0400106C)
#define DISPCNT_BITMAP_BG3  (0x10000 | 5 | (1 << 11))
#define BG3CNT_BMP16_256    ((1 << 14) | (1 << 7) | (1 << 2))

// In GBA mode the console shows VRAM A and B in turn, with the GBA picture
// written into the middle of each; what is around the picture stays.
#define BORDER_FB_0         ((vu16*)0x06000000)
#define BORDER_FB_1         ((vu16*)0x06020000)
#define PICTURE_X           8
#define PICTURE_Y           16
#define PICTURE_W           240
#define PICTURE_H           160

#define CUSTOM_BORDER_PATH  "/_pico/gbaborder.bmp"

bool gbaBoot_isSupported()
{
    return !Environment::IsDsiMode();
}

static void readBytes(u32 offset, char* dst, u32 length)
{
    for (u32 i = 0; i < length; i += 2)
    {
        u16 value = GBA_ROM[(offset + i) >> 1];
        dst[i] = value & 0xFF;
        if (i + 1 < length)
            dst[i + 1] = value >> 8;
    }
}

static void cleanAscii(char* text, u32 length)
{
    for (u32 i = 0; i < length; i++)
    {
        if (text[i] == 0)
            break;
        if (text[i] < ' ' || text[i] > '~')
            text[i] = ' ';
    }
    for (int i = (int)length - 1; i >= 0 && (text[i] == ' ' || text[i] == 0); i--)
        text[i] = 0;
}

GbaCartInfo gbaBoot_detect()
{
    GbaCartInfo info;
    if (!gbaBoot_isSupported())
        return info;

    // bit 7 clear: the ARM9 owns the slot. ROM first access 10 cycles, second
    // 6: slow enough for any cart and for flash carts with SDRAM.
    REG_EXMEMCNT_GBA = (REG_EXMEMCNT_GBA & ~0xFF) | 0x03;

    // The first word of the Nintendo logo, and the fixed value 0x96 at 0xB2;
    // an empty slot reads back as open bus, which matches neither.
    u32 logo = GBA_ROM[2] | (GBA_ROM[3] << 16);
    u16 fixedValue = GBA_ROM[0xB2 >> 1] & 0xFF;
    if (logo != 0x51AEFF24 || fixedValue != 0x96)
        return info;

    info.present = true;
    readBytes(0xA0, info.title, 12);
    info.title[12] = 0;
    cleanAscii(info.title, 12);
    readBytes(0xAC, info.gameCode, 4);
    info.gameCode[4] = 0;
    cleanAscii(info.gameCode, 4);
    if (info.title[0] == 0)
        strcpy(info.title, "GBA game");
    return info;
}

static inline u16 dithered(int r, int g, int b, bool odd)
{
    if (odd)
    {
        r += 4; g += 4; b += 4;
    }
    if (r > 255) r = 255;
    if (g > 255) g = 255;
    if (b > 255) b = 255;
    return Rgb15(r >> 3, g >> 3, b >> 3);
}

/// @brief A deep backdrop tinted with the accent: brightest at the top left,
///        falling off towards the bottom right, with a faint glow behind the
///        picture so it seems to float. The two frames get opposite dithering,
///        which the console's alternation blends into a smooth gradient.
static void drawBackdrop(vu16* dst, int frame, const GbaBootBorder& border)
{
    const int cx = PICTURE_X + PICTURE_W / 2;
    const int cy = PICTURE_Y + PICTURE_H / 2;
    for (int y = 0; y < 192; y++)
    {
        vu16* line = dst + y * 256;
        for (int x = 0; x < 256; x++)
        {
            // 0..256 along the diagonal
            int diagonal = 256 - ((x + y * 4 / 3) * 256) / (256 + 256);
            if (diagonal < 0)
                diagonal = 0;
            int r = 8 + (border.accentR * 60 / 255) * diagonal / 256;
            int g = 9 + (border.accentG * 60 / 255) * diagonal / 256;
            int b = 14 + (border.accentB * 60 / 255) * diagonal / 256;

            // the glow: strongest right at the picture's edge
            int dx = x < PICTURE_X ? PICTURE_X - x : (x >= PICTURE_X + PICTURE_W ? x - (PICTURE_X + PICTURE_W - 1) : 0);
            int dy = y < PICTURE_Y ? PICTURE_Y - y : (y >= PICTURE_Y + PICTURE_H ? y - (PICTURE_Y + PICTURE_H - 1) : 0);
            int distance = dx > dy ? dx : dy;
            if (distance > 0 && distance < 12)
            {
                int glow = (12 - distance) * (12 - distance);
                r += border.accentR * glow / (144 * 5);
                g += border.accentG * glow / (144 * 5);
                b += border.accentB * glow / (144 * 5);
            }
            (void)cx; (void)cy;
            line[x] = dithered(r, g, b, ((x + y + frame) & 1) != 0);
        }
    }
}

/// @brief A thin accent line around the picture with a lighter inner edge, and
///        a soft drop shadow under it.
static void drawFrame(vu16* dst, const GbaBootBorder& border)
{
    u16 accent = Rgb15(border.accentR >> 3, border.accentG >> 3, border.accentB >> 3);
    u16 light = gbaMix(accent, Rgb15(31, 31, 31), 110);
    u16 shadow = Rgb15(0, 0, 1);
    int x0 = PICTURE_X - 1, y0 = PICTURE_Y - 1;
    int x1 = PICTURE_X + PICTURE_W, y1 = PICTURE_Y + PICTURE_H;
    for (int i = 1; i <= 3; i++)
    {
        int amount = 150 - i * 40;
        for (int x = x0 + i + 1; x <= x1 + i && x < 256; x++)
            dst[(y1 + i) * 256 + x] = gbaMix(dst[(y1 + i) * 256 + x], shadow, amount);
        for (int y = y0 + i + 1; y < y1 + i; y++)
            dst[y * 256 + x1 + i] = gbaMix(dst[y * 256 + x1 + i], shadow, amount);
    }
    gbaFill(dst, x0, y0, x1 - x0 + 1, 1, light);
    gbaFill(dst, x0, y1, x1 - x0 + 1, 1, accent);
    gbaFill(dst, x0, y0, 1, y1 - y0 + 1, light);
    gbaFill(dst, x1, y0, 1, y1 - y0 + 1, accent);
}

static void drawShadowedText(vu16* dst, int x, int y, int maxWidth, const char* text,
    u16 color, const nft2_header_t* font, GbaTextAlign align)
{
    if (!text || !text[0] || !font)
        return;
    gbaText_draw(dst, 192, x + 1, y + 1, maxWidth, text, Rgb15(0, 0, 2), font, align);
    gbaText_draw(dst, 192, x, y, maxWidth, text, color, font, align);
}

/// @brief Loads a 256x192 24 bit BMP straight into both frames.
static bool loadCustomBorder()
{
    // static: the ARM7 reads the card into it, and it cannot see the DTCM stack
    static File file;
    if (file.Open(CUSTOM_BORDER_PATH, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return false;
    static u8 header[54];
    bool ok = false;
    u8* row = nullptr;
    do
    {
        if (!file.ReadExact(header, sizeof(header)) || header[0] != 'B' || header[1] != 'M')
            break;
        u32 dataOffset = header[10] | (header[11] << 8) | (header[12] << 16) | (header[13] << 24);
        s32 width = header[18] | (header[19] << 8) | (header[20] << 16) | (header[21] << 24);
        s32 height = header[22] | (header[23] << 8) | (header[24] << 16) | (header[25] << 24);
        u16 bpp = header[28] | (header[29] << 8);
        u32 compression = header[30] | (header[31] << 8) | (header[32] << 16) | (header[33] << 24);
        bool bottomUp = height > 0;
        if (height < 0)
            height = -height;
        if (width != 256 || height != 192 || bpp != 24 || compression != 0)
            break;
        if (file.Seek(dataOffset) != FR_OK)
            break;
        row = (u8*)malloc(256 * 3);
        if (!row)
            break;
        ok = true;
        for (int y = 0; y < 192 && ok; y++)
        {
            // 256 px of 3 bytes: rows need no padding
            if (!file.ReadExact(row, 256 * 3))
            {
                ok = false;
                break;
            }
            int dy = bottomUp ? 191 - y : y;
            for (int x = 0; x < 256; x++)
            {
                u16 color = Rgb15(row[x * 3 + 2] >> 3, row[x * 3 + 1] >> 3, row[x * 3] >> 3);
                BORDER_FB_0[dy * 256 + x] = color;
                BORDER_FB_1[dy * 256 + x] = color;
            }
        }
    } while (false);
    free(row);
    file.Close();
    return ok;
}

static void formatDate(char* dst, int length)
{
    static const char* const kDays[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
    static const char* const kMonths[] = { "January", "February", "March", "April", "May", "June",
        "July", "August", "September", "October", "November", "December" };
    rtc_datetime_t dateTime;
    rtc_readDateTime(&dateTime);
    auto bcd = [] (u8 value) { return (value >> 4) * 10 + (value & 15); };
    int year = 2000 + bcd(dateTime.date.year);
    int month = bcd(dateTime.date.month);
    int day = bcd(dateTime.date.monthDay);
    if (month < 1 || month > 12)
        month = 1;
    if (day < 1 || day > 31)
        day = 1;
    // the RTC's own weekday counter is whatever the firmware made it, so work
    // the weekday out from the date (Sakamoto)
    static const int kOffsets[] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };
    int y = month < 3 ? year - 1 : year;
    int weekday = (y + y / 4 - y / 100 + y / 400 + kOffsets[month - 1] + day) % 7;
    // the date and the weekday only: nothing redraws the border in GBA mode,
    // so a time would stand still
    mini_snprintf(dst, length, "%s, %d %s", kDays[weekday], day, kMonths[month - 1]);
}

static void waitVBlankPolled()
{
    while (*(vu16*)0x04000006 >= 192);
    while (*(vu16*)0x04000006 < 192);
}

void gbaBoot_start(bool bottomScreen, const GbaBootBorder& border)
{
    // the date comes from the ARM7, so ask while interrupts still run
    char date[48];
    formatDate(date, sizeof(date));

    // fade both screens to black
    for (int fade = 0; fade <= 16; fade += 2)
    {
        VBlank::Wait();
        REG_MASTER_BRIGHT_A = 0x8000 | fade;
        REG_MASTER_BRIGHT_B = 0x8000 | fade;
    }

    // From here on nothing else may touch the display: no vblank or vcount
    // handler streaming textures and sprites behind our back. The FIFO
    // interrupt stays on, since the SD card is read through the ARM7.
    rtos_disableIrqMask(RTOS_IRQ_VBLANK | RTOS_IRQ_VCOUNT);
    waitVBlankPolled();

    REG_DISPCNT_A = 0;
    REG_DISPCNT_B = 0;
    REG_BLDCNT_A = 0;
    mem_setVramAMapping(MEM_VRAM_AB_MAIN_BG_00000);
    mem_setVramBMapping(MEM_VRAM_AB_MAIN_BG_20000);
    bool custom = loadCustomBorder();
    REG_BG3CNT_A = BG3CNT_BMP16_256;
    *(vu16*)0x04000030 = 0x100; *(vu16*)0x04000032 = 0; *(vu16*)0x04000034 = 0; *(vu16*)0x04000036 = 0x100;
    *(vu32*)0x04000038 = 0; *(vu32*)0x0400003C = 0;

    if (!custom)
    {
        drawBackdrop(BORDER_FB_0, 0, border);
        drawBackdrop(BORDER_FB_1, 1, border);
    }
    u16 text = Rgb15(29, 29, 30);
    u16 dim = gbaMix(Rgb15(22, 23, 25), Rgb15(border.accentR >> 3, border.accentG >> 3, border.accentB >> 3), 60);
    for (int frame = 0; frame < 2; frame++)
    {
        vu16* fb = frame == 0 ? BORDER_FB_0 : BORDER_FB_1;
        drawFrame(fb, border);
        // the margins are 16 px; a 10 px font sits on y 2
        drawShadowedText(fb, 9, 2, 150, date, text, border.font, GbaTextAlign::Left);
        drawShadowedText(fb, 247, 2, 86, border.title, dim, border.font, GbaTextAlign::Right);
    }
    REG_DISPCNT_A = DISPCNT_BITMAP_BG3;

    // the GBA picture goes to the screen engine A shows on
    if (bottomScreen)
        REG_POWCNT &= ~POWCNT_DISP_MAIN_TOP_SUB_BOTTOM;
    else
        REG_POWCNT |= POWCNT_DISP_MAIN_TOP_SUB_BOTTOM;
    waitVBlankPolled();
    REG_MASTER_BRIGHT_A = 0;

    // hand the slot to the ARM7, which the GBA side becomes
    REG_EXMEMCNT_GBA |= 0x80;
    ipc_sendFifoMessage(IPC_CHANNEL_GBA, IPC_GBA_SWITCH | (bottomScreen ? IPC_GBA_BOTTOM : 0));
    REG_IME = 0;

    // the ARM7 takes it from here; the ARM9 is switched off with GBA mode
    while (true)
        asm volatile("nop");
}
