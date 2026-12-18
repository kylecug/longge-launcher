#include "common.h"
#include "core/mini-printf.h"
#include "core/Environment.h"
#include "fat/ff.h"
#include "gbaSlot/GbaCart.h"
#include "gbaSlot/scsd/scsd.h"
#include "GbaVolume.h"

static FATFS sGbaFs;

bool GbaVolume::IsSupported()
{
    // the DSi and the 3DS have no GBA slot
    return !Environment::IsDsiMode();
}

bool GbaVolume::Mount(int& error)
{
    error = 0;
    if (sMounted)
        return true;
    if (!IsSupported())
    {
        error = -1;
        return false;
    }
    GbaCart::ClaimSlot();
    GbaCartInfo cart = GbaCart::Detect();
    if (!cart.present || !cart.superFw)
    {
        // a cart that is not a Supercard with SuperFW has no SD card to offer
        GbaCart::ReleaseSlot();
        error = -1;
        return false;
    }
    GbaCart::ClaimSlot();
    scsd_info_t info;
    unsigned result = scsd_init(&info);
    if (result != SCSD_OK)
    {
        error = (int)result;
        scsd_release();
        return false;
    }
    FRESULT mounted = f_mount(&sGbaFs, "gba:", 1);
    if (mounted != FR_OK)
    {
        error = 100 + (int)mounted;
        scsd_release();
        return false;
    }
    sMounted = true;
    return true;
}

void GbaVolume::Unmount()
{
    if (!sMounted)
        return;
    f_mount(nullptr, "gba:", 0);
    scsd_release(); // flash mode, SD interface off
    sMounted = false;
}

const char* GbaVolume::ErrorText(int error, bool chinese)
{
    static char text[64];
    if (error < 0)
        return chinese ? "GBA 卡槽需要插入 Supercard" : "Needs a Supercard in the GBA slot";
    if (error >= 100)
    {
        mini_snprintf(text, sizeof(text), chinese ? "无法读取 GBA 卡的 SD 卡（FAT 错误 %d）" : "Unable to read the GBA card's SD card (FAT %d)", error - 100);
        return text;
    }
    mini_snprintf(text, sizeof(text), chinese ? "GBA 卡的 SD 卡无响应（错误 %d）" : "The GBA card's SD card does not respond (%d)", error);
    return text;
}
