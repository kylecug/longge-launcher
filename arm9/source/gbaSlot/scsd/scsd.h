// Supercard (SuperChis) SD card on the NDS ARM9, read only. See scsd.c.
#pragma once
#include <stdint.h>
#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct
{
    uint32_t blockCount; // 512 byte blocks
    bool sdhc;
    char product[6];     // CID product name, NUL terminated
} scsd_info_t;

#define SCSD_OK               0
#define SCSD_ERR_NO_STARTUP   1
#define SCSD_ERR_BAD_IDENT    2
#define SCSD_ERR_BAD_INIT     3
#define SCSD_ERR_BAD_CAP      4
#define SCSD_ERR_BAD_MODEXCH  5
#define SCSD_ERR_BAD_BUSSEL   6
#define SCSD_ERR_BADREAD      8
#define SCSD_ERR_BADWRITE     9

/// @brief Writes the Supercard mode register (magic 0xA55A twice, then the mode twice).
///        Bit 0: SDRAM instead of flash, bit 1: SD interface, bit 2: writable.
void scsd_setMode(uint16_t mode);

/// @brief Turns the SD interface on (flash mapped, read only) and starts the card.
unsigned scsd_init(scsd_info_t* info);

/// @brief Reads blocks; the card must have been started with scsd_init.
unsigned scsd_readBlocks(void* buffer, uint32_t block, unsigned count);

/// @brief Writes blocks (multi block write, three tries); the caller reads them back.
unsigned scsd_writeBlocks(const void* buffer, uint32_t block, unsigned count);

/// @brief Whether scsd_init succeeded (and the card was not given back since).
bool scsd_isReady(void);

/// @brief Puts the cart back in plain flash mode (SD interface off).
void scsd_release(void);

#ifdef __cplusplus
}
#endif
