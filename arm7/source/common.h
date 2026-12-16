#pragma once
#include <nds/ndstypes.h>
#include <libtwl/rtos/rtosMutex.h>

/// @brief Taken around every DS card command: the DLDI driver and the DSpico
///        USB port both talk through the card slot.
extern rtos_mutex_t gCardMutex;
