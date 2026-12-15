#include "common.h"
#include <algorithm>
#include "IconAccent.h"

#pragma GCC optimize("Os")

bool IconAccent::FromIcon4bpp(const u8* gfx, const u16* pltt, Rgb<8, 8, 8>& result)
{
    u32 counts[16] = { };
    for (u32 i = 0; i < 512; i++)
    {
        counts[gfx[i] & 0xF]++;
        counts[gfx[i] >> 4]++;
    }

    int bestIndex = -1;
    u32 bestScore = 0;
    for (int i = 1; i < 16; i++)
    {
        if (counts[i] == 0)
            continue;
        u32 color = pltt[i];
        int r = color & 0x1F;
        int g = (color >> 5) & 0x1F;
        int b = (color >> 10) & 0x1F;
        int max = std::max(r, std::max(g, b));
        int min = std::min(r, std::min(g, b));
        int chroma = max - min;
        if (max < 5 || chroma < 4)
            continue; // near black or grey: never the accent
        // chroma 0..31 dominates; dark colors count for less
        u32 score = counts[i] * (u32)(chroma * chroma) * (u32)(max + 8);
        if (score > bestScore)
        {
            bestScore = score;
            bestIndex = i;
        }
    }

    if (bestIndex < 0)
        return false;

    u32 color = pltt[bestIndex];
    int r = (color & 0x1F) << 3;
    int g = ((color >> 5) & 0x1F) << 3;
    int b = ((color >> 10) & 0x1F) << 3;

    // lift the brightest channel to at least 220 keeping the hue
    int max = std::max(r, std::max(g, b));
    if (max < 220)
    {
        r = r * 220 / max;
        g = g * 220 / max;
        b = b * 220 / max;
        max = 220;
    }
    // and keep the color from washing out: pull the smallest channel down
    // so the saturation is at least about one half
    int min = std::min(r, std::min(g, b));
    if (min > max / 2)
    {
        int newMin = max / 2;
        // scale the distance from max so the hue stays
        r = max - (max - r) * (max - newMin) / (max - min);
        g = max - (max - g) * (max - newMin) / (max - min);
        b = max - (max - b) * (max - newMin) / (max - min);
    }
    result = Rgb<8, 8, 8>(std::min(r, 255), std::min(g, 255), std::min(b, 255));
    return true;
}
