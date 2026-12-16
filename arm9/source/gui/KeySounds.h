#pragma once

/// @brief Short interface sounds (cursor moves, confirm, back), played on the ARM7 sound
///        channels 2 to 5. The BGM keeps channels 0 and 1. The samples are synthesised
///        once at startup, so no sound files are needed on the SD card.
class KeySounds
{
public:
    enum class Sound
    {
        Move,
        Select,
        Back,
        Open
    };

    /// @brief Builds the samples. Call once at startup, before Play.
    static void Init();

    static void SetEnabled(bool enabled) { sEnabled = enabled; }
    static bool IsEnabled() { return sEnabled; }

    /// @brief Plays the given sound if key sounds are enabled.
    static void Play(Sound sound);

    /// @brief Plays the start-up chime on channel 6, whether or not key sounds are on
    ///        (the Intro setting decides). Its samples are made now, on the heap.
    static void PlayChime();

    /// @brief Plays 8 bit signed mono samples that stay valid, on the chime's channel.
    static void PlaySample(const void* samples, u32 byteCount, u32 rate);
    static void StopSample();

    /// @brief Frees the chime's samples once it has played. Call once a frame.
    static void Update();

private:
    static inline bool sEnabled = true;
    static inline bool sInitialized = false;
};
