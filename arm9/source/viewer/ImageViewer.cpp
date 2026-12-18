#include "common.h"
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <libtwl/gfx/gfx.h>
#include "fat/ff.h"
#include "gui/KeySounds.h"
#include "VBlank.h"
#include "ViewerGfx.h"
#include "ImageViewer.h"

using vgfx::TextFont;

ImageViewer* ImageViewer::sCurrent = nullptr;

#define RGB15C(r, g, b) ((u16)((r) | ((g) << 5) | ((b) << 10) | 0x8000))

static constexpr u16 kBg = RGB15C(2, 2, 3);          // letterbox and transparency
static constexpr u16 kTopBgHi = RGB15C(4, 5, 7);
static constexpr u16 kTopBgLo = RGB15C(1, 1, 2);
static constexpr u16 kText = RGB15C(30, 30, 31);
static constexpr u16 kDim = RGB15C(18, 19, 21);
static constexpr u16 kAccent = RGB15C(11, 20, 31);
static constexpr u16 kPanel = RGB15C(1, 1, 2);
static constexpr u16 kChip = RGB15C(7, 8, 10);
static constexpr u16 kTrack = RGB15C(7, 8, 10);

static constexpr int kThumbBoxX = 10, kThumbBoxY = 10, kThumbBoxW = 236, kThumbBoxH = 112;
static constexpr u32 kMaxPixels = 768 * 1024;

// ---------------------------------------------------------------------------------------
// 16 bit drawing

static u8 sScratch[256 * 20] __attribute__((aligned(4)));

static inline u16 mix(u16 a, u16 b, int t)
{
    return vgfx::Mix(a, b, t);
}

static inline u16 darken(u16 p)
{
    return ((p >> 1) & 0x3DEF) | 0x8000;
}

/// Draws text with antialiasing over whatever is there. Returns its width.
static int text16(u16* dst, int dw, int dh, int x, int y, const char* s, u16 color, int maxW = 0,
    int alpha = 16, bool small = false)
{
    memset(sScratch, 0, sizeof(sScratch));
    vgfx::Canvas8 c { sScratch, 256, 20 };
    int w = small ? TextFont::DrawSmall(c, 0, 1, s, 0) : TextFont::DrawUtf8(c, 0, 1, s, 0, maxW);
    int cols = w + 3;
    if (cols > 256)
        cols = 256;
    for (int gy = 0; gy < 20; gy++)
    {
        int py = y + gy - 1;
        if (py < 0 || py >= dh)
            continue;
        const u8* src = sScratch + gy * 256;
        u16* row = dst + py * 256;
        for (int gx = 0; gx < cols; gx++)
        {
            int v = src[gx];
            if (!v)
                continue;
            int px = x + gx;
            if (px < 0 || px >= dw)
                continue;
            row[px] = mix(row[px], color, (v + 1) * alpha >> 4);
        }
    }
    return w;
}

static int measure(const char* s, bool small = false)
{
    return small ? TextFont::MeasureSmall(s) : TextFont::MeasureUtf8(s);
}

// how much of pixel (px, py) inside a corner of radius r lies within the arc, 0..16
static int corner(int px, int py, int r)
{
    int inside = 0;
    for (int sy = 0; sy < 4; sy++)
    {
        for (int sx = 0; sx < 4; sx++)
        {
            int dx = (px * 4 + sx) * 2 + 1 - r * 8;
            int dy = (py * 4 + sy) * 2 + 1 - r * 8;
            if (dx * dx + dy * dy <= r * r * 64)
                inside++;
        }
    }
    return inside;
}

/// Rounded box blended over what is there, alpha 0..16, smooth corners.
static void panel16(u16* dst, int dw, int dh, int x, int y, int w, int h, int r, u16 color, int alpha)
{
    if (r * 2 > h) r = h / 2;
    if (r * 2 > w) r = w / 2;
    for (int yy = 0; yy < h; yy++)
    {
        int py = y + yy;
        if (py < 0 || py >= dh)
            continue;
        u16* row = dst + py * 256;
        int cy = yy < r ? yy : (yy >= h - r ? h - 1 - yy : -1);
        for (int xx = 0; xx < w; xx++)
        {
            int px = x + xx;
            if (px < 0 || px >= dw)
                continue;
            int a = alpha;
            if (cy >= 0)
            {
                int cx = xx < r ? xx : (xx >= w - r ? w - 1 - xx : -1);
                if (cx >= 0)
                {
                    int cov = corner(cx, cy, r);
                    if (!cov)
                        continue;
                    a = alpha * cov >> 4;
                }
            }
            row[px] = a >= 16 ? color : mix(row[px], color, a);
        }
    }
}

static void fill16(u16* dst, int x, int y, int w, int h, u16 color)
{
    u32 pair = color | (color << 16);
    for (int yy = y; yy < y + h; yy++)
    {
        u16* row = dst + yy * 256 + x;
        int n = w;
        if (((u32)row & 2) && n)
        {
            *row++ = color;
            n--;
        }
        u32* r32 = (u32*)row;
        for (; n >= 2; n -= 2)
            *r32++ = pair;
        if (n)
            *(u16*)r32 = color;
    }
}

static void buttonChip(u16* dst, int x, int y, const char* label)
{
    int lw = measure(label, true);
    int w = lw + 7 < 13 ? 13 : lw + 7;
    panel16(dst, 256, 192, x, y, w, 13, 6, kChip, 16);
    text16(dst, 256, 192, x + (w - lw) / 2, y + 2, label, kText, 0, 16, true);
}

static int hint(u16* dst, int x, int y, const char* key, const char* label)
{
    buttonChip(dst, x, y, key);
    x += measure(key, true) + 7 < 13 ? 13 : measure(key, true) + 7;
    x += 2;
    x += text16(dst, 256, 192, x, y - 2, label, kDim);
    return x + 7;
}

static void formatSize(char* out, u32 bytes)
{
    if (bytes >= 1024 * 1024)
        sprintf(out, "%lu.%lu MB", (unsigned long)(bytes / (1024 * 1024)), (unsigned long)((bytes % (1024 * 1024)) * 10 / (1024 * 1024)));
    else if (bytes >= 1024)
        sprintf(out, "%lu KB", (unsigned long)((bytes + 512) / 1024));
    else
        sprintf(out, "%lu B", (unsigned long)bytes);
}

static float easeOut(float t)
{
    float u = 1 - t;
    return 1 - u * u * u;
}

// ---------------------------------------------------------------------------------------
// folder

static const char* sSortPool;

static int naturalCompare(const char* a, const char* b)
{
    while (*a && *b)
    {
        if (*a >= '0' && *a <= '9' && *b >= '0' && *b <= '9')
        {
            while (*a == '0') a++;
            while (*b == '0') b++;
            const char* ea = a;
            const char* eb = b;
            while (*ea >= '0' && *ea <= '9') ea++;
            while (*eb >= '0' && *eb <= '9') eb++;
            if (ea - a != eb - b)
                return (ea - a) - (eb - b);
            for (; a < ea; a++, b++)
                if (*a != *b)
                    return *a - *b;
            continue;
        }
        int ca = (u8)*a, cb = (u8)*b;
        if (ca >= 'A' && ca <= 'Z') ca += 32;
        if (cb >= 'A' && cb <= 'Z') cb += 32;
        if (ca != cb)
            return ca - cb;
        a++;
        b++;
    }
    return (u8)*a - (u8)*b;
}

static bool isPictureName(const char* name)
{
    const char* dot = strrchr(name, '.');
    if (!dot || name[0] == '.')
        return false;
    dot++;
    return !strcasecmp(dot, "bmp") || !strcasecmp(dot, "png") || !strcasecmp(dot, "jpg") || !strcasecmp(dot, "jpeg");
}

static u32* sSortSizes;

void ImageViewer::ListFolder(const char* path)
{
    static DIR dir;
    static FILINFO info;
    const char* slash = strrchr(path, '/');
    const char* name = slash ? slash + 1 : path;
    int dirLen = slash ? slash - path : 0;
    if (dirLen >= (int)sizeof(_dir))
        dirLen = sizeof(_dir) - 1;
    memcpy(_dir, path, dirLen);
    _dir[dirLen] = 0;

    u32 poolSize = 0, poolCap = 4096;
    int cap = 64;
    _namePool = (char*)malloc(poolCap);
    _nameOffsets = (u32*)malloc(cap * 4);
    _sizes = (u32*)malloc(cap * 4);
    _count = 0;
    if (f_opendir(&dir, dirLen ? _dir : "/") == FR_OK)
    {
        while (f_readdir(&dir, &info) == FR_OK && info.fname[0] && _count < 2000)
        {
            if (info.fattrib & (AM_DIR | AM_HID | AM_SYS))
                continue;
            if (!isPictureName(info.fname))
                continue;
            u32 len = strlen(info.fname) + 1;
            if (poolSize + len > poolCap)
            {
                poolCap *= 2;
                char* p = (char*)realloc(_namePool, poolCap);
                if (!p) break;
                _namePool = p;
            }
            if (_count == cap)
            {
                cap *= 2;
                u32* o = (u32*)realloc(_nameOffsets, cap * 4);
                u32* s = (u32*)realloc(_sizes, cap * 4);
                if (o) _nameOffsets = o;
                if (s) _sizes = s;
                if (!o || !s) break;
            }
            memcpy(_namePool + poolSize, info.fname, len);
            _nameOffsets[_count] = poolSize;
            _sizes[_count] = info.fsize;
            poolSize += len;
            _count++;
        }
        f_closedir(&dir);
    }

    // sort by name, numbers by value (2 before 10); sizes move along
    struct Entry { u32 offset; u32 size; };
    Entry* entries = (Entry*)malloc(sizeof(Entry) * (_count ? _count : 1));
    if (entries)
    {
        for (int i = 0; i < _count; i++)
            entries[i] = { _nameOffsets[i], _sizes[i] };
        sSortPool = _namePool;
        qsort(entries, _count, sizeof(Entry), [](const void* a, const void* b)
        {
            return naturalCompare(sSortPool + ((const Entry*)a)->offset, sSortPool + ((const Entry*)b)->offset);
        });
        for (int i = 0; i < _count; i++)
        {
            _nameOffsets[i] = entries[i].offset;
            _sizes[i] = entries[i].size;
        }
        free(entries);
    }
    (void)sSortSizes;

    _index = -1;
    for (int i = 0; i < _count; i++)
    {
        if (!strcasecmp(_namePool + _nameOffsets[i], name))
        {
            _index = i;
            break;
        }
    }
    // a folder ("…/") opens on its first picture, as a manual does
    if (_index < 0 && name[0] == 0 && _count > 0)
        _index = 0;
    if (_index < 0)
    {
        // not listed (hidden, or a name we don't recognise): view it alone
        free(_namePool);
        _namePool = (char*)malloc(strlen(name) + 1);
        strcpy(_namePool, name);
        _nameOffsets[0] = 0;
        _sizes[0] = 0;
        _count = 1;
        _index = 0;
    }
}

// ---------------------------------------------------------------------------------------

ImageViewer::~ImageViewer()
{
    Close();
}

void ImageViewer::Close()
{
    FreePicture();
    free(_namePool);
    _namePool = nullptr;
    free(_nameOffsets);
    _nameOffsets = nullptr;
    free(_sizes);
    _sizes = nullptr;
    free(_topCache);
    _topCache = nullptr;
    free(_thumb);
    _thumb = nullptr;
    _count = 0;
    sCurrent = nullptr;
}

void ImageViewer::FreePicture()
{
    _pic.Free();
    for (int k = 1; k < 4; k++)
    {
        free(_mips[k]);
        _mips[k] = nullptr;
    }
    free(_fit);
    _fit = nullptr;
    _fitW = _fitH = 0;
    _levelCount = 0;
}

bool ImageViewer::Open(const char* path)
{
    sCurrent = this;
    _buffers[0] = (u16*)0x06000000;
    _buffers[1] = (u16*)0x06020000;
    _topCache = (u16*)malloc(256 * 192 * 2);
    if (!_topCache)
        return false;
    ListFolder(path);

    // both screens as 16 bit bitmaps
    *(vu16*)0x05000000 = kBg;
    *(vu16*)0x05000400 = kBg;
    REG_DISPCNT_SUB = 0x10000 | 5 | (1 << 11);
    *(vu16*)0x0400100E = (1 << 7) | (1 << 2) | (1 << 14);
    *(vs16*)0x04001030 = 256;
    *(vs16*)0x04001032 = 0;
    *(vs16*)0x04001034 = 0;
    *(vs16*)0x04001036 = 256;
    *(vs32*)0x04001038 = 0;
    *(vs32*)0x0400103C = 0;

    _front = 0;
    _anim = Anim::None;
    ShowLoading(true);
    VBlank::Wait();
    Apply();
    // fade in on the loading screen, so a big picture doesn't keep the screens dark
    for (int i = 16; i >= 0; i -= 2)
    {
        REG_MASTER_BRIGHT = 0x4000 | i;
        REG_MASTER_BRIGHT_SUB = 0x4000 | i;
        VBlank::Wait();
    }
    Load(_index, 0);
    _input.SwallowHeld();
    return true;
}

void ImageViewer::ProgressThunk(int progress)
{
    if (sCurrent)
        sCurrent->ShowProgress(progress);
}

static int sBarX, sBarY, sBarW;

void ImageViewer::ShowLoading(bool firstOpen)
{
    _loadingFull = firstOpen || _error != PictureError::None;
    _progressShown = -1;
    const char* name = _namePool + _nameOffsets[_index];
    u16* dst = _buffers[_front];
    int vw = ViewW(), vh = ViewH();
    if (_loadingFull)
    {
        fill16(dst, 0, 0, 256, 256, kBg);
        int tw = measure("正在打开");
        text16(dst, vw, vh, (vw - tw) / 2, vh / 2 - 34, "正在打开", kText);
        int nw = measure(name);
        if (nw > vw - 32) nw = vw - 32;
        text16(dst, vw, vh, (vw - nw) / 2, vh / 2 - 14, name, kDim, vw - 32);
        sBarW = vw - 96;
        sBarX = 48;
        sBarY = vh / 2 + 12;
    }
    else
    {
        // a small card over the current picture
        int cw = vw - 48, ch = 40;
        int cx = 24, cy = vh - ch - 10;
        panel16(dst, vw, vh, cx, cy, cw, ch, 10, kPanel, 13);
        text16(dst, vw, vh, cx + 12, cy + 5, name, kText, cw - 24);
        sBarX = cx + 12;
        sBarW = cw - 24;
        sBarY = cy + 27;
    }
    panel16(dst, vw, vh, sBarX, sBarY, sBarW, 4, 2, kTrack, 16);

    // top screen: details now, the thumbnail once decoded
    RenderTopStatic();
    memcpy((void*)0x06200000, _topCache, 256 * 192 * 2);
}

void ImageViewer::ShowProgress(int progress)
{
    int w = sBarW * progress >> 8;
    if (w < 4 || w <= _progressShown)
        return;
    _progressShown = w;
    panel16(_buffers[_front], ViewW(), ViewH(), sBarX, sBarY, w, 4, 2, kAccent, 16);
}

void ImageViewer::Load(int index, int direction)
{
    _index = index;
    _oldRotation = _rotation;
    _vx = _vy = 0;
    FreePicture();
    if (!_loadingFull || direction != 0)
        ShowLoading(false);
    char path[512];
    const char* name = _namePool + _nameOffsets[_index];
    if (_dir[0])
        snprintf(path, sizeof(path), "%s/%s", _dir, name);
    else
        snprintf(path, sizeof(path), "/%s", name);
    _error = DecodePicture(path, kMaxPixels, kBg, _pic, ProgressThunk);
    if (_error == PictureError::None)
        Prepare();
    RenderTopStatic();
    memcpy((void*)0x06200000, _topCache, 256 * 192 * 2);
    RenderTopThumb();

    // the new picture fades and slides in over the old one
    u16* back = _buffers[_front ^ 1];
    _overlayAlpha = 16;
    _overlayTimer = 150;
    if (_error == PictureError::None)
    {
        RenderView(back);
        RenderOverlay(back);
    }
    else
        RenderMessage(back);
    _anim = Anim::Crossfade;
    _animFrame = 0;
    _animFrames = 14;
    _slideDir = direction;
    _swap = false;
    _dirty = false;
    _topDirty = false;
    _loadingFull = false;
}

void ImageViewer::BuildLevels()
{
    int w = _pic.width, h = _pic.height;
    float fit = (float)ViewW() / w;
    float fy = (float)ViewH() / h;
    if (fy < fit)
        fit = fy;
    if (fit >= 1)
    {
        fit = (int)fit;
        if (fit > 4)
            fit = 4;
    }
    _fitScale = fit;
    _levelCount = 0;
    _levels[_levelCount++] = fit;
    for (int k = -3; k <= 3; k++)
    {
        float s = k < 0 ? 1.0f / (1 << -k) : (float)(1 << k);
        if ((s > fit * 1.04f) || (s >= 1 && s < fit * 0.96f))
        {
            if (w * s > 16384 || h * s > 16384)
                continue;
            _levels[_levelCount++] = s;
        }
    }
    // sort (few entries)
    for (int i = 1; i < _levelCount; i++)
        for (int j = i; j > 0 && _levels[j] < _levels[j - 1]; j--)
        {
            float t = _levels[j];
            _levels[j] = _levels[j - 1];
            _levels[j - 1] = t;
        }
    for (int i = 0; i < _levelCount; i++)
        if (_levels[i] == fit)
            _fitLevel = i;
}

void ImageViewer::Prepare()
{
    BuildLevels();
    free(_fit);
    _fit = nullptr;
    if (_fitScale < 1)
    {
        _fitW = (int)(_pic.width * _fitScale + 0.5f);
        _fitH = (int)(_pic.height * _fitScale + 0.5f);
        if (_fitW < 1) _fitW = 1;
        if (_fitH < 1) _fitH = 1;
        _fit = (u16*)malloc(_fitW * _fitH * 2);
        if (_fit)
            ResamplePicture(_pic.pixels, _pic.width, _pic.height, _fit, _fitW, _fitH);
    }
    // halves for the zoom levels below 1:1
    int need = 0;
    for (int i = 0; i < _levelCount; i++)
    {
        if (_levels[i] < 0.99f && i != _fitLevel)
        {
            int k = (int)(log2f(1 / _levels[i]) + 0.5f);
            if (k > need)
                need = k;
        }
    }
    _mipW[0] = _pic.width;
    _mipH[0] = _pic.height;
    for (int k = 1; k <= need && k < 4; k++)
    {
        const u16* from = k == 1 ? _pic.pixels : _mips[k - 1];
        if (!from)
            break;
        _mipW[k] = _mipW[k - 1] / 2;
        _mipH[k] = _mipH[k - 1] / 2;
        if (_mipW[k] < 1 || _mipH[k] < 1)
            break;
        if (!_mips[k])
        {
            _mips[k] = (u16*)malloc(_mipW[k] * _mipH[k] * 2);
            if (!_mips[k])
                break;
            HalvePicture(from, _mipW[k - 1], _mipH[k - 1], _mips[k]);
        }
    }
    _level = _fitLevel;
    _cx = _pic.width * 8;
    _cy = _pic.height * 8;
    Clamp();
}

ImageViewer::Source ImageViewer::GetSource() const
{
    Source s;
    float scale = _levels[_level];
    if (_level == _fitLevel && _fitScale < 1 && _fit)
    {
        s = { _fit, _fitW, _fitH, 1, 1, _fitW, _fitH };
    }
    else if (scale < 0.99f)
    {
        int k = (int)(log2f(1 / scale) + 0.5f);
        if (k < 4 && _mips[k])
            s = { _mips[k], _mipW[k], _mipH[k], 1, 1, _mipW[k], _mipH[k] };
        else
            s = { _pic.pixels, _pic.width, _pic.height, 1, 1 << k, _pic.width >> k, _pic.height >> k };
    }
    else
    {
        int m = (int)(scale + 0.5f);
        s = { _pic.pixels, _pic.width, _pic.height, m, 1, _pic.width * m, _pic.height * m };
    }
    return s;
}

void ImageViewer::Clamp()
{
    if (!_pic.pixels || _levelCount == 0)
        return;
    Source s = GetSource();
    int vw = ViewW(), vh = ViewH();
    // picture pixel (1/16) to level pixel: * levelW / (width * 16)
    if (s.levelW <= vw)
        _cx = _pic.width * 8;
    else
    {
        s64 ox = (s64)_cx * s.levelW / (_pic.width * 16) - vw / 2;
        if (ox < 0) ox = 0;
        if (ox > s.levelW - vw) ox = s.levelW - vw;
        s64 cx = (ox + vw / 2) * _pic.width * 16 / s.levelW;
        // keep the fraction when not at an edge, so slow pans stay smooth
        if (ox > 0 && ox < s.levelW - vw)
            cx = _cx;
        _cx = cx;
    }
    if (s.levelH <= vh)
        _cy = _pic.height * 8;
    else
    {
        s64 oy = (s64)_cy * s.levelH / (_pic.height * 16) - vh / 2;
        if (oy < 0) oy = 0;
        if (oy > s.levelH - vh) oy = s.levelH - vh;
        s64 cy = (oy + vh / 2) * _pic.height * 16 / s.levelH;
        if (oy > 0 && oy < s.levelH - vh)
            cy = _cy;
        _cy = cy;
    }
}

static ITCM_CODE void copyRow(u16* out, const u16* src, int n)
{
    for (int i = 0; i < n; i++)
        out[i] = src[i];
}

static ITCM_CODE void magnifyRow(u16* out, const u16* src, int n, int m, int phase)
{
    u16 p = *src++;
    int left = m - phase;
    for (int i = 0; i < n; i++)
    {
        out[i] = p;
        if (--left == 0)
        {
            p = *src++;
            left = m;
        }
    }
}

static ITCM_CODE void stepRow(u16* out, const u16* src, int n, int step)
{
    for (int i = 0; i < n; i++, src += step)
        out[i] = *src;
}

void ImageViewer::RenderView(u16* dst)
{
    int vw = ViewW(), vh = ViewH();
    Source s = GetSource();
    int ox = s.levelW <= vw ? -(vw - s.levelW) / 2 : (int)((s64)_cx * s.levelW / (_pic.width * 16)) - vw / 2;
    int oy = s.levelH <= vh ? -(vh - s.levelH) / 2 : (int)((s64)_cy * s.levelH / (_pic.height * 16)) - vh / 2;
    if (s.levelW > vw)
    {
        if (ox < 0) ox = 0;
        if (ox > s.levelW - vw) ox = s.levelW - vw;
    }
    if (s.levelH > vh)
    {
        if (oy < 0) oy = 0;
        if (oy > s.levelH - vh) oy = s.levelH - vh;
    }
    int xa = ox < 0 ? -ox : 0;
    int xb = s.levelW - ox < vw ? s.levelW - ox : vw;
    for (int y = 0; y < vh; y++)
    {
        u16* out = dst + y * 256;
        int ly = oy + y;
        if (ly < 0 || ly >= s.levelH || xb <= xa)
        {
            fill16(dst, 0, y, vw, 1, kBg);
            continue;
        }
        if (xa > 0)
            fill16(dst, 0, y, xa, 1, kBg);
        if (xb < vw)
            fill16(dst, xb, y, vw - xb, 1, kBg);
        int lx = ox + xa;
        if (s.magnify > 1)
        {
            const u16* row = s.pixels + (ly / s.magnify) * s.w;
            magnifyRow(out + xa, row + lx / s.magnify, xb - xa, s.magnify, lx % s.magnify);
        }
        else if (s.step > 1)
        {
            const u16* row = s.pixels + (ly * s.step) * s.w;
            stepRow(out + xa, row + lx * s.step, xb - xa, s.step);
        }
        else
            copyRow(out + xa, s.pixels + ly * s.w + lx, xb - xa);
    }
    // the rest of the 256x256 layer stays plain, for the turned and zooming views
    if (vh < 256)
        fill16(dst, 0, vh, 256, 256 - vh, kBg);
    if (vw < 256)
        fill16(dst, vw, 0, 256 - vw, vh, kBg);
}

void ImageViewer::RenderOverlay(u16* dst)
{
    if (_overlayAlpha <= 0 || _count == 0)
        return;
    int vw = ViewW(), vh = ViewH();
    char line[200];
    const char* name = _namePool + _nameOffsets[_index];
    int zoom = 0;
    if (_pic.pixels && _pic.fileWidth)
    {
        Source s = GetSource();
        zoom = (int)((s64)s.levelW * 100 / _pic.fileWidth);
    }
    char right[48];
    if (_count > 1)
        snprintf(right, sizeof(right), "%d / %d  ·  %d%%", _index + 1, _count, zoom);
    else
        snprintf(right, sizeof(right), "%d%%", zoom);
    snprintf(line, sizeof(line), "%s", name);
    int rw = measure(right);
    int maxName = vw - 56 - rw;
    int nw = measure(line);
    if (nw > maxName) nw = maxName;
    int w = nw + rw + 34;
    int x = (vw - w) / 2;
    int y = vh - 30;
    panel16(dst, vw, vh, x, y, w, 22, 11, kPanel, _overlayAlpha * 12 >> 4);
    text16(dst, vw, vh, x + 12, y + 3, line, kText, maxName, _overlayAlpha);
    text16(dst, vw, vh, x + 12 + nw + 10, y + 3, right, kDim, 0, _overlayAlpha);
}

void ImageViewer::RenderMessage(u16* dst)
{
    int vw = ViewW(), vh = ViewH();
    fill16(dst, 0, 0, 256, 256, kBg);
    const char* reason;
    switch (_error)
    {
        case PictureError::Unsupported: reason = "不支持该图片格式"; break;
        case PictureError::Progressive: reason = "不支持渐进式 JPEG"; break;
        case PictureError::OutOfMemory: reason = "图片过大，内存不足"; break;
        case PictureError::OpenFailed: reason = "无法读取该文件"; break;
        default: reason = "文件可能已损坏"; break;
    }
    int cw = vw - 40, ch = 86;
    int cx = 20, cy = (vh - ch) / 2;
    panel16(dst, vw, vh, cx, cy, cw, ch, 14, RGB15C(5, 5, 7), 16);
    // a round mark with "!"
    panel16(dst, vw, vh, vw / 2 - 9, cy + 10, 18, 18, 9, RGB15C(31, 17, 9), 16);
    text16(dst, vw, vh, vw / 2 - measure("!") / 2, cy + 11, "!", kText);
    int tw = measure("无法打开该图片");
    text16(dst, vw, vh, (vw - tw) / 2, cy + 33, "无法打开该图片", kText);
    int rw = measure(reason);
    text16(dst, vw, vh, (vw - rw) / 2, cy + 52, reason, kDim);
    const char* hint = _count > 1 ? "L / R 切换图片    B 返回" : "B 返回";
    int hw = measure(hint);
    text16(dst, vw, vh, (vw - hw) / 2, cy + ch + 10, hint, kDim);
}

// ---------------------------------------------------------------------------------------
// top screen

void ImageViewer::RenderTopStatic()
{
    u16* dst = _topCache;
    for (int y = 0; y < 192; y++)
    {
        u16 c = mix(kTopBgHi, kTopBgLo, y * 16 / 191);
        fill16(dst, 0, y, 256, 1, c);
    }
    // thumbnail
    free(_thumb);
    _thumb = nullptr;
    _thumbW = _thumbH = 0;
    if (_pic.pixels)
    {
        const u16* from = _fit ? _fit : _pic.pixels;
        int fw = _fit ? _fitW : _pic.width;
        int fh = _fit ? _fitH : _pic.height;
        float s = (float)kThumbBoxW / _pic.width;
        float sy = (float)kThumbBoxH / _pic.height;
        if (sy < s) s = sy;
        if (s >= 1)
        {
            s = (int)s;
            if (s > 4) s = 4;
        }
        _thumbW = (int)(_pic.width * s + 0.5f);
        _thumbH = (int)(_pic.height * s + 0.5f);
        if (_thumbW < 1) _thumbW = 1;
        if (_thumbH < 1) _thumbH = 1;
        _thumb = (u16*)malloc(_thumbW * _thumbH * 2);
        if (_thumb)
        {
            if (_thumbW <= fw && _thumbH <= fh)
                ResamplePicture(from, fw, fh, _thumb, _thumbW, _thumbH);
            else
            {
                for (int y = 0; y < _thumbH; y++)
                    for (int x = 0; x < _thumbW; x++)
                        _thumb[y * _thumbW + x] = from[(y * fh / _thumbH) * fw + x * fw / _thumbW];
            }
        }
        _thumbX = kThumbBoxX + (kThumbBoxW - _thumbW) / 2;
        _thumbY = kThumbBoxY + (kThumbBoxH - _thumbH) / 2;
        // soft shadow under it
        panel16(dst, 256, 192, _thumbX - 3, _thumbY - 1, _thumbW + 6, _thumbH + 5, 4, RGB15C(0, 0, 0), 7);
    }
    else
    {
        panel16(dst, 256, 192, kThumbBoxX + 48, kThumbBoxY + 6, kThumbBoxW - 96, kThumbBoxH - 12, 10, RGB15C(5, 6, 8), 16);
        const char* msg = _error != PictureError::None && _progressShown < 0 && !_loadingFull ? "无法打开" : "…";
        int mw = measure(msg);
        text16(dst, 256, 192, 128 - mw / 2, kThumbBoxY + kThumbBoxH / 2 - 8, msg, kDim);
    }

    // name and details
    const char* name = _count ? _namePool + _nameOffsets[_index] : "";
    text16(dst, 256, 192, 12, 130, name, kText, 232);
    char details[128];
    char size[24];
    formatSize(size, _sizes ? _sizes[_index] : 0);
    if (_pic.pixels)
    {
        Source s = GetSource();
        int zoom = (int)((s64)s.levelW * 100 / (_pic.fileWidth ? _pic.fileWidth : 1));
        snprintf(details, sizeof(details), "%d × %d  ·  %s  ·  %s", _pic.fileWidth, _pic.fileHeight, _pic.format, size);
        text16(dst, 256, 192, 12, 148, details, kDim, 170);
        char right[32];
        snprintf(right, sizeof(right), "%d%%", zoom);
        int rw = measure(right);
        text16(dst, 256, 192, 244 - rw, 148, right, kAccent);
    }
    else
        text16(dst, 256, 192, 12, 148, size, kDim);
    if (_count > 1)
    {
        char pos[32];
        snprintf(pos, sizeof(pos), "%d / %d", _index + 1, _count);
        int pw = measure(pos);
        text16(dst, 256, 192, 244 - pw, 130, pos, kDim);
    }

    // controls
    fill16(dst, 12, 168, 232, 1, RGB15C(6, 7, 9));
    int x = 12;
    x = hint(dst, x, 176, "A", "适应");
    x = hint(dst, x, 176, "X/Y", "缩放");
    x = hint(dst, x, 176, "L/R", "切换图片");
    x = hint(dst, x, 176, "ST", "旋转");
    hint(dst, x, 176, "B", "返回");
}

void ImageViewer::RenderTopThumb()
{
    u16* vram = (u16*)0x06200000;
    if (!_thumb)
        return;
    // the part on screen, in thumbnail pixels
    int rx0 = 0, ry0 = 0, rx1 = _thumbW, ry1 = _thumbH;
    bool marked = false;
    if (_pic.pixels && _levelCount)
    {
        Source s = GetSource();
        int vw = ViewW(), vh = ViewH();
        if (s.levelW > vw || s.levelH > vh)
        {
            marked = true;
            s64 cxl = (s64)_cx * s.levelW / (_pic.width * 16);
            s64 cyl = (s64)_cy * s.levelH / (_pic.height * 16);
            s64 x0 = cxl - vw / 2, x1 = cxl + vw / 2;
            s64 y0 = cyl - vh / 2, y1 = cyl + vh / 2;
            rx0 = (int)(x0 * _thumbW / s.levelW);
            rx1 = (int)(x1 * _thumbW / s.levelW);
            ry0 = (int)(y0 * _thumbH / s.levelH);
            ry1 = (int)(y1 * _thumbH / s.levelH);
            if (rx0 < 0) rx0 = 0;
            if (ry0 < 0) ry0 = 0;
            if (rx1 > _thumbW) rx1 = _thumbW;
            if (ry1 > _thumbH) ry1 = _thumbH;
            if (rx1 - rx0 < 3) rx1 = rx0 + 3;
            if (ry1 - ry0 < 3) ry1 = ry0 + 3;
        }
    }
    for (int y = 0; y < _thumbH; y++)
    {
        u16* out = vram + (_thumbY + y) * 256 + _thumbX;
        const u16* in = _thumb + y * _thumbW;
        bool rowIn = y >= ry0 && y < ry1;
        for (int x = 0; x < _thumbW; x++)
        {
            u16 p = in[x];
            if (marked)
            {
                bool inside = rowIn && x >= rx0 && x < rx1;
                if (!inside)
                    p = darken(darken(p));
                else if (y == ry0 || y == ry1 - 1 || x == rx0 || x == rx1 - 1)
                    p = kAccent;
            }
            out[x] = p;
        }
    }
}

// ---------------------------------------------------------------------------------------

void ImageViewer::SetLevel(int level, int anchorX, int anchorY, bool animate)
{
    if (level < 0 || level >= _levelCount || level == _level || !_pic.pixels)
        return;
    Source before = GetSource();
    float sBefore = (float)before.levelW / _pic.width;
    int vw = ViewW(), vh = ViewH();
    // the picture point under the anchor stays under it
    int oxBefore = before.levelW <= vw ? -(vw - before.levelW) / 2 : (int)((s64)_cx * before.levelW / (_pic.width * 16)) - vw / 2;
    int oyBefore = before.levelH <= vh ? -(vh - before.levelH) / 2 : (int)((s64)_cy * before.levelH / (_pic.height * 16)) - vh / 2;
    float px = (oxBefore + anchorX) / sBefore;
    float py = (oyBefore + anchorY) / sBefore;
    _level = level;
    Source after = GetSource();
    float sAfter = (float)after.levelW / _pic.width;
    _cx = (int)((px - (anchorX - vw / 2) / sAfter) * 16);
    _cy = (int)((py - (anchorY - vh / 2) / sAfter) * 16);
    Clamp();
    _vx = _vy = 0;
    ShowOverlay(90);
    _topDirty = true;
    KeySounds::Play(KeySounds::Sound::Move);
    if (!animate)
    {
        _dirty = true;
        return;
    }
    _anim = Anim::Zoom;
    _animFrame = 0;
    _animFrames = 9;
    _anchorX = anchorX;
    _anchorY = anchorY;
    u16* back = _buffers[_front ^ 1];
    RenderView(back);
    RenderOverlay(back);
    float ratio = sAfter / sBefore;
    if (ratio > 1)
    {
        // closer: the old view grows, then the sharp one takes its place
        _zoomFrom = 1;
        _zoomTo = ratio;
        _swap = false;
    }
    else
    {
        // further: the new view starts as big as the old one and settles
        _front ^= 1;
        _zoomFrom = 1 / ratio;
        _zoomTo = 1;
    }
    _dirty = false;
}

void ImageViewer::ShowOverlay(int frames)
{
    _overlayTimer = frames;
    _overlayAlpha = 16;
}

void ImageViewer::Pan(int dx, int dy)
{
    if (!_pic.pixels)
        return;
    Source s = GetSource();
    int oldX = _cx, oldY = _cy;
    // page pixels * 16 to picture pixels * 16
    _cx += (int)((s64)dx * _pic.width / s.levelW);
    _cy += (int)((s64)dy * _pic.height / s.levelH);
    Clamp();
    if (_cx != oldX || _cy != oldY)
    {
        _dirty = true;
        _thumbDirty = true;
    }
}

bool ImageViewer::Update()
{
    _frame++;
    u32 down = _input.Pressed();
    u32 held = _input.Held();
    u32 repeat = _input.Repeat();

    if (down & ViewerInput::B)
    {
        KeySounds::Play(KeySounds::Sound::Back);
        return false;
    }

    if (_anim != Anim::None)
        return true;

    bool picture = _pic.pixels != nullptr;

    if (_count > 1 && (repeat & (ViewerInput::L | ViewerInput::R)))
    {
        int dir = (repeat & ViewerInput::R) ? 1 : -1;
        KeySounds::Play(KeySounds::Sound::Move);
        Load((_index + dir + _count) % _count, dir);
        return true;
    }

    if (down & ViewerInput::Start)
    {
        _oldRotation = _rotation;
        _rotation = _rotation == Rotation::None ? Rotation::Left : _rotation == Rotation::Left ? Rotation::Right : Rotation::None;
        KeySounds::Play(KeySounds::Sound::Select);
        u16* back = _buffers[_front ^ 1];
        if (picture)
        {
            Prepare();
            ShowOverlay(90);
            RenderView(back);
            RenderOverlay(back);
        }
        else
            RenderMessage(back);
        _anim = Anim::Crossfade;
        _animFrame = 0;
        _animFrames = 12;
        _slideDir = 0;
        _topDirty = true;
        return true;
    }

    if (!picture)
        return true;

    int vw = ViewW(), vh = ViewH();
    if (down & ViewerInput::A)
    {
        int target = _fitLevel;
        if (_level == _fitLevel)
        {
            // the level closest to the file's own pixels
            int fileW = _pic.fileWidth ? _pic.fileWidth : _pic.width;
            float best = 1e9f;
            for (int i = 0; i < _levelCount; i++)
            {
                float d = fabsf(_levels[i] * _pic.width - fileW);
                if (i != _fitLevel && d < best)
                {
                    best = d;
                    target = i;
                }
            }
        }
        SetLevel(target, vw / 2, vh / 2, true);
        return true;
    }
    if (down & ViewerInput::X)
    {
        SetLevel(_level + 1, vw / 2, vh / 2, true);
        return true;
    }
    if (down & ViewerInput::Y)
    {
        SetLevel(_level - 1, vw / 2, vh / 2, true);
        return true;
    }

    // D-pad, in the directions of the turned page
    int sx = 0, sy = 0;
    if (held & ViewerInput::Right) sx++;
    if (held & ViewerInput::Left) sx--;
    if (held & ViewerInput::Down) sy++;
    if (held & ViewerInput::Up) sy--;
    int dx = sx, dy = sy;
    if (_rotation == Rotation::Left) { dx = sy; dy = -sx; }
    else if (_rotation == Rotation::Right) { dx = -sy; dy = sx; }
    if (dx || dy)
    {
        _panHeld++;
        int speed = _panHeld < 20 ? 3 + _panHeld / 4 : 8;
        Pan(dx * speed * 16, dy * speed * 16);
        _vx = _vy = 0;
    }
    else
        _panHeld = 0;

    // touch: drag to move, flick to glide, double tap to zoom, swipe to change picture
    if (_input.Touching())
    {
        Point p = _input.TouchPos(), q = _input.TouchPrev();
        int tx = p.x - q.x, ty = p.y - q.y;
        int px = tx, py = ty;
        if (_rotation == Rotation::Left) { px = ty; py = -tx; }
        else if (_rotation == Rotation::Right) { px = -ty; py = tx; }
        if (_input.TouchDown())
        {
            _dragged = false;
            _vx = _vy = 0;
        }
        Point st = _input.TouchStart();
        if (abs(p.x - st.x) > 6 || abs(p.y - st.y) > 6)
            _dragged = true;
        if (px || py)
        {
            Pan(-px * 16, -py * 16);
            _vx = -px * 16;
            _vy = -py * 16;
        }
        else
        {
            _vx = _vx * 3 / 4;
            _vy = _vy * 3 / 4;
        }
    }
    else if (_input.TouchUp())
    {
        Point st = _input.TouchStart(), p = _input.TouchPos();
        int tx = p.x - st.x, ty = p.y - st.y;
        int px = tx, py = ty;
        if (_rotation == Rotation::Left) { px = ty; py = -tx; }
        else if (_rotation == Rotation::Right) { px = -ty; py = tx; }
        Source s = GetSource();
        if (!_dragged)
        {
            Point page = p;
            if (_rotation == Rotation::Left) page = Point(p.y, 255 - p.x);
            else if (_rotation == Rotation::Right) page = Point(191 - p.y, p.x);
            if (_frame - _lastTapFrame < 22 && abs(page.x - _lastTap.x) < 20 && abs(page.y - _lastTap.y) < 20)
            {
                _lastTapFrame = -100;
                int target = _level == _fitLevel ? _levelCount - 1 : _fitLevel;
                for (int i = 0; i < _levelCount && _level == _fitLevel; i++)
                    if (_levels[i] >= 0.99f && i != _fitLevel) { target = i; break; }
                SetLevel(target, page.x, page.y, true);
                return true;
            }
            _lastTapFrame = _frame;
            _lastTap = page;
            ShowOverlay(90);
            _dirty = true;
        }
        else if (s.levelW <= vw && abs(px) > 48 && abs(px) > abs(py) * 2 && _count > 1)
        {
            int dir = px < 0 ? 1 : -1;
            KeySounds::Play(KeySounds::Sound::Move);
            Load((_index + dir + _count) % _count, dir);
            return true;
        }
    }
    else if (_vx || _vy)
    {
        Pan(_vx, _vy);
        _vx = _vx * 7 / 8;
        _vy = _vy * 7 / 8;
        if (abs(_vx) < 8 && abs(_vy) < 8)
            _vx = _vy = 0;
    }

    if (_overlayTimer > 0)
    {
        _overlayTimer--;
        int a = _overlayTimer < 16 ? _overlayTimer : 16;
        if (a != _overlayAlpha)
        {
            _overlayAlpha = a;
            _dirty = true;
        }
    }

    if (_dirty)
    {
        u16* back = _buffers[_front ^ 1];
        RenderView(back);
        RenderOverlay(back);
        _swap = true;
        _dirty = false;
    }
    return true;
}

void ImageViewer::SetLayer(int bg, int buffer, float m, float ax, float ay, int shiftX, Rotation rotation)
{
    int a, b, c, d, ox, oy;
    switch (rotation)
    {
        case Rotation::Left:  a = 0; b = 1; c = -1; d = 0; ox = 0; oy = 255; break;
        case Rotation::Right: a = 0; b = -1; c = 1; d = 0; ox = 191; oy = 0; break;
        default:              a = 1; b = 0; c = 0; d = 1; ox = 0; oy = 0; break;
    }
    float inv = 1 / m;
    u32 io = 0x04000000;
    *(vu16*)(io + 0x08 + bg * 2) = (bg == 2 ? 0 : 1) | (1 << 7) | (1 << 2) | ((buffer ? 8 : 0) << 8) | (1 << 14);
    u32 r = io + (bg == 2 ? 0x20 : 0x30);
    *(vs16*)(r + 0) = (s16)(a * 256 * inv);
    *(vs16*)(r + 2) = (s16)(b * 256 * inv);
    *(vs16*)(r + 4) = (s16)(c * 256 * inv);
    *(vs16*)(r + 6) = (s16)(d * 256 * inv);
    *(vs32*)(r + 8) = (s32)((ox * inv + ax * (1 - inv) - shiftX) * 256);
    *(vs32*)(r + 12) = (s32)((oy * inv + ay * (1 - inv)) * 256);
}

void ImageViewer::Apply()
{
    if (_swap)
    {
        _front ^= 1;
        _swap = false;
    }
    u32 dispcnt = 0x10000 | 5 | (1 << 11);
    REG_BLDCNT = 0;
    if (_anim == Anim::Zoom)
    {
        float t = easeOut((float)_animFrame / _animFrames);
        float m = expf(logf(_zoomFrom) + (logf(_zoomTo) - logf(_zoomFrom)) * t);
        SetLayer(3, _front, m, _anchorX, _anchorY, 0, _rotation);
        if (++_animFrame > _animFrames)
        {
            if (_zoomTo != 1)
                _front ^= 1;
            SetLayer(3, _front, 1, 0, 0, 0, _rotation);
            _anim = Anim::None;
        }
    }
    else if (_anim == Anim::Crossfade)
    {
        float t = easeOut((float)_animFrame / _animFrames);
        int alpha = (int)(t * 16 + 0.5f);
        int shift = (int)(_slideDir * 40 * (1 - t));
        SetLayer(3, _front, 1, 0, 0, 0, _oldRotation);
        SetLayer(2, _front ^ 1, 1, 0, 0, shift, _rotation);
        dispcnt |= 1 << 10;
        REG_BLDCNT = (1 << 2) | (1 << 6) | (1 << 11) | (1 << 13);
        *(vu16*)0x04000052 = alpha | ((16 - alpha) << 8);
        if (++_animFrame > _animFrames)
        {
            _front ^= 1;
            _anim = Anim::None;
            _oldRotation = _rotation;
            REG_BLDCNT = 0;
            dispcnt &= ~(1 << 10);
            SetLayer(3, _front, 1, 0, 0, 0, _rotation);
        }
    }
    else
        SetLayer(3, _front, 1, 0, 0, 0, _rotation);
    REG_DISPCNT = dispcnt;

    if (_topDirty && _anim == Anim::None)
    {
        _topDirty = false;
        _thumbDirty = false;
        RenderTopStatic();
        memcpy((void*)0x06200000, _topCache, 256 * 192 * 2);
        RenderTopThumb();
    }
    else if (_thumbDirty)
    {
        _thumbDirty = false;
        RenderTopThumb();
    }
}
