#pragma once
#include "gui/OamManager.h"
#include "core/math/Point.h"

/// @brief Shrinks sprites a view has just built to half their size with an
///        affine matrix, so art made for 32 px shows at 16 px. The sprites keep
///        their place relative to each other: all of them shrink about one
///        point, the way the art would if it were drawn smaller.
namespace OamScaler
{
    static inline void SpriteSize(const gfx_oam_entry_t& oam, int& width, int& height)
    {
        static const u8 kSizes[3][4][2] =
        {
            { { 8, 8 }, { 16, 16 }, { 32, 32 }, { 64, 64 } },    // square
            { { 16, 8 }, { 32, 8 }, { 32, 16 }, { 64, 32 } },    // wide
            { { 8, 16 }, { 8, 32 }, { 16, 32 }, { 32, 64 } }     // tall
        };
        u32 shape = (oam.attr0 >> 14) & 3;
        u32 size = (oam.attr1 >> 14) & 3;
        if (shape == 3)
            shape = 0;
        width = kSizes[shape][size][0];
        height = kSizes[shape][size][1];
    }

    /// @brief Halves the sprites from \p first up to, not including, \p end.
    /// @param oamManager The oam manager the sprites came from.
    /// @param first The lowest of the sprites (the last one allocated).
    /// @param end One past the highest of them.
    /// @param center The point the sprites shrink about.
    /// @return False when no matrix was left; the sprites stay full size then.
    static inline bool HalveRange(OamManager& oamManager, gfx_oam_entry_t* first,
        gfx_oam_entry_t* end, const Point& center)
    {
        if (first >= end || oamManager.GetFreeMatrixCount() == 0)
            return false;
        u32 mtxId;
        gfx_oam_mtx_t* mtx = oamManager.AllocMatrices(1, mtxId);
        // the matrix maps screen to texture: 2.0 in 8.8 fixed point shows the
        // sprite at half size
        mtx->pa = 0x200;
        mtx->pb = 0;
        mtx->pc = 0;
        mtx->pd = 0x200;
        for (auto oam = first; oam < end; oam++)
        {
            // a hidden sprite has bit 9 set and bit 8 clear; leave it hidden
            if (oam->attr0 & (3 << 8))
                continue;
            int width, height;
            SpriteSize(*oam, width, height);
            int y = oam->attr0 & 0xFF;
            if (y >= 192)
                y -= 256;
            int x = oam->attr1 & 0x1FF;
            if (x >= 256)
                x -= 512;
            // an affine sprite that is not double size shows its scaled art
            // centred in its own box: move the box so that the centre lands
            // halfway between the old centre and the shrink point
            int centerX2 = 2 * x + width;
            int centerY2 = 2 * y + height;
            // doubled units: the new centre is (center + old centre) / 2
            int newCenterX2 = center.x + centerX2 / 2;
            int newCenterY2 = center.y + centerY2 / 2;
            int newX = (newCenterX2 - width) / 2;
            int newY = (newCenterY2 - height) / 2;
            oam->attr0 = (oam->attr0 & ~(0xFF | (3 << 8))) | (newY & 0xFF) | GFX_OAM_ATTR0_AFFINE;
            oam->attr1 = (oam->attr1 & ~(0x1FF | GFX_OAM_ATTR1_MTX(0x1F))) | (newX & 0x1FF)
                | GFX_OAM_ATTR1_MTX(mtxId);
        }
        return true;
    }

    /// @brief Scales the sprites from \p first up to, not including, \p end
    ///        about \p center. Growing sprites switch to double size boxes so
    ///        their art is not cut off at the edge of the box.
    /// @param scale256 The scale in 1/256: 128 halves, 256 keeps, 288 grows by an eighth.
    /// @return False when no matrix was left; the sprites stay as they were then.
    static inline bool ScaleRange(OamManager& oamManager, gfx_oam_entry_t* first,
        gfx_oam_entry_t* end, const Point& center, int scale256)
    {
        if (first >= end || scale256 <= 0 || oamManager.GetFreeMatrixCount() == 0)
            return false;
        if (scale256 == 256)
            return true;
        u32 mtxId;
        gfx_oam_mtx_t* mtx = oamManager.AllocMatrices(1, mtxId);
        int inverse = (256 * 256 + scale256 / 2) / scale256;
        mtx->pa = inverse;
        mtx->pb = 0;
        mtx->pc = 0;
        mtx->pd = inverse;
        const bool doubleSize = scale256 > 256;
        for (auto oam = first; oam < end; oam++)
        {
            if (oam->attr0 & (3 << 8))
                continue;
            int width, height;
            SpriteSize(*oam, width, height);
            int y = oam->attr0 & 0xFF;
            if (y >= 192)
                y -= 256;
            int x = oam->attr1 & 0x1FF;
            if (x >= 256)
                x -= 512;
            // the centre moves away from (or towards) the scale point
            int centerX = x * 2 + width;     // doubled
            int centerY = y * 2 + height;
            int newCenterX = center.x * 2 + (((centerX - center.x * 2) * scale256) >> 8);
            int newCenterY = center.y * 2 + (((centerY - center.y * 2) * scale256) >> 8);
            int boxW = doubleSize ? width * 2 : width;
            int boxH = doubleSize ? height * 2 : height;
            int newX = (newCenterX - boxW) / 2;
            int newY = (newCenterY - boxH) / 2;
            oam->attr0 = (oam->attr0 & ~(0xFF | (3 << 8))) | (newY & 0xFF) | GFX_OAM_ATTR0_AFFINE
                | (doubleSize ? (1 << 9) : 0);
            oam->attr1 = (oam->attr1 & ~(0x1FF | GFX_OAM_ATTR1_MTX(0x1F))) | (newX & 0x1FF)
                | GFX_OAM_ATTR1_MTX(mtxId);
        }
        return true;
    }
}
