#include "common.h"
#include <string.h>
#include <stdlib.h>
#include <strings.h>
#include "fat/File.h"
#include "lib/tjpgd.h"
#include "lib/miniz.h"
#include "Picture.h"

// Everything a decoder touches lives in main RAM: the card driver runs on the ARM7 and
// can't see the ARM9's DTCM, where the main thread's stack is.
static File sFile;
static u8 sReadBuffer[4096];

void Picture::Free()
{
    free(pixels);
    pixels = nullptr;
    width = height = 0;
}

static inline u16 rgb(int r, int g, int b)
{
    return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10) | 0x8000;
}

// ---------------------------------------------------------------------------------------
// Box averaging for pictures that come in rows (BMP, PNG). Rows of one output row must
// come together, in any order.

namespace
{
    constexpr int kMaxOutWidth = 2048;

    class BoxSink
    {
    public:
        bool Begin(u16* dst, int srcW, int factor, int dstW, int dstH)
        {
            if (!_sum)
            {
                _sum = (u32*)malloc(sizeof(u32) * 3 * kMaxOutWidth);
                _count = (u16*)malloc(sizeof(u16) * kMaxOutWidth);
                if (!_sum || !_count)
                {
                    Release();
                    return false;
                }
            }
            _dst = dst;
            _srcW = srcW;
            _f = factor;
            _dw = dstW;
            _dh = dstH;
            _row = -1;
            memset(_sum, 0, sizeof(u32) * 3 * dstW);
            memset(_count, 0, sizeof(u16) * dstW);
            return true;
        }

        void Release()
        {
            free(_sum);
            free(_count);
            _sum = nullptr;
            _count = nullptr;
        }

        /// One row of the file as RGB triples. Rows of one output row must come together.
        void Row(int y, const u8* rgb)
        {
            if (_f == 1)
            {
                if (y >= _dh)
                    return;
                u16* out = _dst + y * _dw;
                int n = _srcW < _dw ? _srcW : _dw;
                for (int x = 0; x < n; x++, rgb += 3)
                    out[x] = rgb555(rgb[0], rgb[1], rgb[2]);
                return;
            }
            int oy = y / _f;
            if (oy != _row)
            {
                Flush();
                _row = oy;
            }
            if (oy >= _dh)
                return;
            u32* sum = _sum;
            u16* count = _count;
            int k = 0;
            for (int x = 0; x < _srcW; x++, rgb += 3)
            {
                sum[0] += rgb[0];
                sum[1] += rgb[1];
                sum[2] += rgb[2];
                (*count)++;
                if (++k == _f)
                {
                    k = 0;
                    sum += 3;
                    count++;
                }
            }
        }

        void Flush()
        {
            if (_f == 1 || _row < 0 || _row >= _dh)
                return;
            u16* out = _dst + _row * _dw;
            for (int x = 0; x < _dw; x++)
            {
                u32 c = _count[x];
                if (c)
                {
                    u32* s = &_sum[x * 3];
                    out[x] = rgb555(s[0] / c, s[1] / c, s[2] / c);
                    s[0] = s[1] = s[2] = 0;
                    _count[x] = 0;
                }
            }
        }

    private:
        static inline u16 rgb555(int r, int g, int b)
        {
            return (r >> 3) | ((g >> 3) << 5) | ((b >> 3) << 10) | 0x8000;
        }

        u16* _dst;
        int _srcW, _f, _dw, _dh, _row;
        u32* _sum = nullptr;
        u16* _count = nullptr;
    };

    BoxSink sSink;

    struct Target
    {
        int factor;
        int w, h;
    };

    // the smallest whole factor that brings the picture under the caps
    Target pickTarget(int w, int h, u32 maxPixels)
    {
        Target t;
        t.factor = 1;
        while (true)
        {
            t.w = (w + t.factor - 1) / t.factor;
            t.h = (h + t.factor - 1) / t.factor;
            if ((u32)t.w * t.h <= maxPixels && t.w <= kMaxOutWidth && t.h <= kMaxOutWidth)
                return t;
            t.factor++;
        }
    }

    u16 sBackground;
    PictureProgress sProgress;
    int sLastProgress;

    void reportProgress(int done, int total)
    {
        if (!sProgress || total <= 0)
            return;
        int p = done * 256 / total;
        if (p - sLastProgress >= 4 || p == 256)
        {
            sLastProgress = p;
            sProgress(p);
        }
    }
}

// ---------------------------------------------------------------------------------------
// BMP

static inline u32 le16(const u8* p) { return p[0] | (p[1] << 8); }
static inline u32 le32(const u8* p) { return p[0] | (p[1] << 8) | (p[2] << 16) | (p[3] << 24); }

static int maskShift(u32 mask)
{
    int s = 0;
    if (!mask)
        return 0;
    while (!(mask & 1)) { mask >>= 1; s++; }
    return s;
}

static int maskBits(u32 mask)
{
    int n = 0;
    while (mask) { n += mask & 1; mask >>= 1; }
    return n;
}

static inline int expand(u32 v, int bits)
{
    if (bits >= 8)
        return v >> (bits - 8);
    if (bits == 0)
        return 255;
    // spread the bits over 8, so full scale is 255
    int r = v << (8 - bits);
    return r | (r >> bits);
}

static PictureError decodeBmp(u32 maxPixels, Picture& out)
{
    static u8 header[138];
    static u32 palette[256];
    if (!sFile.ReadExact(header, 18))
        return PictureError::Corrupt;
    u32 dataOffset = le32(header + 10);
    u32 infoSize = le32(header + 14);
    if (infoSize < 12 || infoSize > 124)
        return PictureError::Unsupported;
    if (!sFile.ReadExact(header + 18, infoSize - 4))
        return PictureError::Corrupt;
    int w, h, bpp;
    u32 compression = 0, colors = 0;
    bool topDown = false;
    if (infoSize == 12)
    {
        w = le16(header + 18);
        h = le16(header + 20);
        bpp = le16(header + 24);
    }
    else
    {
        w = (s32)le32(header + 18);
        h = (s32)le32(header + 22);
        bpp = le16(header + 28);
        compression = le32(header + 30);
        colors = le32(header + 46);
    }
    if (h < 0)
    {
        h = -h;
        topDown = true;
    }
    if (w <= 0 || h <= 0 || w > 32768 || h > 32768)
        return PictureError::Corrupt;

    u32 maskR = 0, maskG = 0, maskB = 0, maskA = 0;
    if (compression == 3 || compression == 6)
    {
        // masks follow a 40 byte header, or are part of a bigger one
        u8 masks[16];
        if (infoSize >= 52)
            memcpy(masks, header + 54, 16);
        else if (!sFile.ReadExact(masks, compression == 6 ? 16 : 12))
            return PictureError::Corrupt;
        maskR = le32(masks);
        maskG = le32(masks + 4);
        maskB = le32(masks + 8);
        maskA = (compression == 6 || infoSize >= 56) ? le32(masks + 12) : 0;
    }
    else if (compression != 0)
        return PictureError::Unsupported; // RLE and embedded JPEG/PNG
    else if (bpp == 16)
    {
        maskR = 0x7C00; maskG = 0x03E0; maskB = 0x001F;
    }
    else if (bpp == 32)
    {
        maskR = 0xFF0000; maskG = 0xFF00; maskB = 0xFF;
    }
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 16 && bpp != 24 && bpp != 32)
        return PictureError::Unsupported;

    if (bpp <= 8)
    {
        u32 count = colors ? colors : (1u << bpp);
        if (count > 256)
            count = 256;
        int entry = infoSize == 12 ? 3 : 4;
        static u8 raw[1024];
        sFile.Seek(14 + infoSize + ((compression == 3) && infoSize == 40 ? 12 : 0));
        if (!sFile.ReadExact(raw, count * entry))
            return PictureError::Corrupt;
        for (u32 i = 0; i < 256; i++)
            palette[i] = i < count ? (raw[i * entry + 2] << 16) | (raw[i * entry + 1] << 8) | raw[i * entry] : 0;
    }

    int sR = maskShift(maskR), sG = maskShift(maskG), sB = maskShift(maskB), sA = maskShift(maskA);
    int nR = maskBits(maskR), nG = maskBits(maskG), nB = maskBits(maskB), nA = maskBits(maskA);

    u32 stride = (((u32)w * bpp + 31) / 32) * 4;
    if (stride > sizeof(sReadBuffer))
        return PictureError::Unsupported;

    Target t = pickTarget(w, h, maxPixels);
    out.pixels = (u16*)malloc(t.w * t.h * 2);
    if (!out.pixels)
        return PictureError::OutOfMemory;
    out.width = t.w;
    out.height = t.h;
    out.fileWidth = w;
    out.fileHeight = h;
    out.format = "BMP";
    u8* rgbRow = (u8*)malloc(w * 3);
    if (!rgbRow || !sSink.Begin(out.pixels, w, t.factor, t.w, t.h))
    {
        free(rgbRow);
        return PictureError::OutOfMemory;
    }

    int bgR = (sBackground & 31) << 3, bgG = ((sBackground >> 5) & 31) << 3, bgB = ((sBackground >> 10) & 31) << 3;

    if (sFile.Seek(dataOffset) != FR_OK)
        return PictureError::Corrupt;
    for (int i = 0; i < h; i++)
    {
        int y = topDown ? i : h - 1 - i;
        // rows that a factor would skip entirely still have to be read past
        if (!sFile.ReadExact(sReadBuffer, stride))
            break; // a cut file shows what it has
        const u8* p = sReadBuffer;
        for (int x = 0; x < w; x++)
        {
            int r, g, b;
            if (bpp <= 8)
            {
                u32 idx;
                if (bpp == 8)
                    idx = p[x];
                else if (bpp == 4)
                    idx = (p[x >> 1] >> ((x & 1) ? 0 : 4)) & 15;
                else
                    idx = (p[x >> 3] >> (7 - (x & 7))) & 1;
                u32 c = palette[idx];
                r = c >> 16; g = (c >> 8) & 255; b = c & 255;
            }
            else if (bpp == 24)
            {
                b = p[x * 3]; g = p[x * 3 + 1]; r = p[x * 3 + 2];
            }
            else
            {
                u32 v = bpp == 16 ? le16(p + x * 2) : le32(p + x * 4);
                r = expand((v & maskR) >> sR, nR);
                g = expand((v & maskG) >> sG, nG);
                b = expand((v & maskB) >> sB, nB);
                if (maskA)
                {
                    int a = expand((v & maskA) >> sA, nA);
                    r = (r * a + bgR * (255 - a)) / 255;
                    g = (g * a + bgG * (255 - a)) / 255;
                    b = (b * a + bgB * (255 - a)) / 255;
                }
            }
            rgbRow[x * 3] = r;
            rgbRow[x * 3 + 1] = g;
            rgbRow[x * 3 + 2] = b;
        }
        sSink.Row(y, rgbRow);
        reportProgress(i + 1, h);
    }
    sSink.Flush();
    free(rgbRow);
    return PictureError::None;
}

// ---------------------------------------------------------------------------------------
// PNG: chunks read here, the image data inflated with tinfl, one scanline at a time

namespace
{
    struct PngReader
    {
        u32 chunkLeft = 0;   // bytes of the current IDAT chunk still to read
        bool ended = false;

        // reads the next bytes of image data, across IDAT chunks
        u32 Read(u8* buf, u32 max)
        {
            u32 total = 0;
            while (total < max && !ended)
            {
                if (chunkLeft == 0)
                {
                    u8 hdr[12];
                    // CRC of the previous chunk, then the next chunk's length and type
                    if (!sFile.ReadExact(hdr, 12))
                    {
                        ended = true;
                        break;
                    }
                    u32 len = (hdr[4] << 24) | (hdr[5] << 16) | (hdr[6] << 8) | hdr[7];
                    if (memcmp(hdr + 8, "IDAT", 4) != 0)
                    {
                        ended = true;
                        break;
                    }
                    chunkLeft = len;
                    continue;
                }
                u32 n = max - total < chunkLeft ? max - total : chunkLeft;
                u32 read = 0;
                if (sFile.Read(buf + total, n, read) != FR_OK || read == 0)
                {
                    ended = true;
                    break;
                }
                total += read;
                chunkLeft -= read;
            }
            return total;
        }
    };

    inline u32 be32(const u8* p) { return (p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

    inline int paeth(int a, int b, int c)
    {
        int p = a + b - c;
        int pa = p > a ? p - a : a - p;
        int pb = p > b ? p - b : b - p;
        int pc = p > c ? p - c : c - p;
        if (pa <= pb && pa <= pc) return a;
        if (pb <= pc) return b;
        return c;
    }

    ITCM_CODE void unfilter(int type, u8* row, const u8* prev, int len, int bpp)
    {
        switch (type)
        {
            case 1:
                for (int i = bpp; i < len; i++)
                    row[i] += row[i - bpp];
                break;
            case 2:
                for (int i = 0; i < len; i++)
                    row[i] += prev[i];
                break;
            case 3:
                for (int i = 0; i < bpp; i++)
                    row[i] += prev[i] >> 1;
                for (int i = bpp; i < len; i++)
                    row[i] += (row[i - bpp] + prev[i]) >> 1;
                break;
            case 4:
                for (int i = 0; i < bpp; i++)
                    row[i] += prev[i];
                for (int i = bpp; i < len; i++)
                    row[i] += paeth(row[i - bpp], prev[i], prev[i - bpp]);
                break;
        }
    }
}

static PictureError decodePng(u32 maxPixels, Picture& out)
{
    static u8 hdr[33];
    if (!sFile.ReadExact(hdr, 33) || memcmp(hdr + 12, "IHDR", 4) != 0)
        return PictureError::Corrupt;
    int w = be32(hdr + 16), h = be32(hdr + 20);
    int depth = hdr[24], colorType = hdr[25], interlace = hdr[28];
    if (w <= 0 || h <= 0 || w > 32768 || h > 32768)
        return PictureError::Corrupt;
    int channels;
    switch (colorType)
    {
        case 0: channels = 1; break;
        case 2: channels = 3; break;
        case 3: channels = 1; break;
        case 4: channels = 2; break;
        case 6: channels = 4; break;
        default: return PictureError::Unsupported;
    }

    // chunks before the image data: palette, transparency
    static u8 palette[256 * 4];
    for (int i = 0; i < 256; i++)
    {
        palette[i * 4] = palette[i * 4 + 1] = palette[i * 4 + 2] = 0;
        palette[i * 4 + 3] = 255;
    }
    int transKey[3] = { -1, -1, -1 };
    PngReader reader;
    bool foundData = false;
    while (!foundData)
    {
        u8 ch[8];
        if (!sFile.ReadExact(ch, 8))
            return PictureError::Corrupt;
        u32 len = be32(ch);
        const u8* type = ch + 4;
        if (!memcmp(type, "IDAT", 4))
        {
            reader.chunkLeft = len;
            foundData = true;
        }
        else if (!memcmp(type, "PLTE", 4) || !memcmp(type, "tRNS", 4))
        {
            static u8 data[768];
            u32 n = len < sizeof(data) ? len : sizeof(data);
            if (!sFile.ReadExact(data, n))
                return PictureError::Corrupt;
            sFile.Seek(sFile.GetOffset() + (len - n) + 4); // rest and CRC
            if (type[0] == 'P')
            {
                for (u32 i = 0; i < n / 3; i++)
                {
                    palette[i * 4] = data[i * 3];
                    palette[i * 4 + 1] = data[i * 3 + 1];
                    palette[i * 4 + 2] = data[i * 3 + 2];
                }
            }
            else if (colorType == 3)
            {
                for (u32 i = 0; i < n && i < 256; i++)
                    palette[i * 4 + 3] = data[i];
            }
            else if (colorType == 0 && n >= 2)
                transKey[0] = (data[0] << 8) | data[1];
            else if (colorType == 2 && n >= 6)
            {
                transKey[0] = (data[0] << 8) | data[1];
                transKey[1] = (data[2] << 8) | data[3];
                transKey[2] = (data[4] << 8) | data[5];
            }
        }
        else if (!memcmp(type, "IEND", 4))
            return PictureError::Corrupt;
        else
            sFile.Seek(sFile.GetOffset() + len + 4);
    }
    // the reader goes on from inside the first IDAT; at its end it reads CRC + header

    Target t = pickTarget(w, h, maxPixels);
    out.pixels = (u16*)malloc(t.w * t.h * 2);
    if (!out.pixels)
        return PictureError::OutOfMemory;
    u16 bg = sBackground | 0x8000;
    for (int i = 0; i < t.w * t.h; i++)
        out.pixels[i] = bg;
    out.width = t.w;
    out.height = t.h;
    out.fileWidth = w;
    out.fileHeight = h;
    out.format = "PNG";

    int bitsPerPixel = channels * depth;
    int bpp = (bitsPerPixel + 7) / 8;
    u32 maxStride = ((u32)w * bitsPerPixel + 7) / 8;
    tinfl_decompressor* inflator = (tinfl_decompressor*)malloc(sizeof(tinfl_decompressor));
    u8* dict = (u8*)malloc(TINFL_LZ_DICT_SIZE);
    u8* rows = (u8*)malloc((maxStride + 1) * 2 + 8);
    u8* rgb = (u8*)malloc(w * 3);
    PictureError result = PictureError::None;
    if (!inflator || !dict || !rows || !rgb || !sSink.Begin(out.pixels, w, interlace ? 1 : t.factor, t.w, t.h))
    {
        free(inflator); free(dict); free(rows); free(rgb);
        return PictureError::OutOfMemory;
    }
    tinfl_init(inflator);
    int bgR = (sBackground & 31) << 3, bgG = ((sBackground >> 5) & 31) << 3, bgB = ((sBackground >> 10) & 31) << 3;

    // the passes of Adam7, or one pass of the whole picture
    static const u8 kStartX[7] = { 0, 4, 0, 2, 0, 1, 0 };
    static const u8 kStartY[7] = { 0, 0, 4, 0, 2, 0, 1 };
    static const u8 kStepX[7] = { 8, 8, 4, 4, 2, 2, 1 };
    static const u8 kStepY[7] = { 8, 8, 8, 4, 4, 2, 2 };
    // what a pixel of each pass stands for until the later passes come
    static const u8 kBlockW[7] = { 8, 4, 4, 2, 2, 1, 1 };
    static const u8 kBlockH[7] = { 8, 8, 4, 4, 2, 2, 1 };
    int passes = interlace ? 7 : 1;
    int pass = 0;
    int passW = 0, passH = 0, stride = 0;
    auto setupPass = [&]()
    {
        while (pass < passes)
        {
            if (interlace)
            {
                passW = (w - kStartX[pass] + kStepX[pass] - 1) / kStepX[pass];
                passH = (h - kStartY[pass] + kStepY[pass] - 1) / kStepY[pass];
            }
            else
            {
                passW = w;
                passH = h;
            }
            if (passW > 0 && passH > 0)
                break;
            pass++;
        }
        stride = ((u32)passW * bitsPerPixel + 7) / 8;
        memset(rows, 0, (maxStride + 1) * 2 + 8);
    };
    setupPass();
    int rowY = 0;          // row within the pass
    int rowFill = 0;       // bytes of the current row (filter byte included) so far
    u8* cur = rows + 4;    // [0] is the filter type; 4 bytes before stay zero for bpp lookback
    u8* prev = rows + 4 + maxStride + 4;

    // the zlib header (2 bytes) is skipped; the data is inflated as raw deflate
    u8 zhdr[2];
    if (reader.Read(zhdr, 2) != 2)
        result = PictureError::Corrupt;
    size_t dictOfs = 0;
    u32 inLen = 0, inOfs = 0;
    bool done = result != PictureError::None;
    int totalRows = 0, rowsDone = 0;
    for (int p = 0; p < passes; p++)
    {
        int ph = interlace ? (h - kStartY[p] + kStepY[p] - 1) / kStepY[p] : h;
        int pw = interlace ? (w - kStartX[p] + kStepX[p] - 1) / kStepX[p] : w;
        if (pw > 0 && ph > 0)
            totalRows += ph;
    }
    while (!done)
    {
        if (inOfs == inLen)
        {
            inLen = reader.Read(sReadBuffer, sizeof(sReadBuffer));
            inOfs = 0;
        }
        size_t inBytes = inLen - inOfs;
        size_t outBytes = TINFL_LZ_DICT_SIZE - dictOfs;
        tinfl_status status = tinfl_decompress(inflator, sReadBuffer + inOfs, &inBytes, dict, dict + dictOfs, &outBytes,
            reader.ended && inOfs + inBytes == inLen ? 0 : TINFL_FLAG_HAS_MORE_INPUT);
        inOfs += inBytes;
        // hand the new bytes to the scanlines
        const u8* src = dict + dictOfs;
        size_t left = outBytes;
        while (left && !done)
        {
            int need = stride + 1 - rowFill;
            int n = (int)left < need ? (int)left : need;
            // byte 0 of a row is its filter type, stored at cur[-1]
            for (int i = 0; i < n; i++)
                cur[rowFill + i - 1] = src[i];
            rowFill += n;
            src += n;
            left -= n;
            if (rowFill < stride + 1)
                break;
            // a whole row: undo the filter and turn it into RGB
            int filter = cur[-1];
            if (filter > 4)
            {
                done = true;
                break;
            }
            unfilter(filter, cur, prev, stride, bpp);
            int x0 = 0;
            if (depth == 8 && colorType == 2 && transKey[0] < 0)
            {
                // the common cases first, without per pixel decisions
                memcpy(rgb, cur, passW * 3);
                x0 = passW;
            }
            else if (depth == 8 && colorType == 6)
            {
                const u8* q = cur;
                u8* o = rgb;
                for (int x = 0; x < passW; x++, q += 4, o += 3)
                {
                    int a = q[3];
                    if (a == 255)
                    {
                        o[0] = q[0]; o[1] = q[1]; o[2] = q[2];
                    }
                    else
                    {
                        o[0] = (q[0] * a + bgR * (255 - a)) / 255;
                        o[1] = (q[1] * a + bgG * (255 - a)) / 255;
                        o[2] = (q[2] * a + bgB * (255 - a)) / 255;
                    }
                }
                x0 = passW;
            }
            for (int x = x0; x < passW; x++)
            {
                int r, g, b, a = 255;
                if (depth == 8)
                {
                    const u8* q = cur + x * channels;
                    switch (colorType)
                    {
                        case 0: r = g = b = q[0]; if (q[0] == transKey[0]) a = 0; break;
                        case 2:
                            r = q[0]; g = q[1]; b = q[2];
                            if (r == transKey[0] && g == transKey[1] && b == transKey[2]) a = 0;
                            break;
                        case 3: { const u8* c = &palette[q[0] * 4]; r = c[0]; g = c[1]; b = c[2]; a = c[3]; break; }
                        case 4: r = g = b = q[0]; a = q[1]; break;
                        default: r = q[0]; g = q[1]; b = q[2]; a = q[3]; break;
                    }
                }
                else if (depth == 16)
                {
                    const u8* q = cur + x * channels * 2;
                    switch (colorType)
                    {
                        case 0:
                            r = g = b = q[0];
                            if (((q[0] << 8) | q[1]) == transKey[0]) a = 0;
                            break;
                        case 2:
                            r = q[0]; g = q[2]; b = q[4];
                            if (((q[0] << 8) | q[1]) == transKey[0] && ((q[2] << 8) | q[3]) == transKey[1] && ((q[4] << 8) | q[5]) == transKey[2]) a = 0;
                            break;
                        case 4: r = g = b = q[0]; a = q[2]; break;
                        default: r = q[0]; g = q[2]; b = q[4]; a = q[6]; break;
                    }
                }
                else
                {
                    // 1, 2 or 4 bit grey or palette
                    int bit = x * depth;
                    int v = (cur[bit >> 3] >> (8 - depth - (bit & 7))) & ((1 << depth) - 1);
                    if (colorType == 3)
                    {
                        const u8* c = &palette[v * 4];
                        r = c[0]; g = c[1]; b = c[2]; a = c[3];
                    }
                    else
                    {
                        if (v == transKey[0]) a = 0;
                        r = g = b = v * 255 / ((1 << depth) - 1);
                    }
                }
                if (a != 255)
                {
                    r = (r * a + bgR * (255 - a)) / 255;
                    g = (g * a + bgG * (255 - a)) / 255;
                    b = (b * a + bgB * (255 - a)) / 255;
                }
                rgb[x * 3] = r;
                rgb[x * 3 + 1] = g;
                rgb[x * 3 + 2] = b;
            }
            if (!interlace)
                sSink.Row(rowY, rgb);
            else
            {
                // each pixel of a pass covers a block until later passes fill it in
                int y0 = kStartY[pass] + rowY * kStepY[pass];
                int f = t.factor;
                for (int x = 0; x < passW; x++)
                {
                    int x0 = kStartX[pass] + x * kStepX[pass];
                    u16 c = (rgb[x * 3] >> 3) | ((rgb[x * 3 + 1] >> 3) << 5) | ((rgb[x * 3 + 2] >> 3) << 10) | 0x8000;
                    for (int yy = y0; yy < y0 + kBlockH[pass] && yy < h; yy++)
                    {
                        if (yy % f)
                            continue;
                        int oy = yy / f;
                        if (oy >= t.h)
                            break;
                        for (int xx = x0; xx < x0 + kBlockW[pass] && xx < w; xx++)
                        {
                            if (xx % f)
                                continue;
                            int ox = xx / f;
                            if (ox < t.w)
                                out.pixels[oy * t.w + ox] = c;
                        }
                    }
                }
            }
            reportProgress(++rowsDone, totalRows);
            u8* tmp = prev;
            prev = cur;
            cur = tmp;
            rowFill = 0;
            if (++rowY >= passH)
            {
                rowY = 0;
                pass++;
                if (pass >= passes)
                {
                    done = true;
                    break;
                }
                setupPass();
                if (pass >= passes)
                    done = true;
            }
        }
        dictOfs = (dictOfs + outBytes) & (TINFL_LZ_DICT_SIZE - 1);
        if (status <= TINFL_STATUS_DONE)
            break; // finished, or the data ends early: what was decoded shows
        if (status == TINFL_STATUS_NEEDS_MORE_INPUT && reader.ended && inOfs == inLen)
            break;
    }
    if (!interlace)
        sSink.Flush();
    free(inflator);
    free(dict);
    free(rows);
    free(rgb);
    if (rowsDone == 0)
        result = PictureError::Corrupt;
    return result;
}

// ---------------------------------------------------------------------------------------
// JPEG

namespace
{
    struct JpegState
    {
        Picture* out;
        int factor;     // after the decoder's own scale
        int scaledW, scaledH;
    };
    JpegState sJpeg;
}

static size_t jpegIn(JDEC* jd, uint8_t* buf, size_t len)
{
    if (!buf)
    {
        sFile.Seek(sFile.GetOffset() + len);
        return len;
    }
    u32 read = 0;
    sFile.Read(buf, len, read);
    return read;
}

static int jpegOut(JDEC* jd, void* bitmap, JRECT* rect)
{
    JpegState& s = sJpeg;
    const u16* src = (const u16*)bitmap;
    int f = s.factor;
    int w = s.out->width;
    int bw = rect->right - rect->left + 1;
    for (int y = rect->top; y <= rect->bottom; y++)
    {
        const u16* row = src + (y - rect->top) * bw;
        if (y % f)
            continue;
        int oy = y / f;
        if (oy >= s.out->height)
            break;
        u16* dst = s.out->pixels + oy * w;
        for (int x = rect->left; x <= rect->right; x++)
        {
            if (x % f)
                continue;
            int ox = x / f;
            if (ox >= w)
                break;
            u16 p = row[x - rect->left];
            // RGB565 to RGB555
            dst[ox] = (p >> 11) | (((p >> 6) & 31) << 5) | ((p & 31) << 10) | 0x8000;
        }
    }
    if (rect->left == 0)
        reportProgress(rect->bottom + 1, s.scaledH);
    return 1;
}

static PictureError decodeJpeg(u32 maxPixels, Picture& out)
{
    const size_t kPool = 16 * 1024;
    void* pool = malloc(kPool);
    if (!pool)
        return PictureError::OutOfMemory;
    static JDEC jd;
    PictureError result = PictureError::None;
    JRESULT r = jd_prepare(&jd, jpegIn, pool, kPool, nullptr);
    if (r != JDR_OK)
    {
        free(pool);
        if (r == JDR_FMT3)
            return PictureError::Progressive;
        if (r == JDR_MEM1 || r == JDR_MEM2)
            return PictureError::OutOfMemory;
        return r == JDR_FMT2 ? PictureError::Unsupported : PictureError::Corrupt;
    }
    int w = jd.width, h = jd.height;
    // let the decoder do what it can (1/2, 1/4, 1/8), then skip pixels for the rest
    int scale = 0;
    while (scale < 3 && ((u32)(w >> scale) * (h >> scale) > maxPixels || (w >> scale) > kMaxOutWidth || (h >> scale) > kMaxOutWidth))
        scale++;
    int sw = (w + (1 << scale) - 1) >> scale;
    int sh = (h + (1 << scale) - 1) >> scale;
    Target t = pickTarget(sw, sh, maxPixels);
    out.pixels = (u16*)malloc(t.w * t.h * 2);
    if (!out.pixels)
    {
        free(pool);
        return PictureError::OutOfMemory;
    }
    out.width = t.w;
    out.height = t.h;
    out.fileWidth = w;
    out.fileHeight = h;
    out.format = "JPEG";
    u16 bg = sBackground | 0x8000;
    for (int i = 0; i < t.w * t.h; i++)
        out.pixels[i] = bg;
    sJpeg.out = &out;
    sJpeg.factor = t.factor;
    sJpeg.scaledW = sw;
    sJpeg.scaledH = sh;
    r = jd_decomp(&jd, jpegOut, scale);
    // a cut file keeps what was decoded
    if (r != JDR_OK && r != JDR_INP)
        result = r == JDR_FMT3 ? PictureError::Progressive : PictureError::None;
    free(pool);
    return result;
}

// ---------------------------------------------------------------------------------------

PictureError DecodePicture(const char* path, u32 maxPixels, u16 background, Picture& out,
    PictureProgress progress)
{
    out = Picture();
    sBackground = background & 0x7FFF;
    sProgress = progress;
    sLastProgress = -100;
    if (sFile.Open(path, FA_READ) != FR_OK)
        return PictureError::OpenFailed;
    u8 magic[8];
    if (!sFile.ReadExact(magic, 8))
    {
        sFile.Close();
        return PictureError::Corrupt;
    }
    sFile.Rewind();
    PictureError result;
    while (true)
    {
        if (magic[0] == 'B' && magic[1] == 'M')
            result = decodeBmp(maxPixels, out);
        else if (magic[0] == 0x89 && magic[1] == 'P' && magic[2] == 'N' && magic[3] == 'G')
            result = decodePng(maxPixels, out);
        else if (magic[0] == 0xFF && magic[1] == 0xD8)
            result = decodeJpeg(maxPixels, out);
        else
            result = PictureError::Unsupported;
        // not enough memory for this size: try again at a quarter
        if (result == PictureError::OutOfMemory && maxPixels > 64 * 1024)
        {
            out.Free();
            maxPixels /= 4;
            sFile.Rewind();
            continue;
        }
        break;
    }
    sFile.Close();
    sSink.Release();
    if (result != PictureError::None)
        out.Free();
    return result;
}

void ResamplePicture(const u16* from, int fromW, int fromH, u16* to, int toW, int toH)
{
    u32* sums = (u32*)malloc(toW * 12);
    u16* counts = (u16*)malloc(toW * 2);
    if (!sums || !counts)
    {
        free(sums);
        free(counts);
        return;
    }
    int sy = 0;
    for (int y = 0; y < toH; y++)
    {
        int syEnd = (y + 1) * fromH / toH;
        if (syEnd <= sy)
            syEnd = sy + 1;
        memset(sums, 0, toW * 12);
        memset(counts, 0, toW * 2);
        for (; sy < syEnd && sy < fromH; sy++)
        {
            const u16* row = from + sy * fromW;
            int sx = 0;
            for (int x = 0; x < toW; x++)
            {
                int sxEnd = (x + 1) * fromW / toW;
                if (sxEnd <= sx)
                    sxEnd = sx + 1;
                u32 r = 0, g = 0, b = 0, n = 0;
                for (; sx < sxEnd && sx < fromW; sx++)
                {
                    u16 p = row[sx];
                    r += p & 31;
                    g += (p >> 5) & 31;
                    b += (p >> 10) & 31;
                    n++;
                }
                sums[x * 3] += r;
                sums[x * 3 + 1] += g;
                sums[x * 3 + 2] += b;
                counts[x] += n;
            }
        }
        u16* out = to + y * toW;
        for (int x = 0; x < toW; x++)
        {
            u32 n = counts[x] ? counts[x] : 1;
            out[x] = (sums[x * 3] / n) | ((sums[x * 3 + 1] / n) << 5) | ((sums[x * 3 + 2] / n) << 10) | 0x8000;
        }
    }
    free(sums);
    free(counts);
}

void HalvePicture(const u16* from, int fromW, int fromH, u16* to)
{
    int w = fromW / 2, h = fromH / 2;
    for (int y = 0; y < h; y++)
    {
        const u16* a = from + y * 2 * fromW;
        const u16* b = a + fromW;
        u16* out = to + y * w;
        for (int x = 0; x < w; x++)
        {
            u32 p0 = a[x * 2], p1 = a[x * 2 + 1], p2 = b[x * 2], p3 = b[x * 2 + 1];
            u32 r = (p0 & 31) + (p1 & 31) + (p2 & 31) + (p3 & 31);
            u32 g = ((p0 >> 5) & 31) + ((p1 >> 5) & 31) + ((p2 >> 5) & 31) + ((p3 >> 5) & 31);
            u32 bl = ((p0 >> 10) & 31) + ((p1 >> 10) & 31) + ((p2 >> 10) & 31) + ((p3 >> 10) & 31);
            out[x] = ((r + 2) >> 2) | (((g + 2) >> 2) << 5) | (((bl + 2) >> 2) << 10) | 0x8000;
        }
    }
}
