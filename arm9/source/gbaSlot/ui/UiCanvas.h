#pragma once
#include "common.h"

/// @brief A 15 bit colour with the opaque bit a 16 bit bitmap BG needs.
constexpr u16 UiRgb(int r, int g, int b)
{
    return (u16)(0x8000 | (r & 31) | ((g & 31) << 5) | ((b & 31) << 10));
}

/// @brief Mixes two colours: alpha 0 is a, 32 is b.
static inline u16 uiBlend(u16 a, u16 b, int alpha)
{
    u32 da = (a | (a << 16)) & 0x03E07C1F;
    u32 db = (b | (b << 16)) & 0x03E07C1F;
    u32 r = ((da * (32 - alpha) + db * alpha) >> 5) & 0x03E07C1F;
    return (u16)(0x8000 | ((r | (r >> 16)) & 0x7FFF));
}

#define UI_MAX_RADIUS 16

/// @brief The coverage (0..32) of the pixels of a rounded corner of radius r,
///        r x r, the corner pixel first.
const u8* uiCornerTable(int r);

/// @brief A clock digit of the generated assets.
struct UiDigit
{
    u8 width;
    const u8* data;
};

/// @brief A 256x192 picture in main RAM that the UI draws into. It reaches a
///        screen only through Ui::Present, so nothing half drawn is ever seen.
///        Every alpha is 0..32.
class UiCanvas
{
public:
    static constexpr int W = 256;
    static constexpr int H = 192;

    UiCanvas();
    ~UiCanvas();

    u16* Pixels() { return _px; }
    const u16* Pixels() const { return _px; }

    void SetClip(int x, int y, int w, int h);
    void ResetClip();

    void Fill(int x, int y, int w, int h, u16 color, int alpha = 32);
    void GradientV(int x, int y, int w, int h, u16 top, u16 bottom);
    void RoundRect(int x, int y, int w, int h, int r, u16 color, int alpha = 32);
    void RoundRectStroke(int x, int y, int w, int h, int r, u16 color, int alpha = 32);
    /// @brief A soft shadow under a rounded rectangle.
    void Shadow(int x, int y, int w, int h, int r, int strength = 8);
    void Circle(int cx, int cy, int r, u16 color, int alpha = 32);
    /// @brief A 4 bit mask (two pixels a byte, low nibble first).
    void Mask4(const u8* data, int w, int h, int x, int y, u16 color, int alpha = 32);
    /// @brief An 8 bit mask with the coverage in the top nibble (nft2 a5i3).
    void Mask8(const u8* data, int stride, int w, int h, int x, int y, u16 color, int alpha = 32);
    /// @brief An opaque picture, scaled by num/den with nearest pixels.
    void Blit(const u16* image, int w, int h, int x, int y, int num = 1, int den = 1);

    void CopyFrom(const UiCanvas& src);
    void CopyRect(const UiCanvas& src, int x, int y, int w, int h);
    /// @brief This canvas becomes src, darkened (amount 0..32).
    void DimFrom(const UiCanvas& src, int amount);

private:
    u16* _px;
    int _cx0, _cy0, _cx1, _cy1;

    bool Clip(int& x, int& y, int& w, int& h) const;
};
