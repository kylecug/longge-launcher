#include "common.h"
#include <string.h>
#include <libtwl/mem/memVram.h>
#include <libtwl/gfx/gfxStatus.h>
#include <libtwl/sys/sysPower.h>
#include <nds/system.h>
#include "core/mini-printf.h"
#include "core/Environment.h"
#include "themes/DefaultFontRepository.h"
#include "gbaSlot/GbaText.h"
#include "gbaSlot/GbaBrowser.h"
#include "gbaSlot/ui/Ui.h"
#include "gbaSlot/ui/UiDialogs.h"
#include "gbaSlot/ui/UiChinese.inc"
#include "services/process/ProcessManager.h"
#include "backlightIpc.h"
#include "VBlank.h"
#include "App.h"
#include "FileOps.h"
#include "GbaVolume.h"
#include "FileOpsProcess.h"

// Both engines show one 256x192 16 bit bitmap on BG3 (mode 5), as the GBA slot pages do
#define REG_DISPCNT_A       (*(vu32*)0x04000000)
#define REG_DISPCNT_B       (*(vu32*)0x04001000)
#define REG_BG3CNT_A        (*(vu16*)0x0400000E)
#define REG_BG3CNT_B        (*(vu16*)0x0400100E)
#define REG_BLDCNT_A        (*(vu16*)0x04000050)
#define REG_BLDCNT_B        (*(vu16*)0x04001050)
#define REG_MASTER_BRIGHT_A (*(vu16*)0x0400006C)
#define REG_MASTER_BRIGHT_B (*(vu16*)0x0400106C)
#define DISPCNT_BITMAP_BG3  (0x10000 | 5 | (1 << 11))
#define BG3CNT_BMP16_256    ((1 << 14) | (1 << 7) | (1 << 2))

FileActionRequest gFileActionRequest;
FileClipboard gFileClipboard;
FileResume gFileResume;

extern ProcessManager gProcessManager;

namespace
{
    // The DS favourite colours, as the DS menu shows them
    const u8 kFavoriteColors[16][3] =
    {
        { 0x61, 0x82, 0x9A }, { 0xBA, 0x49, 0x00 }, { 0xFB, 0x00, 0x18 }, { 0xFB, 0x8A, 0xFB },
        { 0xFB, 0x92, 0x00 }, { 0xF3, 0xE3, 0x00 }, { 0xAA, 0xFB, 0x00 }, { 0x00, 0xFB, 0x00 },
        { 0x00, 0xA2, 0x38 }, { 0x49, 0xDB, 0x8A }, { 0x30, 0xBA, 0xF3 }, { 0x00, 0x59, 0xF3 },
        { 0x00, 0x00, 0x92 }, { 0x8A, 0x00, 0xD3 }, { 0xD3, 0x00, 0xEB }, { 0xFB, 0x00, 0x92 }
    };

    /// @brief The same plain bitmap screens the GBA slot pages draw on.
    void initVideo()
    {
        REG_POWCNT &= ~POWCNT_DISP_MAIN_TOP_SUB_BOTTOM;
        REG_MASTER_BRIGHT_A = 0x8010;
        REG_MASTER_BRIGHT_B = 0x8010;
        mem_setVramAMapping(MEM_VRAM_AB_MAIN_BG_00000);
        mem_setVramBMapping(MEM_VRAM_AB_MAIN_BG_20000);
        mem_setVramCMapping(MEM_VRAM_C_SUB_BG_00000);
        mem_setVramDMapping(MEM_VRAM_D_LCDC);
        mem_setVramEMapping(MEM_VRAM_E_MAIN_OBJ_00000);
        mem_setVramFMapping(MEM_VRAM_FG_LCDC);
        mem_setVramGMapping(MEM_VRAM_FG_LCDC);
        mem_setVramHMapping(MEM_VRAM_H_LCDC);
        mem_setVramIMapping(MEM_VRAM_I_LCDC);
        REG_BLDCNT_A = 0;
        REG_BLDCNT_B = 0;
        REG_DISPCNT_A = DISPCNT_BITMAP_BG3;
        REG_DISPCNT_B = DISPCNT_BITMAP_BG3;
        REG_BG3CNT_A = BG3CNT_BMP16_256;
        REG_BG3CNT_B = BG3CNT_BMP16_256;
        *(vu16*)0x04000030 = 0x100; *(vu16*)0x04000032 = 0; *(vu16*)0x04000034 = 0; *(vu16*)0x04000036 = 0x100;
        *(vu32*)0x04000038 = 0; *(vu32*)0x0400003C = 0;
        *(vu16*)0x04001030 = 0x100; *(vu16*)0x04001032 = 0; *(vu16*)0x04001034 = 0; *(vu16*)0x04001036 = 0x100;
        *(vu32*)0x04001038 = 0; *(vu32*)0x0400103C = 0;
    }

    /// @brief Progress with the cancel key, and the answers to "it exists already".
    class OpProgress : public IFileProgress
    {
    public:
        const char* operation = "";
        int conflictAll = 0; // 0 ask, 1 overwrite all, 2 skip all
        int skipped = 0;

        bool Progress(const char* name, u32 done, u32 total, int item, int items) override
        {
            ui::Progress(operation, name, done, total, item, items, true);
            return !ui::CancelPressed();
        }

        FileConflict Conflict(const char* targetPath, bool isDir) override
        {
            if (conflictAll == 1)
                return FileConflict::Overwrite;
            if (conflictAll == 2)
            {
                skipped++;
                return FileConflict::Skip;
            }
            ui::SheetItem items[] =
            {
                { ui::T("Overwrite", "覆盖"), UiIcon::Check, true, false },
                { ui::T("Skip", "跳过"), UiIcon::Next, false, false },
                { ui::T("Overwrite all", "全部覆盖"), UiIcon::Check, true, false },
                { ui::T("Skip all", "全部跳过"), UiIcon::Next, false, false },
                { ui::T("Cancel", "取消"), UiIcon::Close, false, false },
            };
            int choice = ui::Choose(path_name(targetPath), items, 5, 1);
            switch (choice)
            {
                case 0: return FileConflict::Overwrite;
                case 2: conflictAll = 1; return FileConflict::Overwrite;
                case 3: conflictAll = 2; skipped++; return FileConflict::Skip;
                case 1: skipped++; return FileConflict::Skip;
                default: return FileConflict::Cancel;
            }
        }
    };

    bool needsGba(const FileActionRequest& request)
    {
        if (!strncmp(request.targetDir.c_str(), "gba:", 4))
            return true;
        for (const auto& item : request.items)
        {
            if (!strncmp(item.c_str(), "gba:", 4))
                return true;
        }
        return false;
    }

    /// @brief Tells how it went; true when everything was done.
    bool report(FileResult result, int failed, int skipped, const char* doneText)
    {
        if (result == FileResult::Cancelled)
        {
            ui::Alert(ui::T("Stopped", "已中止"), ui::T("What was done so far stays.", "已经做完的部分会保留。"),
                ui::AlertKind::Warning);
            return false;
        }
        if (failed > 0 || result != FileResult::Ok)
        {
            char detail[96];
            mini_snprintf(detail, sizeof(detail), "%s (%d)", GbaBrowser::ResultText(result), failed);
            ui::Alert(ui::T("Not everything worked", "没有全部完成"), detail, ui::AlertKind::Error);
            return false;
        }
        if (skipped > 0)
        {
            char detail[64];
            mini_snprintf(detail, sizeof(detail), ui::T("%d skipped, they exist already", "%d 项已存在，已跳过"), skipped);
            ui::Alert(doneText, detail, ui::AlertKind::Done);
            return true;
        }
        return true;
    }

    void doPaste(const FileActionRequest& request)
    {
        OpProgress progress;
        progress.operation = request.cut ? ui::T("Moving", "正在移动") : ui::T("Copying", "正在复制");
        int items = (int)request.items.size();
        FileResult last = FileResult::Ok;
        int failed = 0;
        for (int i = 0; i < items; i++)
        {
            FileResult result = request.cut
                ? fileOps_move(request.items[i].c_str(), request.targetDir.c_str(), progress, i, items)
                : fileOps_copy(request.items[i].c_str(), request.targetDir.c_str(), progress, i, items);
            if (result == FileResult::Cancelled)
            {
                last = result;
                break;
            }
            if (result != FileResult::Ok)
            {
                failed++;
                last = result;
            }
        }
        ui::EndPanel();
        report(last == FileResult::Cancelled ? last : (failed ? last : FileResult::Ok), failed, progress.skipped,
            request.cut ? ui::T("Moved", "已移动") : ui::T("Copied", "已复制"));
        // a move leaves nothing to paste again
        if (request.cut && failed == 0)
            gFileClipboard.items.clear();
    }

    void doDelete(const FileActionRequest& request)
    {
        int items = (int)request.items.size();
        char title[64];
        if (items == 1)
            mini_snprintf(title, sizeof(title), "%s", path_name(request.items[0].c_str()));
        else
            mini_snprintf(title, sizeof(title), ui::T("%d items", "%d 项"), items);
        if (!ui::Confirm(ui::T("Delete for good?", "确定永久删除？"), title, ui::T("Delete", "删除"),
            ui::T("Cancel", "取消"), true))
            return;
        OpProgress progress;
        progress.operation = ui::T("Deleting", "正在删除");
        FileResult last = FileResult::Ok;
        int failed = 0;
        for (int i = 0; i < items; i++)
        {
            FileResult result = fileOps_delete(request.items[i].c_str(), progress, i, items);
            if (result == FileResult::Cancelled)
            {
                last = result;
                break;
            }
            if (result != FileResult::Ok)
            {
                failed++;
                last = result;
            }
        }
        ui::EndPanel();
        report(last == FileResult::Cancelled ? last : (failed ? last : FileResult::Ok), failed, 0,
            ui::T("Deleted", "已删除"));
    }

    void doRename(const FileActionRequest& request)
    {
        if (request.items.empty())
            return;
        const char* path = request.items[0].c_str();
        char name[200];
        mini_snprintf(name, sizeof(name), "%s", path_name(path));
        if (!ui::EditText(ui::T("Rename", "重命名"), name, sizeof(name)) || !name[0])
            return;
        FileResult result = fileOps_rename(path, name);
        if (result == FileResult::Exists)
            ui::Alert(ui::T("That name is taken", "这个名字已经有了"), name, ui::AlertKind::Warning);
        else if (result != FileResult::Ok)
            ui::Alert(ui::T("Could not rename", "改名失败"), GbaBrowser::ResultText(result), ui::AlertKind::Error);
    }

    void doNewFolder(const FileActionRequest& request)
    {
        char name[200] = "";
        if (!ui::EditText(ui::T("New folder", "新建文件夹"), name, sizeof(name)) || !name[0])
            return;
        FileResult result = fileOps_makeDir(request.targetDir.c_str(), name);
        if (result == FileResult::Exists)
            ui::Alert(ui::T("That name is taken", "这个名字已经有了"), name, ui::AlertKind::Warning);
        else if (result != FileResult::Ok)
            ui::Alert(ui::T("Could not make the folder", "新建失败"), GbaBrowser::ResultText(result), ui::AlertKind::Error);
    }

    void doInfo(const FileActionRequest& request)
    {
        if (request.items.empty())
            return;
        const char* path = request.items[0].c_str();
        FileStat stat;
        if (!fileOps_stat(path, stat))
        {
            ui::Alert(ui::T("Not found", "找不到"), path_name(path), ui::AlertKind::Warning);
            return;
        }
        char size[32];
        char detail[160];
        if (stat.isDir)
        {
            FolderTotals totals;
            OpProgress progress;
            progress.operation = ui::T("Counting", "正在统计");
            bool whole = fileOps_measure(path, totals, &progress);
            ui::EndPanel();
            gbaFormatSize(size, sizeof(size), totals.bytes > 0xFFFFFFFFull ? 0xFFFFFFFFu : (u32)totals.bytes);
            mini_snprintf(detail, sizeof(detail), "%s%d %s, %d %s, %s | %04d-%02d-%02d %02d:%02d",
                whole ? "" : "> ", (int)totals.files, ui::T("files", "个文件"), (int)totals.folders,
                ui::T("folders", "个文件夹"), size, stat.year, stat.month, stat.day, stat.hour, stat.minute);
        }
        else
        {
            gbaFormatSize(size, sizeof(size), stat.size > 0xFFFFFFFFull ? 0xFFFFFFFFu : (u32)stat.size);
            mini_snprintf(detail, sizeof(detail), "%s | %04d-%02d-%02d %02d:%02d%s%s", size, stat.year, stat.month,
                stat.day, stat.hour, stat.minute, stat.readOnly ? " | R" : "", stat.hidden ? " | H" : "");
        }
        ui::Alert(path_name(path), detail, ui::AlertKind::Info);
    }
}

void FileOpsProcess::Run()
{
    DefaultFontRepository fontRepository;
    const nft2_header_t* font = fontRepository.GetFont(FontType::Medium10);
    const nft2_header_t* titleFont = fontRepository.GetFont(FontType::Medium11);
    const nft2_header_t* smallFont = fontRepository.GetFont(FontType::Medium7_5);
    bool zh = gbaText_canRender(font, kUiChinese) && gbaText_canRender(titleFont, kUiChinese);

    int theme = PersonalData->theme & 15;
    u8 r = kFavoriteColors[theme][0], g = kFavoriteColors[theme][1], b = kFavoriteColors[theme][2];
    u16 accent = Rgb15(r >> 3, g >> 3, b >> 3);
    if (r + g + b < 300)
        accent = gbaMix(accent, Rgb15(31, 31, 31), 90);

    initVideo();
    ui::Init(font, titleFont, smallFont, accent, zh);
    ui::SetSounds(false);
    ui::FadeTo(16, 8);

    FileActionRequest request = gFileActionRequest;
    gFileActionRequest = FileActionRequest();
    bool gba = needsGba(request);
    bool mounted = true;
    if (gba)
    {
        int error = 0;
        mounted = GbaVolume::Mount(error);
        if (!mounted)
            ui::Alert(ui::T("No GBA card's SD card", "用不了 GBA 卡的 SD 卡"), GbaVolume::ErrorText(error, zh), ui::AlertKind::Warning);
    }
    if (mounted)
    {
        switch (request.action)
        {
            case FileAction::Paste: doPaste(request); break;
            case FileAction::Rename: doRename(request); break;
            case FileAction::NewFolder: doNewFolder(request); break;
            case FileAction::Delete: doDelete(request); break;
            case FileAction::Info: doInfo(request); break;
            default: break;
        }
    }
    if (gba)
        GbaVolume::Unmount();

    // the launcher gets its screens back
    ui::FadeTo(0, 10);
    ui::HideCursor();
    REG_DISPCNT_A = DISPCNT_BITMAP_BG3;
    REG_BLDCNT_A = 0;
    mem_setVramEMapping(MEM_VRAM_E_LCDC);
    if (!Environment::IsDsiMode() && backlight_hasLevels())
    {
        // the launcher's own level comes back with its settings
    }
    gProcessManager.Goto<App>();
    _exit = true;
}
