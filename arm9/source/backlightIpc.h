#pragma once

/// @brief Sets the backlight level (0 = low .. 3 = max) on a DS Lite (PMIC) or a DSi (MCU, 1..4) through the
///        ARM7. Fire-and-forget: the ARM7 applies it on its main thread (the
///        PMIC shares the SPI bus with the touch screen) and only after
///        detecting a DS Lite — on the original DS the backlight register
///        mirrors the control register and must not be written. The level
///        persists into the launched game until the console powers off.
void backlight_setLevel(unsigned int level);

/// @brief Registers the reply handler and asks the ARM7 whether this console
///        has backlight levels at all. Call once after the ARM7 is up.
void backlight_init();

/// @brief Whether the console has the DS Lite's four backlight levels. True
///        until the ARM7 has answered, so nothing is hidden by mistake; false
///        on the original DS, the DSi, and a 3DS running in DSi mode.
bool backlight_hasLevels();

/// @brief Turns the two backlights on or off (the screen saver). Fire-and-forget.
void backlight_setScreens(bool top, bool bottom);

/// @brief The battery as the ARM7 last reported it.
struct BatteryState
{
    bool valid = false;
    /// @brief 0..15; a DS reports only 1 (low) or 15.
    u8 level = 15;
    bool charging = false;
    /// @brief Whether the level is a real one (DSi), not just low or not.
    bool hasLevels = false;
};

/// @brief Asks the ARM7 for the battery; the answer turns up in battery_get a
///        frame or two later. Call from the main thread.
void battery_request();
BatteryState battery_get();
