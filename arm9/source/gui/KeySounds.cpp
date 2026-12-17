#include "common.h"
#include <math.h>
#include <string.h>
#include <stdlib.h>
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

    s16 sSine[256];

    void buildSine()
    {
        for (int i = 0; i < 256; i++)
            sSine[i] = (s16)(sinf(i * 2.0f * (float)M_PI / 256.0f) * 32767.0f);
    }

    // Fixed point with a sine table and a decay factor applied per sample: the ARM9 has no
    // FPU, so a sinf/expf per sample (as before) took seconds at start.
    void synthesize(u32 index)
    {
        const SoundSpec& spec = kSpecs[index];
        u32 count = spec.lengthMs * KEY_SOUNDS_RATE / 1000;
        s8* out = sSamples[index];
        memset(out, 0, sizeof(sSamples[index]));
        static s32 acc[(kMaxSamples + 3) & ~3];
        memset(acc, 0, sizeof(acc));
        for (u32 j = 0; j < spec.toneCount; j++)
        {
            const Tone& tone = spec.tones[j];
            u32 start = (u32)(tone.startMs * KEY_SOUNDS_RATE / 1000.0f);
            u32 step = (u32)(((u64)(u32)tone.frequency << 24) / KEY_SOUNDS_RATE);
            u32 over = (u32)(tone.overtone * 256.0f);
            u32 level = (u32)(tone.level * 256.0f);
            u32 decay = (u32)(65536.0f * expf(-1000.0f / (tone.decayMs * (float)KEY_SOUNDS_RATE)));
            u32 attackLen = KEY_SOUNDS_RATE * 3 / 2000;   // 1.5 ms
            u32 phase = 0, phase2 = 0, envelope = 65536;
            for (u32 i = start; i < count; i++)
            {
                u32 local = i - start;
                u32 attack = local < attackLen ? local * 65536 / attackLen : 65536;
                s32 wave = sSine[(phase >> 16) & 255] + (s32)(((s32)sSine[(phase2 >> 16) & 255] * (s32)over) >> 8);
                s32 value = (s32)(((s64)wave * (s32)((u64)envelope * attack >> 16)) >> 16);
                acc[i] += (value * (s32)level) >> 8;
                phase += step;
                phase2 += step * 2;
                envelope = (u32)(((u64)envelope * decay) >> 16);
            }
        }
        u32 tailLen = KEY_SOUNDS_RATE * 3 / 1000;   // the last 3 ms fade so the end never clicks
        for (u32 i = 0; i < count; i++)
        {
            s32 sample = acc[i] >> 8;
            u32 left = count - i;
            if (left < tailLen)
                sample = sample * (s32)left / (s32)tailLen;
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
    buildSine();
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

// The start-up chime: a bell-like rising arpeggio, C6 E6 G6 C7, each note with a
// quiet octave above and a long soft decay. Synthesised with a sine table and
// fixed point, which takes a few milliseconds instead of a long float loop.
#define CHIME_RATE          16384
#define CHIME_CHANNEL       6
#define CHIME_LENGTH_MS     1500

namespace
{
    struct ChimeNote
    {
        u32 startMs;
        u32 frequency;
        u32 level;      // of 256
        u32 decayMs;    // time to fall to about a third
    };

    constexpr ChimeNote kChimeNotes[] =
    {
        { 0, 1047, 150, 420 },
        { 95, 1319, 140, 440 },
        { 190, 1568, 135, 480 },
        { 300, 2093, 120, 620 }
    };

    s8* sChime = nullptr;
    u32 sChimeFrames = 0;
    PlayCmdList sChimeCmdList alignas(32);

}

void KeySounds::PlayChime()
{
    if (sChime)
        return;
    u32 count = CHIME_LENGTH_MS * CHIME_RATE / 1000;
    count = (count + 3) & ~3;
    sChime = (s8*)malloc(count);
    if (!sChime)
        return;
    buildSine();
    memset(sChime, 0, count);
    for (const ChimeNote& note : kChimeNotes)
    {
        u32 start = note.startMs * CHIME_RATE / 1000;
        // phase step: table entries per sample, in 16.16 fixed point
        u32 step = (u32)(((u64)note.frequency << 24) / CHIME_RATE);
        u32 phase = 0;
        u32 phase2 = 0;
        // envelope in 16.16: multiplied by a factor just under 1 every sample
        u32 envelope = 65536;
        u32 decay = (u32)(65536.0f * expf(-1000.0f / (note.decayMs * (float)CHIME_RATE)));
        for (u32 i = start; i < count; i++)
        {
            u32 local = i - start;
            // a 2 ms attack so the note starts without a click
            u32 attack = local < CHIME_RATE / 500 ? local * 65536 / (CHIME_RATE / 500) : 65536;
            s32 tone = sSine[(phase >> 16) & 255] + (sSine[(phase2 >> 16) & 255] >> 2);
            s32 value = (s32)(((s64)tone * (s32)((u64)envelope * attack >> 16)) >> 16);
            value = value * (s32)note.level >> 8;
            s32 sample = sChime[i] + (value >> 9);
            if (sample > 127)
                sample = 127;
            else if (sample < -127)
                sample = -127;
            sChime[i] = (s8)sample;
            phase += step;
            phase2 += step * 2;
            envelope = (u32)(((u64)envelope * decay) >> 16);
        }
    }
    // the last 20 ms fade out so the end never clicks
    u32 tail = CHIME_RATE / 50;
    for (u32 i = 0; i < tail; i++)
        sChime[count - 1 - i] = (s8)(sChime[count - 1 - i] * (s32)i / (s32)tail);
    DC_FlushRange(sChime, count);

    PlayCmdList& list = sChimeCmdList;
    list.cmdCount = 2;
    list.setup.cmd = SND_IPC_CMD_SETUP_CHANNEL;
    list.setup.channel = CHIME_CHANNEL;
    list.setup.sourceAddress = sChime;
    list.setup.timer = (u16)-((33513982 + CHIME_RATE) / (CHIME_RATE * 2));
    list.setup.loopStart = 0;
    list.setup.length = count >> 2;
    list.setup.control = SOUNDCNT_VOLUME(127) | SOUNDCNT_PAN(64) | SOUNDCNT_MODE_ONCE | SOUNDCNT_FORMAT_PCM8;
    list.startChannels = ((1u << CHIME_CHANNEL) << 8) | SND_IPC_CMD_START_CHANNELS;
    DC_FlushRange(&list, sizeof(list));
    ipc_sendFifoMessage(IPC_CHANNEL_SOUND, (u32)&list);
    // freed a little after it ends (see Update)
    sChimeFrames = (CHIME_LENGTH_MS + 500) * 60 / 1000;
}

void KeySounds::Update()
{
    if (sChime && sChimeFrames && --sChimeFrames == 0)
    {
        free(sChime);
        sChime = nullptr;
    }
}

// A fixed sample played on the chime's channel: the Longge boot and sleep sounds, 8 bit
// signed samples that live in the binary, so nothing is copied or freed.
void KeySounds::PlaySample(const void* samples, u32 byteCount, u32 rate)
{
    u32 words = byteCount >> 2;
    if (!samples || words == 0 || rate == 0)
        return;
    PlayCmdList& list = sChimeCmdList;
    list.cmdCount = 2;
    list.setup.cmd = SND_IPC_CMD_SETUP_CHANNEL;
    list.setup.channel = CHIME_CHANNEL;
    list.setup.sourceAddress = samples;
    list.setup.timer = (u16)-((33513982 + rate) / (rate * 2));
    list.setup.loopStart = 0;
    list.setup.length = words;
    list.setup.control = SOUNDCNT_VOLUME(127) | SOUNDCNT_PAN(64) | SOUNDCNT_MODE_ONCE | SOUNDCNT_FORMAT_PCM8;
    list.startChannels = ((1u << CHIME_CHANNEL) << 8) | SND_IPC_CMD_START_CHANNELS;
    DC_FlushRange(samples, words << 2);
    DC_FlushRange(&list, sizeof(list));
    ipc_sendFifoMessage(IPC_CHANNEL_SOUND, (u32)&list);
}

void KeySounds::StopSample()
{
    ipc_sendFifoMessage(IPC_CHANNEL_SOUND, ((1u << CHIME_CHANNEL) << 8) | SND_IPC_CMD_STOP_CHANNELS);
}
