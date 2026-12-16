#include "common.h"
#include <string.h>
#include <stdlib.h>
#include <malloc.h>
#include "GbaCart.h"
#include "scsd/scsd.h"
#include "GbaNor.h"

// The layout is the firmware's (longge-supercard, src/flash_mgr.h): the table is a log in the
// 2 MiB after the first 2 MiB of the flash; each entry is a header, a game count and that many
// game records, and the newest valid one is the table.
#define NOR_META_OFFSET     0x00200000u
#define NOR_META_SIZE       0x00200000u
#define NOR_ENTRY_MAGIC     0x6A7E60D1u
#define NOR_BLOCK_COUNT     32
#define NOR_MAX_GAMES       32
#define NOR_HEADER_SIZE     (12 + 4 * NOR_BLOCK_COUNT)      // magic, crc, count, write cycles
#define NOR_RECORD_SIZE     276                             // gamecode.. blkmap[8], name[256]
#define NOR_RECORD_BLOCKS   12
#define NOR_RECORD_NAME     20

namespace
{
    /// @brief The cart's flash through the GBA bus, 16 bits at a time, from a byte offset.
    void romRead(u32 offset, void* destination, u32 length)
    {
        const vu16* source = (const vu16*)(0x08000000u + offset);
        u16* target = (u16*)destination;
        for (u32 i = 0; i < length / 2; i++)
            target[i] = source[i];
    }

    u32 word(const u8* bytes)
    {
        return bytes[0] | (bytes[1] << 8) | (bytes[2] << 16) | ((u32)bytes[3] << 24);
    }
}

int GbaNor::Load(std::vector<GbaNorGame>& games)
{
    games.clear();
    GbaCart::ClaimSlot();
    GbaCartInfo cart = GbaCart::Detect();
    if (!cart.present || !cart.superFw)
        return -1;
    // the plain flash mapping, with the SD interface off: it is what shows the table
    scsd_release();

    alignas(4) u8 header[NOR_HEADER_SIZE];
    u32 latest = 0xFFFFFFFFu;
    u32 latestCount = 0;
    u32 latestCrc = 0;
    for (u32 offset = 0; offset + NOR_HEADER_SIZE <= NOR_META_SIZE; )
    {
        romRead(NOR_META_OFFSET + offset, header, NOR_HEADER_SIZE);
        u32 count = word(header + 8);
        if (word(header) != NOR_ENTRY_MAGIC || count > NOR_MAX_GAMES)
            break;
        latest = offset;
        latestCount = count;
        latestCrc = word(header + 4);
        offset += NOR_HEADER_SIZE + NOR_RECORD_SIZE * count;
    }
    if (latest == 0xFFFFFFFFu)
        return -2;
    if (latestCount == 0)
        return 0;

    u32 bytes = NOR_RECORD_SIZE * latestCount;
    u8* records = (u8*)memalign(4, bytes);
    if (!records)
        return -3;
    romRead(NOR_META_OFFSET + latest + NOR_HEADER_SIZE, records, bytes);
    // the firmware's check: the words of the records xor-ed, with the count
    u32 crc = latestCount;
    for (u32 i = 0; i < bytes; i += 4)
        crc ^= word(records + i);
    if (crc != latestCrc)
    {
        free(records);
        return -3;
    }
    for (u32 i = 0; i < latestCount; i++)
    {
        const u8* record = records + NOR_RECORD_SIZE * i;
        GbaNorGame game;
        game.gameCode = word(record);
        game.version = record[4];
        game.blocks = record[5];
        memcpy(game.name, record + NOR_RECORD_NAME, sizeof(game.name));
        game.name[sizeof(game.name) - 1] = 0;
        if (game.name[0])
            games.push_back(game);
    }
    free(records);
    return 0;
}
