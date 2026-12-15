#pragma once
#include "common.h"
#include "services/process/IProcess.h"

/// Runs the text reader or the picture viewer for one file, then goes back to the
/// browser, which opens on the same folder with the file highlighted.
class ViewerProcess : public IProcess
{
public:
    ViewerProcess() { }

    static void SetPath(const char* path);

    void Run() override;
    void Exit() override { _exit = true; }

private:
    void InitVram();
    void Fade(bool in);

    volatile bool _exit = false;
    static char sPath[256];
};
