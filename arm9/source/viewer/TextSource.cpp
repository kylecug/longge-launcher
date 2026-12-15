#include "common.h"
#include <string.h>
#include "gbkTable.h"
#include "TextSource.h"

bool TextSource::Open(const char* path)
{
    if (_open)
        Close();
    if (_file.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return false;
    _open = true;
    _size = _file.GetSize();
    _bufStart = 0;
    _bufLength = 0;
    _start = 0;
    return true;
}

bool TextSource::Ensure(u32 offset, u32 count)
{
    if (offset >= _bufStart && offset + count <= _bufStart + _bufLength)
        return true;
    if (offset >= _size)
        return false;
    u32 start = offset & ~511u;
    if (_file.Seek(start) != FR_OK)
        return false;
    u32 read = 0;
    if (_file.Read(_buf, kWindow, read) != FR_OK)
        return false;
    _bufStart = start;
    _bufLength = read;
    return offset < _bufStart + _bufLength;
}

TextEncoding TextSource::Detect()
{
    _start = 0;
    if (!Ensure(0, 1))
        return TextEncoding::Utf8;
    const u8* b = _buf;
    if (_bufLength >= 3 && b[0] == 0xEF && b[1] == 0xBB && b[2] == 0xBF)
    {
        _start = 3;
        return TextEncoding::Utf8;
    }
    if (_bufLength >= 2 && b[0] == 0xFF && b[1] == 0xFE)
    {
        _start = 2;
        return TextEncoding::Utf16Le;
    }
    if (_bufLength >= 2 && b[0] == 0xFE && b[1] == 0xFF)
    {
        _start = 2;
        return TextEncoding::Utf16Be;
    }
    // UTF-16 without a BOM: many zero bytes in odd or even places
    u32 zeroEven = 0, zeroOdd = 0;
    for (u32 i = 0; i < _bufLength && i < 1024; i++)
    {
        if (b[i] == 0)
            (i & 1) ? zeroOdd++ : zeroEven++;
    }
    if (zeroOdd > 64 && zeroEven < 8)
        return TextEncoding::Utf16Le;
    if (zeroEven > 64 && zeroOdd < 8)
        return TextEncoding::Utf16Be;
    // valid UTF-8 all through the window (a sequence cut at its end doesn't count)
    u32 multi = 0, bad = 0;
    u32 i = 0;
    while (i < _bufLength)
    {
        u8 c = b[i];
        if (c < 0x80)
        {
            i++;
            continue;
        }
        int extra = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : -1;
        if (extra < 0)
        {
            bad++;
            i++;
            continue;
        }
        if (i + extra >= _bufLength)
            break;
        bool ok = true;
        for (int k = 1; k <= extra; k++)
            if ((b[i + k] & 0xC0) != 0x80)
                ok = false;
        if (ok)
        {
            multi++;
            i += extra + 1;
        }
        else
        {
            bad++;
            i++;
        }
    }
    if (bad == 0)
        return TextEncoding::Utf8;
    return bad * 20 < multi ? TextEncoding::Utf8 : TextEncoding::Gbk;
}

void TextSource::SetEncoding(TextEncoding encoding)
{
    _encoding = encoding;
    // the byte order mark of another encoding is skipped as two or three odd characters
}

u16 TextSource::Get(u32 offset, u32& length)
{
    if (offset >= _size || !Ensure(offset, offset + 4 <= _size ? 4 : _size - offset))
    {
        length = 0;
        return 0;
    }
    const u8* p = &_buf[offset - _bufStart];
    u32 avail = _bufStart + _bufLength - offset;
    switch (_encoding)
    {
        case TextEncoding::Utf16Le:
        case TextEncoding::Utf16Be:
        {
            if (avail < 2)
            {
                length = avail;
                return '?';
            }
            length = 2;
            u16 c = _encoding == TextEncoding::Utf16Le ? (p[0] | (p[1] << 8)) : ((p[0] << 8) | p[1]);
            if (c >= 0xD800 && c < 0xDC00 && avail >= 4)
            {
                length = 4; // a character beyond the BMP: no font has it
                return 0xFFFD;
            }
            return c;
        }
        case TextEncoding::Gbk:
        {
            u8 c = p[0];
            if (c < 0x80)
            {
                length = 1;
                return c;
            }
            if (c >= 0x81 && c <= 0xFE && avail >= 2)
            {
                u8 t = p[1];
                if (t >= 0x40 && t <= 0xFE && t != 0x7F)
                {
                    length = 2;
                    u16 u = sGbkToUcs2[(c - 0x81) * GBK_TRAIL_COUNT + (t - 0x40)];
                    return u ? u : 0xFFFD;
                }
                if (t >= 0x30 && t <= 0x39 && avail >= 4)
                {
                    length = 4; // GB18030 four-byte code
                    return 0xFFFD;
                }
            }
            length = 1;
            return 0xFFFD;
        }
        default:
        {
            u8 c = p[0];
            if (c < 0x80)
            {
                length = 1;
                return c;
            }
            int extra = (c & 0xE0) == 0xC0 ? 1 : (c & 0xF0) == 0xE0 ? 2 : (c & 0xF8) == 0xF0 ? 3 : 0;
            if (extra == 0 || (u32)extra >= avail)
            {
                length = 1;
                return 0xFFFD;
            }
            u32 cp = c & (0x3F >> extra);
            for (int k = 1; k <= extra; k++)
            {
                if ((p[k] & 0xC0) != 0x80)
                {
                    length = 1;
                    return 0xFFFD;
                }
                cp = (cp << 6) | (p[k] & 0x3F);
            }
            length = extra + 1;
            return cp < 0x10000 ? cp : 0xFFFD;
        }
    }
}
