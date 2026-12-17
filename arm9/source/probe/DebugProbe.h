#pragma once
#include "common.h"

/// @brief A block in the launcher's RAM that says what it is doing, for the test tools: they find it by its
///        magic in the emulator's memory (tools/ds-debug/probe.py) and read it, no screenshots. Written once
///        a frame, never read by the launcher itself.
struct alignas(8) DebugProbe
{
    char magic[16];         // "LGDBGPROBE1" (a copy of this text in the binary is not the live block: look at frame)
    u32 frame;              // counts up while the browser runs
    u32 launches;           // how many times a file was launched
    char process[40];       // the running process: "App", "ViewerProcess", "GbaSlotProcess", ...
    s32 state;              // RomBrowserState
    s32 page;               // BrowserPage
    s32 count;              // items in the list
    s32 selectedIndex;
    s32 marked;
    char path[160];         // the folder shown
    char selected[96];      // the selected item's name
    char lastLaunch[224];   // what the last A on a file opened: the path and the name
    // the text reader (while it runs)
    u32 rdOffset;           // the line at the top of the first screen
    u32 rdSize;             // the book
    s32 rdRotation;
    s32 rdSpacing;
    s32 rdTheme;
    s32 rdFull;
    s32 rdChapters;
    s32 rdAuto;
};

extern DebugProbe gDebugProbe;

/// @brief Notes the running process (from a __PRETTY_FUNCTION__ of Goto<T>: the T is cut out).
void debugProbe_setProcess(const char* prettyFunction);

/// @brief Makes the compiler keep every store made to the probe so far: nothing in the program reads it (the test tools do,
///        from outside), and link time optimisation would otherwise drop the stores.
static inline void debugProbe_flush()
{
    asm volatile("" : : "r"(&gDebugProbe) : "memory");
}
