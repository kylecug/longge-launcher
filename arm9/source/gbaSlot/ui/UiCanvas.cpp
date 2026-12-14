#include <malloc.h>
#include "common.h"
#include <string.h>
#include <stdlib.h>
#include "UiCanvas.h"

// 4 bit coverage (0..15) to 0..32
static const u8 kAlpha16[16] = { 0, 2, 4, 6, 9, 11, 13, 15, 17, 19, 21, 23, 26, 28, 30, 32 };

UiCanvas::UiCanvas()
{
    _px = (u16*)memalign(32, W * H * 2);
    ResetClip();
    if (_px)
        memset(_px, 0, W * H * 2);
}

UiCanvas::~UiCanvas()
{
    free(_px);
}

void UiCanvas::SetClip(int x, int y, int w, int h)
{
    _cx0 = x < 0 ? 0 : x;
    _cy0 = y < 0 ? 0 : y;
    _cx1 = x + w > W ? W : x + w;
    _cy1 = y + h > H ? H : y + h;
}

void UiCanvas::ResetClip()
{
    _cx0 = 0;
    _cy0 = 0;
    _cx1 = W;
    _cy1 = H;
}

bool UiCanvas::Clip(int& x, int& y, int& w, int& h) const
{
    if (x < _cx0) { w -= _cx0 - x; x = _cx0; }
    if (y < _cy0) { h -= _cy0 - y; y = _cy0; }
    if (x + w > _cx1) w = _cx1 - x;
    if (y + h > _cy1) h = _cy1 - y;
    return w > 0 && h > 0;
}

void UiCanvas::Fill(int x, int y, int w, int h, u16 color, int alpha)
{
    if (alpha <= 0 || !Clip(x, y, w, h))
        return;
    color |= 0x8000;
    if (alpha >= 32)
    {
        u32 pair = color | ((u32)color << 16);
        for (int row = 0; row < h; row++)
        {
            u16* p = _px + (y + row) * W + x;
            int n = w;
            if (((u32)p & 2) && n > 0)
            {
                *p++ = color;
                n--;
            }
            u32* q = (u32*)p;
            for (; n >= 8; n -= 8)
            {
                q[0] = pair; q[1] = pair; q[2] = pair; q[3] = pair;
                q += 4;
            }
            for (; n >= 2; n -= 2)
                *q++ = pair;
            if (n)
                *(u16*)q = color;
        }
        return;
    }
    // blend: the source part is the same for every pixel
    u32 s = (color | (color << 16)) & 0x03E07C1F;
    s *= alpha;
    int keep = 32 - alpha;
    for (int row = 0; row < h; row++)
    {
        u16* p = _px + (y + row) * W + x;
        for (int col = 0; col < w; col++)
        {
            u32 d = p[col];
            d = (d | (d << 16)) & 0x03E07C1F;
            d = ((d * keep + s) >> 5) & 0x03E07C1F;
            p[col] = (u16)(0x8000 | ((d | (d >> 16)) & 0x7FFF));
        }
    }
}

void UiCanvas::GradientV(int x, int y, int w, int h, u16 top, u16 bottom)
{
    if (h <= 0)
        return;
    for (int row = 0; row < h; row++)
    {
        // a 2x2 ordered dither between the two nearest steps keeps 15 bit gradients smooth
        int t = h > 1 ? row * 32 * 4 / (h - 1) : 0;
        int base = t >> 2, frac = t & 3;
        u16 c0 = uiBlend(top, bottom, base > 32 ? 32 : base);
        u16 c1 = uiBlend(top, bottom, base + 1 > 32 ? 32 : base + 1);
        int yy = y + row, xx = x, ww = w, hh = 1;
        if (!Clip(xx, yy, ww, hh))
            continue;
        u16* p = _px + yy * W + xx;
        // a 2x2 Bayer pattern: frac of 4 pixels take the next step
        static const u8 kBayer[2][2] = { { 0, 2 }, { 3, 1 } };
        u16 even = frac > kBayer[yy & 1][0] ? c1 : c0;
        u16 odd = frac > kBayer[yy & 1][1] ? c1 : c0;
        for (int col = 0; col < ww; col++)
            p[col] = ((xx + col) & 1) ? odd : even;
    }
}

// The coverage of the corner cells of a rounded rectangle, 4x4 samples a cell:
// sCorner[r][j][i] for the cell i, j counted from the corner (0..r-1).
#define UI_MAX_RADIUS 16
static u8* sCorner[UI_MAX_RADIUS + 1];

static const u8* cornerTable(int r)
{
    if (r > UI_MAX_RADIUS)
        r = UI_MAX_RADIUS;
    if (sCorner[r])
        return sCorner[r];
    u8* table = (u8*)malloc(r * r > 0 ? r * r : 1);
    int limit = 64 * r * r;
    for (int j = 0; j < r; j++)
    {
        for (int i = 0; i < r; i++)
        {
            int count = 0;
            for (int l = 0; l < 4; l++)
            {
                int sy = 8 * r - 8 * j - (2 * l + 1);
                for (int k = 0; k < 4; k++)
                {
                    int sx = 8 * r - 8 * i - (2 * k + 1);
                    if (sx * sx + sy * sy <= limit)
                        count++;
                }
            }
            table[j * r + i] = (u8)(count * 2);
        }
    }
    sCorner[r] = table;
    return table;
}

static inline void blendPixel(u16* p, u16 color, int alpha)
{
    if (alpha >= 32)
        *p = color;
    else if (alpha > 0)
        *p = uiBlend(*p, color, alpha);
}

void UiCanvas::RoundRect(int x, int y, int w, int h, int r, u16 color, int alpha)
{
    if (w <= 0 || h <= 0 || alpha <= 0)
        return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r > UI_MAX_RADIUS) r = UI_MAX_RADIUS;
    color |= 0x8000;
    if (r <= 0)
    {
        Fill(x, y, w, h, color, alpha);
        return;
    }
    // the middle band, then the rows of the corners
    Fill(x, y + r, w, h - 2 * r, color, alpha);
    Fill(x + r, y, w - 2 * r, r, color, alpha);
    Fill(x + r, y + h - r, w - 2 * r, r, color, alpha);
    const u8* table = cornerTable(r);
    for (int j = 0; j < r; j++)
    {
        for (int i = 0; i < r; i++)
        {
            int a = table[j * r + i] * alpha >> 5;
            if (!a)
                continue;
            int px[4] = { x + i, x + w - 1 - i, x + i, x + w - 1 - i };
            int py[4] = { y + j, y + j, y + h - 1 - j, y + h - 1 - j };
            for (int c = 0; c < 4; c++)
            {
                if (px[c] < _cx0 || px[c] >= _cx1 || py[c] < _cy0 || py[c] >= _cy1)
                    continue;
                blendPixel(_px + py[c] * W + px[c], color, a);
            }
        }
    }
}

void UiCanvas::RoundRectStroke(int x, int y, int w, int h, int r, u16 color, int alpha)
{
    if (w <= 2 || h <= 2 || alpha <= 0)
        return;
    if (r > w / 2) r = w / 2;
    if (r > h / 2) r = h / 2;
    if (r > UI_MAX_RADIUS) r = UI_MAX_RADIUS;
    color |= 0x8000;
    if (r <= 1)
    {
        Fill(x, y, w, 1, color, alpha);
        Fill(x, y + h - 1, w, 1, color, alpha);
        Fill(x, y + 1, 1, h - 2, color, alpha);
        Fill(x + w - 1, y + 1, 1, h - 2, color, alpha);
        return;
    }
    Fill(x + r, y, w - 2 * r, 1, color, alpha);
    Fill(x + r, y + h - 1, w - 2 * r, 1, color, alpha);
    Fill(x, y + r, 1, h - 2 * r, color, alpha);
    Fill(x + w - 1, y + r, 1, h - 2 * r, color, alpha);
    // the corners: the ring between the outer arc and the arc one pixel in
    const u8* outer = cornerTable(r);
    const u8* inner = cornerTable(r - 1);
    for (int j = 0; j < r; j++)
    {
        for (int i = 0; i < r; i++)
        {
            int o = outer[j * r + i];
            int in = (i >= 1 && j >= 1) ? inner[(j - 1) * (r - 1) + (i - 1)] : 0;
            int a = (o - in) * alpha >> 5;
            if (a <= 0)
                continue;
            int px[4] = { x + i, x + w - 1 - i, x + i, x + w - 1 - i };
            int py[4] = { y + j, y + j, y + h - 1 - j, y + h - 1 - j };
            for (int c = 0; c < 4; c++)
            {
                if (px[c] < _cx0 || px[c] >= _cx1 || py[c] < _cy0 || py[c] >= _cy1)
                    continue;
                blendPixel(_px + py[c] * W + px[c], color, a);
            }
        }
    }
}

void UiCanvas::Shadow(int x, int y, int w, int h, int r, int strength)
{
    // three soft rings under the shape, a little lower than it
    for (int k = 3; k >= 1; k--)
        RoundRect(x - k, y - k + 2, w + 2 * k, h + 2 * k, r + k, 0x8000, strength / k);
}

void UiCanvas::Circle(int cx, int cy, int r, u16 color, int alpha)
{
    // the circle's centre is the corner between pixels cx-1 and cx
    RoundRect(cx - r, cy - r, 2 * r, 2 * r, r, color, alpha);
}

void UiCanvas::Mask4(const u8* data, int w, int h, int x, int y, u16 color, int alpha)
{
    if (!data || alpha <= 0)
        return;
    color |= 0x8000;
    int stride = (w + 1) >> 1;
    for (int row = 0; row < h; row++)
    {
        int fy = y + row;
        if (fy < _cy0 || fy >= _cy1)
            continue;
        const u8* src = data + row * stride;
        u16* line = _px + fy * W;
        for (int col = 0; col < w; col++)
        {
            int fx = x + col;
            if (fx < _cx0 || fx >= _cx1)
                continue;
            int v = (src[col >> 1] >> ((col & 1) * 4)) & 15;
            if (!v)
                continue;
            int a = kAlpha16[v] * alpha >> 5;
            blendPixel(line + fx, color, a);
        }
    }
}

void UiCanvas::Mask8(const u8* data, int stride, int w, int h, int x, int y, u16 color, int alpha)
{
    if (!data || alpha <= 0)
        return;
    color |= 0x8000;
    int x0 = x, y0 = y, ww = w, hh = h;
    if (!Clip(x0, y0, ww, hh))
        return;
    int sx = x0 - x, sy = y0 - y;
    for (int row = 0; row < hh; row++)
    {
        const u8* src = data + (sy + row) * stride + sx;
        u16* line = _px + (y0 + row) * W + x0;
        for (int col = 0; col < ww; col++)
        {
            u32 v = src[col];
            if (!v)
                continue;
            int a = kAlpha16[v >> 4];
            if (alpha < 32)
                a = a * alpha >> 5;
            blendPixel(line + col, color, a);
        }
    }
}

void UiCanvas::Blit(const u16* image, int w, int h, int x, int y, int num, int den)
{
    if (!image || num <= 0 || den <= 0)
        return;
    int dw = w * num / den, dh = h * num / den;
    int x0 = x, y0 = y, ww = dw, hh = dh;
    if (!Clip(x0, y0, ww, hh))
        return;
    for (int row = 0; row < hh; row++)
    {
        int sy = (y0 - y + row) * den / num;
        const u16* src = image + sy * w;
        u16* line = _px + (y0 + row) * W + x0;
        if (num == den)
        {
            memcpy(line, src + (x0 - x), ww * 2);
            continue;
        }
        for (int col = 0; col < ww; col++)
            line[col] = src[(x0 - x + col) * den / num] | 0x8000;
    }
}

void UiCanvas::CopyFrom(const UiCanvas& src)
{
    memcpy(_px, src._px, W * H * 2);
}

void UiCanvas::CopyRect(const UiCanvas& src, int x, int y, int w, int h)
{
    if (!Clip(x, y, w, h))
        return;
    for (int row = 0; row < h; row++)
        memcpy(_px + (y + row) * W + x, src._px + (y + row) * W + x, w * 2);
}

void UiCanvas::DimFrom(const UiCanvas& src, int amount)
{
    // dst = src * (32 - amount) / 32, two pixels at a time
    int keep = 32 - amount;
    const u32* s = (const u32*)src._px;
    u32* d = (u32*)_px;
    for (int i = 0; i < W * H / 2; i++)
    {
        u32 v = s[i];
        u32 lo = v & 0xFFFF, hi = v >> 16;
        lo = (lo | (lo << 16)) & 0x03E07C1F;
        hi = (hi | (hi << 16)) & 0x03E07C1F;
        lo = (lo * keep >> 5) & 0x03E07C1F;
        hi = (hi * keep >> 5) & 0x03E07C1F;
        d[i] = (0x8000 | ((lo | (lo >> 16)) & 0x7FFF)) | ((0x8000 | ((hi | (hi >> 16)) & 0x7FFF)) << 16);
    }
}
