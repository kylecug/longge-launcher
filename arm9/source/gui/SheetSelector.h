#pragma once
#include "animation/Spring.h"
#include "gui/ObjSelector.h"
#include "gui/FrameRate.h"

/// @brief The selection bar of a sheet of entries, gliding from the entry it
///        was on to the focused one and stretching to its width on the way. It
///        works relative to the sheet, so it rides along when the sheet slides.
class SheetSelector
{
public:
    /// @brief Follows the focused entry, or fades out when none of them has the focus.
    /// @param sheetPosition The sheet's position.
    /// @param focused The focused entry's bounds, or nullptr.
    void Update(const Point& sheetPosition, const Rectangle* focused)
    {
        int step = FrameRate::Frames(60) != 60 ? 26 : 32;
        if (focused)
        {
            int x = focused->GetX() - sheetPosition.x;
            int y = focused->GetY() - sheetPosition.y;
            if (!_valid)
            {
                _x.Set(x);
                _y.Set(y);
                _width.Set(focused->GetWidth());
                _valid = true;
            }
            else
            {
                _x.SetTarget(x);
                _y.SetTarget(y);
                _width.SetTarget(focused->GetWidth());
            }
            _visibility = std::min(256, _visibility + step);
        }
        else
        {
            _visibility = std::max(0, _visibility - step);
        }
        _x.Update(Spring::Speed::Fast);
        _y.Update(Spring::Speed::Fast);
        _width.Update(Spring::Speed::Fast);
    }

    /// @brief How much of an entry the bar covers right now, 0 to 256.
    int GetAmount(const Point& sheetPosition, const Rectangle& entry) const
    {
        if (!_valid)
            return 0;
        int amount = ObjSelector::Overlap(sheetPosition.x + _x.GetValue(), sheetPosition.y + _y.GetValue(),
            _width.GetValue(), entry);
        return amount * _visibility >> 8;
    }

    void Draw(GraphicsContext& graphicsContext, const Point& sheetPosition, u32 vramOffset,
        const MaterialColorScheme& scheme, const Rgb<8, 8, 8>& surface) const
    {
        if (!_valid)
            return;
        ObjSelector::Draw(graphicsContext, vramOffset, sheetPosition.x + _x.GetValue(),
            sheetPosition.y + _y.GetValue(), _width.GetValue(), _visibility, scheme, surface);
    }

private:
    Spring _x;
    Spring _y;
    Spring _width;
    bool _valid = false;
    int _visibility = 0;
};
