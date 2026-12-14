/*
 * Supercard (SuperChis) SD card on the NDS ARM9, read only: lets Longge DS list
 * the games on the cart's own SD card. Adapted from SuperFW's
 * src/supercard_driver.c (the SD mode init and the multi block read).
 *
 * Copyright (C) 2024 David Guillen Fandos <david@davidgf.net>
 *
 * This program is free software: you can redistribute it and/or
 * modify it under the terms of the GNU General Public License as
 * published by the Free Software Foundation, either version 3 of the
 * License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful, but
 * WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 *
 * Writes go through scsd_writeBlocks only (the file manager). The firmware
 * resets and starts the card again (CMD0 first) when it boots, so leaving it in
 * transfer state is fine.
 */

#include <string.h>
#include "scsd.h"

void scsd_empty_clocks(unsigned count);
bool scsd_wait_cmd_idle(unsigned timeout);
bool scsd_wait_dat0_idle(unsigned timeout);
bool scsd_receive_response(uint8_t* buffer, unsigned size, unsigned timeout);
void scsd_send_command(const uint8_t* buffer, unsigned size);
int scsd_read_sectors(uint8_t* buffer, unsigned count, unsigned timeout);
unsigned scsd_write_block(const uint8_t* buffer, const uint8_t* crc8);

#define REG_SC_MODE        (*(volatile uint16_t*)0x09FFFFFE)
#define MODESWITCH_MAGIC   0xA55A

#define WAIT_IDLE_TIMEOUT    0x800000
#define WAIT_RESP_TIMEOUT     0x60000
#define WAIT_READY_COUNT         4096
#define WAIT_EREADY_TIMEOUT  0x200000
#define WAIT_DATA_TIMEOUT    0x400000

#define OCR_CCS         0x40000000
#define OCR_NBUSY       0x80000000
#define OCR_V30         0x00040000

#define SD_MAX_RESP       8
#define SD_MAX_RESP_BUF  20

#define SD_CMD0    0
#define SD_CMD2    2
#define SD_CMD3    3
#define SD_CMD7    7
#define SD_CMD8    8
#define SD_CMD9    9
#define SD_CMD12  12
#define SD_CMD16  16
#define SD_CMD13  13
#define SD_CMD18  18
#define SD_CMD25  25
#define SD_CMD55  55
#define SD_ACMD6   6
#define SD_ACMD41 41

static bool sIsSdhc;
static uint16_t sRca;
static bool sReady;

static uint8_t crc7(const uint8_t* buf, unsigned size)
{
    uint8_t crc = 0;
    for (unsigned i = 0; i < size; i++)
    {
        crc ^= buf[i];
        for (unsigned j = 0; j < 8; j++)
            crc = (crc & 0x80) ? (uint8_t)((crc << 1) ^ 0x12) : (uint8_t)(crc << 1);
    }
    return crc | 1;
}

void scsd_setMode(uint16_t mode)
{
    REG_SC_MODE = MODESWITCH_MAGIC;
    REG_SC_MODE = MODESWITCH_MAGIC;
    REG_SC_MODE = mode;
    REG_SC_MODE = mode;
}

static bool sendRaw(uint8_t cmd, uint32_t arg)
{
    uint8_t buf[6] = { (uint8_t)(0x40 | cmd), (uint8_t)(arg >> 24), (uint8_t)(arg >> 16),
        (uint8_t)(arg >> 8), (uint8_t)arg, 0 };
    buf[5] = crc7(buf, 5);
    if (!scsd_wait_cmd_idle(WAIT_IDLE_TIMEOUT))
        return false;
    scsd_send_command(buf, sizeof(buf));
    return true;
}

static bool sendCommand(uint8_t cmd, uint32_t arg, uint8_t* resp, unsigned respSize)
{
    bool ok = sendRaw(cmd, arg) && scsd_receive_response(resp, respSize, WAIT_RESP_TIMEOUT);
    scsd_empty_clocks(32);
    return ok;
}

static bool sendReset(void)
{
    uint8_t buf[6] = { 0x40 | SD_CMD0, 0, 0, 0, 0, 0 };
    buf[5] = crc7(buf, 5);
    if (!scsd_wait_cmd_idle(WAIT_IDLE_TIMEOUT))
        return false;
    scsd_send_command(buf, sizeof(buf));
    scsd_empty_clocks(4096);
    return true;
}

static unsigned startCard(scsd_info_t* info)
{
    uint8_t resp[SD_MAX_RESP_BUF];

    scsd_empty_clocks(4096);
    if (!sendReset())
        return SCSD_ERR_NO_STARTUP;

    bool cmd8ok = false;
    if (sendCommand(SD_CMD8, 0x1AA, resp, SD_MAX_RESP))
        cmd8ok = resp[0] == SD_CMD8 && resp[4] == 0xAA && resp[3];

    uint32_t ocrReq = OCR_V30 | (cmd8ok ? OCR_CCS : 0);
    bool ready = false;
    for (unsigned i = 0; i < WAIT_READY_COUNT && !ready; i++)
    {
        if (!sendCommand(SD_CMD55, 0, NULL, SD_MAX_RESP))
            return SCSD_ERR_BAD_IDENT;
        if (!sendCommand(SD_ACMD41, ocrReq, resp, SD_MAX_RESP))
            return SCSD_ERR_BAD_IDENT;
        uint32_t ocr = ((uint32_t)resp[1] << 24) | (resp[2] << 16) | (resp[3] << 8) | resp[4];
        if (ocr & OCR_NBUSY)
        {
            sIsSdhc = cmd8ok && (ocr & OCR_CCS);
            ready = true;
        }
    }
    if (!ready)
        return SCSD_ERR_BAD_IDENT;

    if (!sendCommand(SD_CMD2, 0, resp, SD_MAX_RESP_BUF))
        return SCSD_ERR_BAD_INIT;
    if (info)
    {
        memcpy(info->product, &resp[4], 5); // CID: cmd, MID, OID[2], PNM[5]
        info->product[5] = 0;
    }

    sRca = 0;
    for (unsigned i = 0; i < 64; i++)
    {
        if (!sendCommand(SD_CMD3, 0, resp, SD_MAX_RESP))
            return SCSD_ERR_BAD_INIT;
        uint32_t r = ((uint32_t)resp[1] << 24) | (resp[2] << 16) | (resp[3] << 8) | resp[4];
        if (((r >> 9) & 0xF) != 0x3)
        {
            sRca = (resp[1] << 8) | resp[2];
            break;
        }
    }
    if (!sRca)
        return SCSD_ERR_BAD_INIT;

    if (!sendCommand(SD_CMD9, (uint32_t)sRca << 16, resp, SD_MAX_RESP_BUF))
        return SCSD_ERR_BAD_CAP;
    if (info)
    {
        unsigned csdVer = resp[1] >> 6;
        if (csdVer == 0)
        {
            unsigned cSize = ((resp[8] << 10) | (resp[9] << 2) | (resp[10] >> 6)) & 0xFFF;
            unsigned mult = ((resp[11] << 1) | (resp[12] >> 7)) & 0x7;
            unsigned readBl = resp[6] & 0xF;
            info->blockCount = (((cSize + 1) * (4u << mult)) << readBl) >> 9;
        }
        else
        {
            unsigned cSize = ((resp[8] << 16) | (resp[9] << 8) | resp[10]) & 0x3FFFFF;
            info->blockCount = (cSize + 1) << 10;
        }
        info->sdhc = sIsSdhc;
    }

    if (!sendCommand(SD_CMD7, (uint32_t)sRca << 16, NULL, SD_MAX_RESP))
        return SCSD_ERR_BAD_MODEXCH;
    if (!sendCommand(SD_CMD55, (uint32_t)sRca << 16, NULL, SD_MAX_RESP))
        return SCSD_ERR_BAD_BUSSEL;
    if (!sendCommand(SD_ACMD6, 0x2, NULL, SD_MAX_RESP)) // 4 bit bus
        return SCSD_ERR_BAD_BUSSEL;
    if (!sendCommand(SD_CMD16, 512, NULL, SD_MAX_RESP))
        return SCSD_ERR_BAD_BUSSEL;
    return SCSD_OK;
}

unsigned scsd_init(scsd_info_t* info)
{
    if (info)
        memset(info, 0, sizeof(*info));
    sReady = false;
    scsd_setMode(0x2); // flash mapped, SD interface on, not writable
    unsigned result = startCard(info);
    sReady = result == SCSD_OK;
    return result;
}

unsigned scsd_readBlocks(void* buffer, uint32_t block, unsigned count)
{
    if (!sReady)
        return SCSD_ERR_BADREAD;
    unsigned result = SCSD_OK;
    if (!sendRaw(SD_CMD18, sIsSdhc ? block : block * 512))
        result = SCSD_ERR_BADREAD;
    else if (scsd_read_sectors((uint8_t*)buffer, count, WAIT_DATA_TIMEOUT))
        result = SCSD_ERR_BADREAD;
    if (!sendCommand(SD_CMD12, 0, NULL, SD_MAX_RESP))
        result = SCSD_ERR_BADREAD;
    if (!scsd_wait_dat0_idle(WAIT_EREADY_TIMEOUT))
        result = SCSD_ERR_BADREAD;
    return result;
}

// CRC16 of each of the 4 DAT lines, interleaved 16 bits per line in 64 bits, as
// the bytes go out (high nibble first): CRC16-CCITT taps at 12, 5 and 0 bit
// times are 48, 20 and 0 here.
static void crc16Nibbles(const uint8_t* buffer, uint8_t* crc8)
{
    uint64_t crc = 0;
    for (unsigned i = 0; i < 512; i++)
    {
        uint64_t feedback = (crc >> 56) ^ buffer[i];
        crc <<= 8;
        crc ^= feedback ^ (feedback << 20) ^ (feedback << 48);
    }
    for (int i = 0; i < 8; i++)
        crc8[i] = (uint8_t)(crc >> ((7 - i) * 8));
}

unsigned scsd_writeBlocks(const void* buffer, uint32_t block, unsigned count)
{
    if (!sReady || count == 0)
        return SCSD_ERR_BADWRITE;
    const uint8_t* data = (const uint8_t*)buffer;
    uint8_t resp[6];
    for (unsigned attempt = 0; attempt < 3; attempt++)
    {
        if (!sendRaw(SD_CMD25, sIsSdhc ? block : block * 512)
            || !scsd_receive_response(NULL, 6, WAIT_RESP_TIMEOUT))
        {
            scsd_empty_clocks(32);
            return SCSD_ERR_BADWRITE;
        }
        bool ok = true;
        for (unsigned i = 0; i < count && ok; i++)
        {
            uint8_t crc8[8];
            crc16Nibbles(data + i * 512, crc8);
            ok = scsd_write_block(data + i * 512, crc8) == 0x5;
            // busy (DAT0 low) while the card writes the block
            if (!scsd_wait_dat0_idle(WAIT_DATA_TIMEOUT))
                ok = false;
        }
        if (!sendCommand(SD_CMD12, 0, NULL, SD_MAX_RESP))
            return SCSD_ERR_BADWRITE;
        scsd_wait_dat0_idle(WAIT_EREADY_TIMEOUT);
        if (ok)
        {
            uint16_t status = 0xFFFF;
            if (!sendCommand(SD_CMD13, (uint32_t)sRca << 16, resp, sizeof(resp)))
                return SCSD_ERR_BADWRITE;
            status = (resp[1] << 8) | resp[2];
            if (status == 0)
                return SCSD_OK;
        }
    }
    return SCSD_ERR_BADWRITE;
}

bool scsd_isReady(void)
{
    return sReady;
}

void scsd_release(void)
{
    sReady = false;
    scsd_setMode(0x0);
}
