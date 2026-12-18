#include "common.h"
#include <string.h>
#include "fat/File.h"
#include "LaunchLog.h"

namespace
{
    constexpr u32 kMaxSize = 4096;
    constexpr u32 kKeepSize = 2560;
    constexpr u32 kMaxLine = 150;
    constexpr const char* kPath = "/_pico/launches.txt";

    // main RAM: the card driver on the ARM7 cannot reach the stack of a thread
    alignas(32) char sBuffer[kKeepSize + kMaxLine + 2];
    File sFile;
}

void LaunchLog::Append(const char* line)
{
    u32 length = (u32)strlen(line);
    if (length > kMaxLine)
        length = kMaxLine;
    if (sFile.Open(kPath, FA_READ | FA_WRITE | FA_OPEN_ALWAYS) != FR_OK)
        return;
    u32 size = (u32)sFile.GetSize();
    u32 kept = 0;
    u32 skip = 0;
    if (size + length + 1 > kMaxSize)
    {
        // too long: keep the newest lines, from the start of a line
        u32 from = size > kKeepSize ? size - kKeepSize : 0;
        u32 count = size - from;
        u32 read = 0;
        if (sFile.Seek(from) == FR_OK && sFile.Read(sBuffer, count, read) == FR_OK)
        {
            kept = read;
            if (from > 0)
            {
                while (skip < kept && sBuffer[skip] != '\n')
                    skip++;
                if (skip < kept)
                    skip++;
            }
        }
        sFile.Seek(0);
    }
    else
    {
        sFile.Seek(size);
    }
    memcpy(sBuffer + kept, line, length);
    sBuffer[kept + length] = '\n';
    u32 written = 0;
    const u32 total = kept - skip + length + 1;
    if (sFile.Write(sBuffer + skip, total, written) == FR_OK && size + length + 1 > kMaxSize)
        sFile.Truncate(); // the trimmed file is shorter than the old one
    sFile.Close();
}
