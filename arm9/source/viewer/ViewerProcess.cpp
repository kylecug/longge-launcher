#include "common.h"
#include <string.h>
#include <memory>
#include <libtwl/gfx/gfx.h>
#include <libtwl/gfx/gfxBackground.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/rtos/rtosIrq.h>
#include "core/StringUtil.h"
#include "App.h"
#include "VBlank.h"
#include "ViewerGfx.h"
#include "ViewerInput.h"
#include "ViewerScreen.h"
#include "TextReader.h"
#include "ImageViewer.h"
#include "ViewerProcess.h"
#include "gui/FrameRate.h"
#include <libtwl/gfx/gfxStatus.h>

char ViewerProcess::sPath[256];

void ViewerProcess::SetPath(const char* path)
{
    StringUtil::Copy(sPath, path, sizeof(sPath));
}

static bool isTextFile(const char* path)
{
    const char* dot = strrchr(path, '.');
    return dot && !strcasecmp(dot + 1, "txt");
}

void ViewerProcess::InitVram()
{
    REG_DISPCNT = 0;
    REG_DISPCNT_SUB = 0;
    mem_setVramAMapping(MEM_VRAM_AB_MAIN_BG_00000);
    mem_setVramBMapping(MEM_VRAM_AB_MAIN_BG_20000);
    mem_setVramCMapping(MEM_VRAM_C_SUB_BG_00000);
    mem_setVramDMapping(MEM_VRAM_D_LCDC);
    // the browser keeps its background tiles in F and G at the main BG start; mapped
    // there too they would mix into the pages, and clearing the pages would wipe them
    mem_setVramFMapping(MEM_VRAM_FG_LCDC);
    mem_setVramGMapping(MEM_VRAM_FG_LCDC);
    mem_setVramHMapping(MEM_VRAM_H_LCDC);
    mem_setVramIMapping(MEM_VRAM_I_LCDC);
    // clear every layer, so nothing from the browser shows for a frame
    memset((void*)0x06000000, 0, 256 * 1024);
    memset((void*)0x06200000, 0, 128 * 1024);
    REG_BLDCNT = 0;
    REG_BLDCNT_SUB = 0;
}

void ViewerProcess::Fade(bool in)
{
    for (int i = 0; i <= 16; i += 2)
    {
        int v = in ? 16 - i : i;
        REG_MASTER_BRIGHT = 0x4000 | v;
        REG_MASTER_BRIGHT_SUB = 0x4000 | v;
        VBlank::Wait();
    }
}

/// The vblank and vcount irqs of the 75 Hz mode (gui/FrameRate.h), for a screen that draws in 2D only. The reader turns it
/// on and off with its menu (FrameRate::SetLevel); at level 0 these do nothing but count the frames.
static void viewerVBlankIrq(u32)
{
    rtos_ackIrqMask(RTOS_IRQ_VCOUNT);
    FrameRate::VBlankIrq();
    VBlank::NotifyIrq();
}

static void viewerVCountIrq(u32)
{
    FrameRate::VCountIrq();
}

void ViewerProcess::Run()
{
    REG_MASTER_BRIGHT = 0x4010;
    REG_MASTER_BRIGHT_SUB = 0x4010;
    rtos_disableIrqMask(RTOS_IRQ_VCOUNT);
    rtos_setIrqFunc(RTOS_IRQ_VCOUNT, nullptr);
    InitVram();
    // the reader runs at the refresh rate its menu says (75 Hz by default)
    FrameRate::SetFrameUses3D(false);
    rtos_setIrqFunc(RTOS_IRQ_VCOUNT, viewerVCountIrq);
    rtos_ackIrqMask(RTOS_IRQ_VCOUNT);
    rtos_enableIrqMask(RTOS_IRQ_VCOUNT);
    rtos_setIrqFunc(RTOS_IRQ_VBLANK, viewerVBlankIrq);
    vgfx::TextFont::Init();

    auto top = std::make_unique<ViewerScreen>();
    auto bottom = std::make_unique<ViewerScreen>();
    top->Init(false);
    bottom->Init(true);
    auto input = std::make_unique<ViewerInput>();

    bool text = isTextFile(sPath);
    std::unique_ptr<TextReader> reader;
    std::unique_ptr<ImageViewer> viewer;
    bool opened;
    if (text)
    {
        reader = std::make_unique<TextReader>(*top, *bottom, *input);
        opened = reader->Open(sPath);
    }
    else
    {
        viewer = std::make_unique<ImageViewer>(*top, *bottom, *input);
        opened = viewer->Open(sPath);
    }

    if (opened)
    {
        VBlank::Wait();
        if (text) reader->Apply(); else viewer->Apply();
        if (text)
            Fade(true); // the picture viewer fades in on its loading screen
        while (!_exit)
        {
            input->Sample();
            bool running = text ? reader->Update() : viewer->Update();
            VBlank::Wait();
            if (text) reader->Apply(); else viewer->Apply();
            if (!running)
                break;
        }
        Fade(false);
        if (text) reader->Close(); else viewer->Close();
    }

    // back to 60 Hz before anything else runs: the browser starts its own mode, and a game would meet the shortened frames
    FrameRate::SetLevel(0);
    for (int i = 0; i < 4; i++)
        VBlank::Wait();
    gfx_setVCountMatchIrqEnabled(false);
    rtos_disableIrqMask(RTOS_IRQ_VCOUNT);
    rtos_setIrqFunc(RTOS_IRQ_VCOUNT, nullptr);

    // leave the hardware as the browser expects it: its textures go in VRAM A and its
    // backgrounds assume plain text layers, so no bitmap or turned layer may remain
    REG_BLDCNT = 0;
    REG_BLDCNT_SUB = 0;
    REG_BLDY = 0;
    REG_BLDY_SUB = 0;
    REG_DISPCNT = 0;
    REG_DISPCNT_SUB = 0;
    for (int engine = 0; engine < 2; engine++)
    {
        u32 io = engine ? 0x04001000 : 0x04000000;
        for (int bg = 0; bg < 4; bg++)
            *(vu16*)(io + 0x08 + bg * 2) = 0;
        for (int bg = 2; bg < 4; bg++)
        {
            u32 r = io + (bg == 2 ? 0x20 : 0x30);
            // all zero, as at power on: the browser never sets these and some of its
            // layers would show stray tiles through an identity matrix
            *(vs16*)(r + 0) = 0;
            *(vs16*)(r + 2) = 0;
            *(vs16*)(r + 4) = 0;
            *(vs16*)(r + 6) = 0;
            *(vs32*)(r + 8) = 0;
            *(vs32*)(r + 12) = 0;
        }
    }
    memset((void*)0x06000000, 0, 256 * 1024);
    memset((void*)0x06200000, 0, 128 * 1024);
    if (!_exit)
        gProcessManager.Goto<App>();
}
