#pragma once
#include "common.h"
#include "fat/File.h"

enum class TextEncoding : u8
{
    Utf8,
    Gbk,
    Utf16Le,
    Utf16Be
};

/// A text file read through a small window, one character at a time, in whichever
/// encoding it was saved in. Offsets are byte offsets into the file.
class TextSource
{
public:
    bool Open(const char* path);
    void Close() { _file.Close(); _open = false; }

    /// Looks at the start of the file: a BOM, else valid UTF-8, else GBK.
    TextEncoding Detect();
    void SetEncoding(TextEncoding encoding);
    TextEncoding GetEncoding() const { return _encoding; }

    u32 Size() const { return _size; }
    /// First byte after a byte order mark.
    u32 Start() const { return _start; }

    /// The character at offset and its length in bytes; length 0 at the end.
    u16 Get(u32 offset, u32& length);

private:
    bool Ensure(u32 offset, u32 count);

    static constexpr u32 kWindow = 16 * 1024;
    File _file;
    bool _open = false;
    u32 _size = 0;
    u32 _start = 0;
    TextEncoding _encoding = TextEncoding::Utf8;
    u32 _bufStart = 0;
    u32 _bufLength = 0;
    alignas(32) u8 _buf[kWindow];
};
