#include "common.h"
#include <libtwl/sys/twlScfg.h>
#include "core/Environment.h"
#include "dsiClock.h"

static bool sBoosted = false;
static u16 sOriginalClock = 0;

static void waitForClock()
{
    // the CPU needs a few cycles before it runs steady at the new speed
    for (int i = 0; i < 16; i++)
        asm volatile("nop");
}

void dsiClock_boost()
{
    if (!Environment::IsDsiMode())
        return;
    // bit 31 says the SCFG registers are still open to us
    if (!(REG_SCFG_EXT & 0x80000000))
        return;
    sOriginalClock = REG_SCFG_CLK;
    if (!(sOriginalClock & 1))
    {
        REG_SCFG_CLK = sOriginalClock | 1;
        waitForClock();
    }
    sBoosted = true;
}

void dsiClock_restore()
{
    if (!sBoosted)
        return;
    if ((REG_SCFG_CLK & 1) != (sOriginalClock & 1))
    {
        REG_SCFG_CLK = sOriginalClock;
        waitForClock();
    }
    sBoosted = false;
}

bool dsiClock_isBoosted()
{
    return sBoosted;
}
