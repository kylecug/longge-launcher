#include "common.h"
#include <libtwl/gfx/gfxStatus.h>
#include <nds/input.h>
#include <libtwl/gfx/gfx.h>
#include "FrameRate.h"

#define FIRST_JUMP_LINE         202
// the last line of the range Nintendo's SDK allows, and as far as the first jump goes
#define FIRST_JUMP_LIMIT        211
#define FIRST_JUMP_LINES        9
// one line after the 3D engine starts the next picture
#define SECOND_JUMP_LINE        216

enum
{
    PHASE_IDLE = 0,
    PHASE_FIRST,
    PHASE_SECOND
};

bool FrameRate::VBlankIrq()
{
    int level = sRequested;
    bool hide3D = false;
    if (level > kLevelLimit3D)
    {
        if (sFrameUses3D)
            level = kLevelLimit3D;
        else
            hide3D = true;
    }
    // bit 8 of the main display control shows BG0, the 3D layer only when bit 3 says so: the
    // classic screen draws its list on BG0 as a tiled background, which stays
    if (hide3D)
    {
        if ((REG_DISPCNT & (1 << 8)) && (REG_DISPCNT & (1 << 3)))
        {
            REG_DISPCNT &= ~(1 << 8);
            sBg0Hidden = true;
        }
    }
    else if (sBg0Hidden)
    {
        REG_DISPCNT |= 1 << 8;
        sBg0Hidden = false;
    }
    sActive = level;
    if (!sActive)
    {
        sPhase = PHASE_IDLE;
        return false;
    }
    sPhase = PHASE_FIRST;
    gfx_setVCountMatchLine(FIRST_JUMP_LINE);
    gfx_setVCountMatchIrqEnabled(true);
    return true;
}

FrameRate::IrqResult FrameRate::VCountIrq()
{
    u32 line = gfx_getVCount();
    if (sPhase == PHASE_FIRST)
    {
        // An irq held back by a long dma can come late. The first jump is only made
        // while it still lands in the SDK's range; the second one is made at once
        // when its line has already gone by.
        if (line >= FIRST_JUMP_LINE && line + FIRST_JUMP_LINES <= FIRST_JUMP_LIMIT)
        {
            gfx_setVCount(line + FIRST_JUMP_LINES);
            line += FIRST_JUMP_LINES;
        }
        if (kSecondTarget[sActive] == 0)
        {
            sPhase = PHASE_IDLE;
            return IrqResult::SkipDone;
        }
        if (line < SECOND_JUMP_LINE)
        {
            sPhase = PHASE_SECOND;
            gfx_setVCountMatchLine(SECOND_JUMP_LINE);
            gfx_setVCountMatchIrqEnabled(true);
            return IrqResult::Handled;
        }
    }
    else if (sPhase != PHASE_SECOND)
    {
        return IrqResult::NotMine;
    }

    u32 target = kSecondTarget[sActive];
    if (line >= SECOND_JUMP_LINE && line < target)
        gfx_setVCount(target);
    sPhase = PHASE_IDLE;
    return IrqResult::SkipDone;
}

void FrameRate::CheckBootKeys()
{
    // KEYINPUT bits are 0 while a key is held; bit 2 is SELECT
    if (!(REG_KEYINPUT & (1 << 2)))
        sHeldOff = true;
}

int FrameRate::BlankLinesLeft(int line, int endLine)
{
    if (line < 192 || line >= endLine)
        return 0;
    if (!sActive || endLine <= FIRST_JUMP_LINE)
        return endLine - line;
    int afterJump = endLine > FIRST_JUMP_LIMIT ? endLine - FIRST_JUMP_LIMIT : 0;
    if (line < FIRST_JUMP_LINE)
        return (FIRST_JUMP_LINE - line) + afterJump;
    if (line < FIRST_JUMP_LIMIT)
        return afterJump; // the jump is due any moment: count only what comes after it
    return endLine - line;
}
