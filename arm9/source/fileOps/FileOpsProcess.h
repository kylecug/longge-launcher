#pragma once
#include "services/process/IProcess.h"
#include "FileAction.h"

/// @brief Runs one file action of SELECT's menu with the dialogs of the GBA slot pages (the
///        keyboard, the choices, the progress with its cancel, the messages), then gives the
///        screens back to the launcher, which shows the list where it was.
class alignas(32) FileOpsProcess : public IProcess
{
public:
    FileOpsProcess() { }

    void Run() override;
    void Exit() override { _exit = true; }

private:
    volatile bool _exit = false;
};
