#include "common.h"
#include "VBlank.h"

rtos_event_t VBlank::sEvent;
volatile u32 VBlank::sFrames = 0;
