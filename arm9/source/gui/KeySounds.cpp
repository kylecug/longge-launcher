#include "common.h"
#include <math.h>
#include <string.h>
#include <nds/arm9/cache.h>
#include <libtwl/ipc/ipcFifoSystem.h>
#include <../../libtwl7/include/libtwl/sound/soundChannel.h>
#include "ipcChannels.h"
#include "soundIpcCommand.h"
#include "KeySounds.h"

#define KEY_SOUNDS_RATE         32768
#define KEY_SOUNDS_FIRST_CHANNEL 2
#define KEY_SOUNDS_CHANNELS     4

namespace
{
    struct Tone
    {
        float startMs;
        float frequency;
        float overtone;     // relative level of the octave above
        float decayMs;      // exponential decay time constant
        float level;
    };

    struct SoundSpec
    {
        u32 lengthMs;
        const Tone* tones;
        u32 toneCount;
    };

    // A soft wooden tick for the cursor.
    constexpr Tone kMoveTones[] = { { 0.0f, 1568.0f, 0.25f, 6.0f, 0.45f } };
    // Two rising notes (E6 then B6) for confirm.
    constexpr Tone kSelectTones[] =
    {
        { 0.0f, 1318.5f, 0.2f, 18.0f, 0.45f },
        { 38.0f, 1975.5f, 0.2f, 30.0f, 0.42f }
    };
    // Two falling notes for back.
    constexpr Tone kBackTones[] =
    {
        { 0.0f, 1568.0f, 0.15f, 14.0f, 0.4f },
        { 32.0f, 1174.7f, 0.15f, 22.0f, 0.38f }
    };
    // A rounder, lower note for opening a menu or sheet.
    constexpr Tone kOpenTones[] =
    {
        { 0.0f, 1046.5f, 0.35f, 28.0f, 0.45f },
        { 18.0f, 1568.0f, 0.2f, 26.0f, 0.25f }
    };

    constexpr SoundSpec kSpecs[] =
    {
        { 45, kMoveTones, 1 },
        { 160, kSelectTones, 2 },
        { 130, kBackTones, 2 },
        { 140, kOpenTones, 2 }
    };

    constexpr u32 kSoundCount = sizeof(kSpecs) / sizeof(kSpecs[0]);
    constexpr u32 kMaxSamples = 160 * KEY_SOUNDS_RATE / 1000 + 4;

    // Each sound's samples, rounded up to a whole number of words.
    s8 sSamples[kSoundCount][(kMaxSamples + 3) & ~3] alignas(32);
    u32 sSampleWords[kSoundCount];

    struct alignas(32) PlayCmdList
    {
        u32 cmdCount;
        snd_ipc_cmd_setup_channel_t setup;
        u32 startChannels;
    };

    PlayCmdList sCmdLists[KEY_SOUNDS_CHANNELS] alignas(32);
    u32 sNextChannel = 0;

    void synthesize(u32 index)
    {
        const SoundSpec& spec = kSpecs[index];
        u32 count = spec.lengthMs * KEY_SOUNDS_RATE / 1000;
        s8* out = sSamples[index];
        memset(out, 0, sizeof(sSamples[index]));
        for (u32 i = 0; i < count; i++)
        {
            float tMs = i * 1000.0f / KEY_SOUNDS_RATE;
            float value = 0;
            for (u32 j = 0; j < spec.toneCount; j++)
            {
                const Tone& tone = spec.tones[j];
                float local = tMs - tone.startMs;
                if (local < 0)
                    continue;
                float attack = local < 1.5f ? local / 1.5f : 1.0f;
                float envelope = attack * expf(-local / tone.decayMs);
                float phase = 2.0f * (float)M_PI * tone.frequency * local / 1000.0f;
                value += tone.level * envelope * (sinf(phase) + tone.overtone * sinf(2.0f * phase));
            }
            // fade the last 3 ms so the end never clicks
            float tail = (count - i) * 1000.0f / KEY_SOUNDS_RATE;
            if (tail < 3.0f)
                value *= tail / 3.0f;
            int sample = (int)(value * 127.0f);
            if (sample > 127)
                sample = 127;
            else if (sample < -127)
                sample = -127;
            out[i] = (s8)sample;
        }
        sSampleWords[index] = (count + 3) >> 2;
    }
}

void KeySounds::Init()
{
    if (sInitialized)
        return;
    for (u32 i = 0; i < kSoundCount; i++)
        synthesize(i);
    DC_FlushRange(sSamples, sizeof(sSamples));
    sInitialized = true;
}

void KeySounds::Play(Sound sound)
{
    if (!sEnabled || !sInitialized)
        return;

    u32 index = (u32)sound;
    if (index >= kSoundCount)
        return;

    u32 slot = sNextChannel;
    sNextChannel = (sNextChannel + 1) % KEY_SOUNDS_CHANNELS;
    u32 channel = KEY_SOUNDS_FIRST_CHANNEL + slot;

    PlayCmdList& list = sCmdLists[slot];
    list.cmdCount = 2;
    list.setup.cmd = SND_IPC_CMD_SETUP_CHANNEL;
    list.setup.channel = channel;
    list.setup.sourceAddress = sSamples[index];
    list.setup.timer = (u16)-((33513982 + KEY_SOUNDS_RATE) / (KEY_SOUNDS_RATE * 2));
    list.setup.loopStart = 0;
    list.setup.length = sSampleWords[index];
    list.setup.control = SOUNDCNT_VOLUME(110) | SOUNDCNT_PAN(64) | SOUNDCNT_MODE_ONCE | SOUNDCNT_FORMAT_PCM8;
    list.startChannels = ((1u << channel) << 8) | SND_IPC_CMD_START_CHANNELS;
    DC_FlushRange(&list, sizeof(list));
    ipc_sendFifoMessage(IPC_CHANNEL_SOUND, (u32)&list);
}
