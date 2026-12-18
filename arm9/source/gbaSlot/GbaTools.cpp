#include "common.h"
#include <string.h>
#include <nds/arm9/cache.h>
#include "core/Environment.h"
#include "core/mini-printf.h"
#include "fat/ff.h"
#include "fileOps/GbaVolume.h"
#include "sharedMemory.h"
#include "GbaCart.h"
#include "GbaFirmware.h"
#include "GbaSaves.h"
#include "gbaSlotIpc.h"
#include "GbaTools.h"

extern u8 gDldiStub[];

namespace
{
    // what the ARM7 saw in USB mode (common/usbDiag.h); the ARM7 writes it
    usb_diag_t sUsbDiag;

    /// @brief Whether the DS card is a DSpico, going by its DLDI driver's name: only a DSpico
    ///        answers the USB card commands.
    bool isDsPico()
    {
        const char* name = (const char*)gDldiStub + 0x10;
        for (int i = 0; i < 44 && name[i]; i++)
        {
            if ((name[i] | 0x20) == 'p' && (name[i + 1] | 0x20) == 'i'
                && (name[i + 2] | 0x20) == 'c' && (name[i + 3] | 0x20) == 'o')
                return true;
        }
        return false;
    }

    void formatVersion(char* dst, int size, const GbaFwHeader& h)
    {
        if (!h.superFw)
            mini_snprintf(dst, size, "%s", "没有 SuperFW");
        else if (h.longgeVersion)
            mini_snprintf(dst, size, "Longge SC v0.%02u", h.longgeVersion);
        else
            mini_snprintf(dst, size, "SuperFW %s", h.variant);
    }

    /// @brief Looks at the cart and lets go of the SD card: the flash and the SD card share the bus.
    bool flashReady(FileJob& job)
    {
        GbaCartInfo cart = GbaCart::Detect();
        if (Environment::IsDsiMode() || !cart.present)
        {
            job.Alert("没有 GBA 卡", "GBA 槽要插 Supercard", AlertKind::Warning);
            return false;
        }
        GbaVolume::Unmount();
        return true;
    }

    int findFirmwareFiles(char (*paths)[FILE_PATH_MAX], int max)
    {
        static FILINFO info;
        static const char* const kDirs[3] = { "fat:/", GBA_FW_DS_DIR, "gba:/" };
        int count = 0;
        int error = 0;
        bool gba = GbaVolume::Mount(error);
        for (int d = 0; d < 3 && count < max; d++)
        {
            if (d == 2 && !gba)
                break;
            DIR dir;
            if (f_opendir(&dir, kDirs[d]) != FR_OK)
                continue;
            while (count < max && f_readdir(&dir, &info) == FR_OK && info.fname[0])
            {
                if (info.fattrib & AM_DIR)
                    continue;
                int len = strlen(info.fname);
                if (len < 4 || strcasecmp(info.fname + len - 3, ".fw") != 0)
                    continue;
                if (info.fsize < 512 || info.fsize > GBA_FW_MAX_SIZE)
                    continue;
                const char* sep = kDirs[d][strlen(kDirs[d]) - 1] == '/' ? "" : "/";
                mini_snprintf(paths[count++], FILE_PATH_MAX, "%s%s%s", kDirs[d], sep, info.fname);
            }
            f_closedir(&dir);
        }
        return count;
    }

    // Opens a .fw and checks it: NULL with the reason in error when it won't do. A file on the DS card
    // is read as it is needed (the whole 2 MiB image often won't fit the DS's memory); one on the GBA
    // card, which is unmounted before the write, has to be held in RAM.
    GbaFwSource* loadFirmware(const char* path, u32& size, const char*& error)
    {
        FILINFO info;
        if (f_stat(path, &info) != FR_OK)
        {
            error = "打不开文件";
            return nullptr;
        }
        size = info.fsize;
        if (size < 512 || size > GBA_FW_MAX_SIZE)
        {
            error = "文件大小不对，不像固件";
            return nullptr;
        }
        GbaFwSource* image = strncmp(path, "gba:", 4) == 0 ? gbaFw_readFile(path) : gbaFw_openFile(path);
        if (!image)
        {
            error = strncmp(path, "gba:", 4) == 0 ? "内存不够放下它：请复制到 DS 卡上再选" : "读文件出错";
            return nullptr;
        }
        u8 header[512], mainHeader[512];
        bool readOk = image->Read(0, header, 512);
        bool haveMain = size > GBA_FW_RESCUE_OFFSET + 512 && image->Read(GBA_FW_RESCUE_OFFSET, mainHeader, 512);
        if (!readOk)
        {
            delete image;
            error = "读文件出错";
            return nullptr;
        }
        GbaFwHeader boot = gbaFw_parseHeader(header);
        error = nullptr;
        if (!boot.superFw || boot.size != size)
            error = "不是 SuperFW 固件";
        else if (strcmp(boot.variant, "Chis") != 0)
            error = "不是 SuperChis 版的固件";
        else if (!gbaFw_checksumOkSource(*image, 0, size))
            error = "文件损坏（校验不对）";
        else if (!boot.rescueVersion || !haveMain)
            error = "没有救砖程序（要 Longge SC v0.59 以后的版本）";
        else
        {
            GbaFwHeader main = gbaFw_parseHeader(mainHeader);
            if (!main.superFw || !main.longgeVersion || main.size < 512
                || GBA_FW_RESCUE_OFFSET + main.size > size
                || !gbaFw_checksumOkSource(*image, GBA_FW_RESCUE_OFFSET, main.size))
                error = "里面的主固件损坏";
        }
        if (error)
        {
            delete image;
            return nullptr;
        }
        return image;
    }

    /// @brief Asks which .fw to use of those found; -1 when none is picked.
    int pickFirmware(FileJob& job, char (*paths)[FILE_PATH_MAX], int count)
    {
        static char labels[7][80];
        const char* pointers[7];
        for (int i = 0; i < count; i++)
        {
            mini_snprintf(labels[i], sizeof(labels[i]), "%s %s",
                strncmp(paths[i], "gba:", 4) == 0 ? "GBA 卡：" : "DS 卡：", path_name(paths[i]));
            pointers[i] = labels[i];
        }
        return job.Choose("用哪个固件？", "", pointers, count);
    }

    void check(FileJob& job)
    {
        if (!flashReady(job))
            return;
        job.Busy("正在读闪存");
        GbaFlashInfo flash = gbaFlash_identify();
        job.SetOperation("正在校验固件", false);
        GbaFwFlashCheck result = gbaFw_checkFlash(&job);

        char line1[96], line2[160], version[48];
        if (flash.ok)
            mini_snprintf(line1, sizeof(line1), "闪存 %08lx，%lu MiB，扇区 %lu KiB",
                flash.deviceId, flash.size >> 20, flash.blockSize >> 10);
        else
            mini_snprintf(line1, sizeof(line1), "%s", "闪存没有应答（读不到 CFI）");
        formatVersion(version, sizeof(version), result.main);
        const char* sum = !result.mainChecked ? "没校验" : result.mainOk ? "校验通过" : "校验失败！";
        if (result.boot.rescueVersion)
            mini_snprintf(line2, sizeof(line2), "%s，%s\n救砖程序 %u", version, sum, result.boot.rescueVersion);
        else
            mini_snprintf(line2, sizeof(line2), "%s，%s\n没有救砖程序", version, sum);
        char detail[260];
        mini_snprintf(detail, sizeof(detail), "%s\n%s", line1, line2);
        bool good = flash.ok && result.mainOk && result.boot.rescueVersion;
        job.Alert("GBA 卡里的固件", detail, good ? AlertKind::Done : AlertKind::Warning);
    }

    void backup(FileJob& job)
    {
        if (!flashReady(job))
            return;
        char path[FILE_PATH_MAX];
        job.SetOperation("正在备份闪存", true);
        FileResult result = gbaFlash_backup(GBA_FW_MAX_SIZE, path, sizeof(path), &job);
        if (result == FileResult::Ok)
            job.Alert("闪存已备份", path, AlertKind::Done);
        else if (result != FileResult::Cancelled)
            job.Alert("备份失败", FileJob::ResultText(result), AlertKind::Error);
    }

    void update(FileJob& job)
    {
        if (Environment::IsDsiMode())
            return;
        static char paths[7][FILE_PATH_MAX];
        job.Busy("正在找 .fw 文件");
        int count = findFirmwareFiles(paths, 7);
        if (!count)
        {
            GbaVolume::Unmount();
            job.Alert("没找到 .fw 文件", "放到 DS 卡的根目录或 /_pico/longge，或者 GBA 卡 SD 卡的根目录", AlertKind::Warning);
            return;
        }
        int choice = pickFirmware(job, paths, count);
        if (choice < 0)
        {
            GbaVolume::Unmount();
            return;
        }

        job.Busy("正在读文件", path_name(paths[choice]));
        u32 size = 0;
        const char* error = nullptr;
        GbaFwSource* image = loadFirmware(paths[choice], size, error);
        GbaVolume::Unmount();
        if (!image)
        {
            job.Alert("这个文件不能用", error, AlertKind::Error);
            return;
        }
        u8 newMainHeader[512];
        image->Read(GBA_FW_RESCUE_OFFSET, newMainHeader, 512);
        GbaFwHeader newMain = gbaFw_parseHeader(newMainHeader);

        // the card: a rescue loader that stays, and sectors that fit
        if (!flashReady(job))
        {
            delete image;
            return;
        }
        job.Busy("正在读闪存");
        GbaFlashInfo flash = gbaFlash_identify();
        job.SetOperation("正在校验固件", false);
        GbaFwFlashCheck result = gbaFw_checkFlash(&job);
        const char* refuse = nullptr;
        if (!flash.ok || flash.regions != 1 || !flash.blockSize || (GBA_FW_RESCUE_OFFSET % flash.blockSize) != 0
            || flash.size < GBA_FW_RESCUE_OFFSET + newMain.size)
            refuse = "这块闪存的规格我没把握写";
        else if (!result.boot.superFw || !result.boot.rescueVersion)
            refuse = "卡里还没有救砖程序：先在卡上自己升级一次（v0.59 以后）";
        if (refuse)
        {
            delete image;
            job.Alert("不升级", refuse, AlertKind::Warning);
            return;
        }

        char now[48], next[48], detail[200];
        formatVersion(now, sizeof(now), result.main);
        formatVersion(next, sizeof(next), newMain);
        mini_snprintf(detail, sizeof(detail), "从 %s\n升级到 %s\n救砖程序 %u 不动，先备份闪存",
            now, next, result.boot.rescueVersion);
        if (!job.Confirm("升级固件？", detail, "升级", "取消")
            || !job.Confirm("真的升级？中途别断电", path_name(paths[choice]), "确定升级", "取消", true))
        {
            delete image;
            return;
        }

        char backupPath[FILE_PATH_MAX];
        job.SetOperation("正在备份闪存", false);
        FileResult copied = gbaFlash_backup(GBA_FW_MAX_SIZE, backupPath, sizeof(backupPath), &job);
        if (copied != FileResult::Ok)
        {
            delete image;
            job.Alert("闪存备份失败，不升级", FileJob::ResultText(copied), AlertKind::Error);
            return;
        }

        static const char* const kSteps[3] = { "擦除", "写入", "校验" };
        job.SetOperation("正在升级固件", false);
        GbaFwUpdateResult written = gbaFw_writeMain(*image, newMain.size, flash, &job, kSteps);
        delete image;
        if (written == GbaFwUpdateResult::Ok)
        {
            job.Alert("固件升级好了", next, AlertKind::Done);
            return;
        }
        const char* what = written == GbaFwUpdateResult::EraseError ? "擦除失败"
            : written == GbaFwUpdateResult::WriteError ? "写入失败" : "校验不对";
        mini_snprintf(detail, sizeof(detail),
            "%s。救砖程序没动：把 longge-rescue.fw 放到 GBA 卡 SD 根目录，按住 L 开机。", what);
        job.Alert("升级失败", detail, AlertKind::Error);
    }

    void rescue(FileJob& job)
    {
        if (Environment::IsDsiMode())
            return;
        // no power cut in the middle: a low battery may stop the console mid-write
        if (gbaIpc_getBatteryLow() == 1)
        {
            job.Alert("电量低", "先给主机充电：写到一半断电，卡还是坏的", AlertKind::Warning);
            return;
        }

        // the flash chip itself, by its own ID and CFI: no header needed
        GbaVolume::Unmount();
        job.Busy("正在识别闪存");
        GbaFlashInfo flash = gbaFlash_identify();
        if (!flash.ok || flash.regions != 1 || !flash.blockSize || flash.size < GBA_FW_MAX_SIZE
            || (GBA_FW_MAX_SIZE % flash.blockSize) != 0)
        {
            job.Alert("认不到闪存芯片",
                "卡没有应答：擦擦金手指、拔掉 SD 卡再试。还不行就是硬件问题，写不了。", AlertKind::Error);
            return;
        }

        static char paths[7][FILE_PATH_MAX];
        job.Busy("正在找 .fw 文件");
        int count = findFirmwareFiles(paths, 7);
        if (!count)
        {
            GbaVolume::Unmount();
            job.Alert("没找到 .fw 文件", "放到 DS 卡的根目录或 /_pico/longge", AlertKind::Warning);
            return;
        }
        int choice = pickFirmware(job, paths, count);
        if (choice < 0)
        {
            GbaVolume::Unmount();
            return;
        }

        job.Busy("正在读文件", path_name(paths[choice]));
        u32 size = 0;
        const char* error = nullptr;
        GbaFwSource* image = loadFirmware(paths[choice], size, error);
        GbaVolume::Unmount();
        if (!image)
        {
            job.Alert("这个文件不能用", error, AlertKind::Error);
            return;
        }

        char detail[160];
        mini_snprintf(detail, sizeof(detail), "闪存 %08lx，%lu MiB：重写开头 %lu KiB",
            (unsigned long)flash.deviceId, (unsigned long)(flash.size >> 20), (unsigned long)((size + 1023) >> 10));
        if (!job.Confirm("强制写入完整固件？", detail, "写入", "取消")
            || !job.Confirm("真的写？中途别关机、别拔卡", path_name(paths[choice]), "确定写入", "取消", true))
        {
            delete image;
            return;
        }

        static const char* const kSteps[3] = { "擦除", "写入", "校验" };
        job.SetOperation("正在写入固件", false);
        GbaFwUpdateResult written = gbaFw_writeFull(*image, size, flash, &job, kSteps);
        delete image;
        if (written == GbaFwUpdateResult::Ok)
        {
            job.Alert("固件写好了", "插到 GBA 上开机试试", AlertKind::Done);
            return;
        }
        const char* what = written == GbaFwUpdateResult::EraseError ? "擦除失败"
            : written == GbaFwUpdateResult::WriteError ? "写入失败" : "校验不对";
        job.Alert("没写好", what, AlertKind::Error);
    }

    void usb(FileJob& job)
    {
        if (!isDsPico())
        {
            job.Alert("不能连电脑", "只有 DSpico 才能当 U 盘用", AlertKind::Warning);
            return;
        }
        GbaVolume::Unmount();
        // the last time the SD card is touched from here: the PC owns it now
        GbaCart::ReleaseSlot();
        SHARED_USB_STATE = 0;
        gbaIpc_startUsb(&sUsbDiag);
        job.ShowUsb("USB 连电脑"); // returns when B asks for the console to be switched off
        gbaIpc_powerOff();
    }
}

namespace GbaTools
{
    void Run(FileJob& job, Tool tool)
    {
        gbaIpc_init();
        switch (tool)
        {
            case Tool::Check: check(job); break;
            case Tool::Backup: backup(job); break;
            case Tool::Update: update(job); break;
            case Tool::Rescue: rescue(job); break;
            case Tool::Usb: usb(job); break;
        }
    }

    void Prepare(FileJob& job, const char* game, bool saveBackup)
    {
        if (Environment::IsDsiMode())
        {
            job.Alert("不能切到 GBA 模式", "DSi 模式下不行", AlertKind::Warning);
            return;
        }
        job.Busy("正在看 GBA 卡");
        GbaVolume::Unmount();
        GbaCartInfo cart = GbaCart::Detect();
        if (!cart.present)
        {
            job.Alert("没有 GBA 卡带", "插好卡带再试", AlertKind::Warning);
            return;
        }
        if (!strncmp(game, "nor:", 4) && cart.longgeVersion < LONGGE_NOR_LAUNCH_VERSION)
        {
            job.Alert("固件版本太旧", "从这里启动 NOR 游戏需要 Longge SC v0.67", AlertKind::Warning);
            return;
        }
        if (!strncmp(game, "gba:", 4) && cart.longgeVersion < LONGGE_LAUNCH_VERSION)
        {
            job.Alert("固件版本太旧", "从这里直接打开文件需要 Longge SC v0.65", AlertKind::Warning);
            return;
        }

        // the picked game's save to the DS card first, while the SD card is still ours
        bool isGame = false;
        if (!strncmp(game, "gba:", 4))
        {
            const char* ext = strrchr(game, '.');
            isGame = ext && (!strcasecmp(ext, ".gba") || !strcasecmp(ext, ".gb") || !strcasecmp(ext, ".gbc"));
        }
        if (cart.superFw && isGame && saveBackup)
        {
            job.Busy("正在备份存档", path_name(game));
            int error = 0;
            bool ok = GbaVolume::Mount(error);
            GbaSaveBackupResult result = {};
            if (ok)
                result = gbaSaves_backup(game);
            if (!ok || result.error)
            {
                GbaVolume::Unmount();
                if (!job.Confirm("存档备份出错", "还要照样启动吗？", "照样启动", "取消"))
                    return;
            }
        }
        // the SD card goes back to the firmware: the card ends in flash mode
        GbaVolume::Unmount();
        job.StartGba();
    }

    void ReadUsb(UsbStatus& status)
    {
        u16 state = SHARED_USB_STATE;
        const bool started = (state & USB_STATE_STARTED) != 0;
        status.mounted = (state & USB_STATE_MOUNTED) != 0;
        const bool monitor = (state & USB_STATE_MONITOR) != 0;
        status.lineCount = 0;
        auto add = [&status](const char* text)
        {
            mini_snprintf(status.lines[status.lineCount++], sizeof(status.lines[0]), "%s", text);
        };
        add(!started ? "正在打开" : status.mounted ? "电脑已连上" : "插上 USB 线");
        add(!started ? "" : status.mounted ? "DS 卡现在是 U 盘，拔线前先弹出" : "用 A 转 C 的线，C 转 C 不行");
        char line[96];
        if (monitor)
        {
            mini_snprintf(line, sizeof(line), "调试通道已打开，%d 条命令", (int)(state >> 8));
            add(line);
        }
        else
            add("调试通道：没有打开");
        // what the DSpico said, as counts: one photo of this shows where it stops
        DC_InvalidateRange(&sUsbDiag, sizeof(sUsbDiag));
        usb_diag_t d = sUsbDiag;
        mini_snprintf(line, sizeof(line), "irq %u poll %u ev %u cmd %u",
            (unsigned)d.irqs, (unsigned)d.polls, (unsigned)d.events, (unsigned)d.commands);
        add(line);
        mini_snprintf(line, sizeof(line), "last %08X reset %s req %s",
            (unsigned)d.lastEvent, (state & USB_STATE_RESET) ? "有" : "无", (state & USB_STATE_SETUP) ? "有" : "无");
        add(line);
        mini_snprintf(line, sizeof(line), "SD %u MB  chk %u  end %04X%s", (unsigned)(d.sdBlocks >> 11),
            (unsigned)d.sdChecks, (unsigned)d.sdFooter,
            d.sdChecks == 0 ? "" : d.sdFooter == 0xAA55 ? " ok" : " bad");
        add(line);
    }
}
