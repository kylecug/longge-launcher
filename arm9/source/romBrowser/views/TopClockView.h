#pragma once
#include <memory>
#include "gui/views/View.h"
#include "services/clock/Clock.h"
#include "gui/font/nitroFont2.h"

struct MaterialColorScheme;
class IFontRepository;

/// @brief The clock and the week at the top left of the top screen in the modern themes:
///        the time in big digits, the date under it, and the days of this week with today
///        in the accent color.
///
///        The top screen has only 16 KB for sprites and the game's card already takes most
///        of it, so the clock is drawn into a background layer of its own instead (sub BG2,
///        a 256 color tiled layer with extended palette slot 2, VRAM C 0x9000 map and
///        0x10000 tiles, which nothing else on the top screen uses). It is redrawn in
///        memory when the minute or the day changes and copied in vblank, so a frame never
///        waits on it. Reads the time from Clock, which never blocks either.
class TopClockView : public View
{
    SHARED_ONLY(TopClockView)

public:
    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    void VBlank() override;

    Rectangle GetBounds() const override
    {
        return Rectangle(_position.x, _position.y, kWidth, kHeight);
    }

private:
    static constexpr int kWidth = 128;
    static constexpr int kHeight = 96;
    static constexpr int kDays = 7;

    const MaterialColorScheme* _materialColorScheme;
    const nft2_header_t* _dateFont;
    const nft2_header_t* _initialFont;
    const nft2_header_t* _numberFont;
    const nft2_header_t* _todayFont;
    bool _chinese;
    u32 _clockVersion = 0;
    bool _haveTime = false;
    Clock::Now _now {};
    int _shownDay = -1;
    int _shownMinute = -1;
    bool _drawn = false;
    int _batteryTimer = 0;
    u32 _shownBattery = 0;   // level | charging << 4 | shown << 5, as last drawn
    bool _layerOn = false;
    bool _palettePending = true;
    volatile bool _tilesPending = false;
    std::unique_ptr<u8[]> _canvas;      // one byte a pixel: palette index, 0 is clear
    std::unique_ptr<u8[]> _lineBuffer;  // a 16 pixel high line of text, as the font draws it
    std::unique_ptr<u8[]> _tiles;       // the canvas as 8 bit tiles, ready to copy

    TopClockView(const MaterialColorScheme* materialColorScheme, const IFontRepository* fontRepository);

    void Redraw();
    u32 GetBatteryKey() const;
    void DrawBattery(u32 key);
    void DrawDigit(int glyph, int x, int y, u32 colorSet);
    void DrawText(const nft2_header_t* font, const char* text, int x, int y, int width, bool center, u32 colorSet);
};
