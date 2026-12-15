#pragma once
#include "common.h"

/// A decoded picture in RGB555 (bit 15 set), possibly made smaller than the file so it
/// fits in memory.
struct Picture
{
    u16* pixels = nullptr;
    int width = 0;          // size of pixels
    int height = 0;
    int fileWidth = 0;      // size the file describes
    int fileHeight = 0;
    const char* format = "";

    void Free();
};

/// Reports decoding progress, 0 to 256.
typedef void (*PictureProgress)(int progress);

enum class PictureError
{
    None,
    OpenFailed,
    Unsupported,       // a kind of file or a variant of one we can't read
    Progressive,       // progressive JPEG
    Corrupt,
    OutOfMemory
};

/// Decodes a BMP, PNG or JPEG. maxPixels caps the size kept in memory; bigger pictures
/// are averaged down by a whole factor. Transparent pixels are blended over background.
PictureError DecodePicture(const char* path, u32 maxPixels, u16 background, Picture& out,
    PictureProgress progress);

/// Average of whole blocks, for making a picture smaller.
/// fromW x fromH to toW x toH with any ratio; each target pixel averages its area.
void ResamplePicture(const u16* from, int fromW, int fromH, u16* to, int toW, int toH);

/// Halves a picture with a 2x2 box filter.
void HalvePicture(const u16* from, int fromW, int fromH, u16* to);
