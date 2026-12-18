#pragma once
#include "common.h"
#include "fileOps/FileJob.h"

/// @brief The first Longge SC that opens the game picked in the launcher.
#define LONGGE_LAUNCH_VERSION 65
/// @brief The first Longge SC that opens a NOR game picked in the launcher.
#define LONGGE_NOR_LAUNCH_VERSION 67

/// @brief What the launcher does with the cart in the GBA slot, each as one job of its own windows
///        (see FileJob): the firmware check, the flash backup, the update, the rescue write and the
///        USB mode. They were the stand-alone Longge DS app's pages.
namespace GbaTools
{
    enum class Tool { Check, Backup, Update, Rescue, Usb };

    void Run(FileJob& job, Tool tool);

    /// @brief What comes before the switch to GBA mode: the cart is looked at, the firmware is checked
    ///        to be new enough for the game, the game's save is copied to the DS card. When all is well
    ///        the job asks for the switch (FileJob::StartGba); else it says what is wrong.
    void Prepare(FileJob& job, const char* game, bool saveBackup);

    /// @brief What the ARM7 says in USB mode, as the lines of the window.
    struct UsbStatus
    {
        bool mounted = false;
        char lines[6][96];
        int lineCount = 0;
    };
    void ReadUsb(UsbStatus& status);
}
