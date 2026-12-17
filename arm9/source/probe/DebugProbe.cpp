#include "common.h"
#include <string.h>
#include "DebugProbe.h"

// the magic is built here, not stored whole, so that the copy of this text in the cartridge is only an initial value
[[gnu::used]] DebugProbe gDebugProbe = { { 'L', 'G', 'D', 'B', 'G', 'P', 'R', 'O', 'B', 'E', '1', 0 } };

void debugProbe_setProcess(const char* prettyFunction)
{
    const char* t = prettyFunction ? strstr(prettyFunction, "T = ") : nullptr;
    char name[sizeof(gDebugProbe.process)] = "?";
    if (t)
    {
        t += 4;
        int n = 0;
        while (t[n] && t[n] != ';' && t[n] != ']' && n < (int)sizeof(name) - 1)
        {
            name[n] = t[n];
            n++;
        }
        name[n] = 0;
    }
    strncpy(gDebugProbe.process, name, sizeof(gDebugProbe.process) - 1);
    debugProbe_flush();
}
