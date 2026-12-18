#include "common.h"
#include <string.h>
#include "core/mini-printf.h"
#include "FileOps.h"
#include "FileJob.h"
#include "GbaVolume.h"
#include "FileAction.h"

FileClipboard gFileClipboard;

namespace
{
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
    bool report(FileJob& job, FileResult result, int failed, int skipped, const char* doneText)
    {
        if (result == FileResult::Cancelled)
        {
            job.Alert("已中止", "已完成的部分将保留。", AlertKind::Warning);
            return false;
        }
        if (failed > 0 || result != FileResult::Ok)
        {
            char detail[96];
            mini_snprintf(detail, sizeof(detail), "%s（%d 项）", FileJob::ResultText(result), failed);
            job.Alert("未能全部完成", detail, AlertKind::Error);
            return false;
        }
        if (skipped > 0)
        {
            char detail[64];
            mini_snprintf(detail, sizeof(detail), "%d 项已存在，已跳过", skipped);
            job.Alert(doneText, detail, AlertKind::Done);
        }
        return true;
    }

    void doPaste(FileJob& job, const FileActionRequest& request)
    {
        job.SetOperation(request.cut ? "正在移动" : "正在复制", true);
        int items = (int)request.items.size();
        FileResult last = FileResult::Ok;
        int failed = 0;
        for (int i = 0; i < items; i++)
        {
            FileResult result = request.cut
                ? fileOps_move(request.items[i].c_str(), request.targetDir.c_str(), job, i, items)
                : fileOps_copy(request.items[i].c_str(), request.targetDir.c_str(), job, i, items);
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
        report(job, last == FileResult::Cancelled ? last : (failed ? last : FileResult::Ok), failed, job.Skipped(),
            request.cut ? "已移动" : "已复制");
        // a move leaves nothing to paste again
        if (request.cut && failed == 0)
            gFileClipboard.items.clear();
    }

    void doDelete(FileJob& job, const FileActionRequest& request)
    {
        int items = (int)request.items.size();
        char title[96];
        if (items == 1)
            mini_snprintf(title, sizeof(title), "%s\n删除后无法恢复，文件夹将连同其中的内容一并删除。", path_name(request.items[0].c_str()));
        else
            mini_snprintf(title, sizeof(title), "%d 项\n删除后无法恢复，文件夹将连同其中的内容一并删除。", items);
        if (!job.Confirm("确定永久删除？", title, "删除", "取消", true))
            return;
        job.SetOperation("正在删除", true);
        FileResult last = FileResult::Ok;
        int failed = 0;
        for (int i = 0; i < items; i++)
        {
            FileResult result = fileOps_delete(request.items[i].c_str(), job, i, items);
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
        report(job, last == FileResult::Cancelled ? last : (failed ? last : FileResult::Ok), failed, 0, "已删除");
    }

    void doRename(FileJob& job, const FileActionRequest& request)
    {
        if (request.items.empty())
            return;
        const char* path = request.items[0].c_str();
        char name[200];
        mini_snprintf(name, sizeof(name), "%s", path_name(path));
        if (!job.EditText("重命名", name, sizeof(name)))
            return;
        FileResult result = fileOps_rename(path, name);
        if (result == FileResult::Exists)
            job.Alert("该名称已存在", name, AlertKind::Warning);
        else if (result != FileResult::Ok)
            job.Alert("重命名失败", FileJob::ResultText(result), AlertKind::Error);
    }

    void doNewFolder(FileJob& job, const FileActionRequest& request)
    {
        char name[200] = "";
        if (!job.EditText("新建文件夹", name, sizeof(name)))
            return;
        FileResult result = fileOps_makeDir(request.targetDir.c_str(), name);
        if (result == FileResult::Exists)
            job.Alert("该名称已存在", name, AlertKind::Warning);
        else if (result != FileResult::Ok)
            job.Alert("新建文件夹失败", FileJob::ResultText(result), AlertKind::Error);
    }

    void doInfo(FileJob& job, const FileActionRequest& request)
    {
        if (request.items.empty())
            return;
        const char* path = request.items[0].c_str();
        FileStat stat;
        if (!fileOps_stat(path, stat))
        {
            job.Alert("未找到", path_name(path), AlertKind::Warning);
            return;
        }
        char size[32];
        char detail[200];
        if (stat.isDir)
        {
            FolderTotals totals;
            job.SetOperation("正在统计", true);
            bool whole = fileOps_measure(path, totals, &job);
            gbaFormatSize(size, sizeof(size), totals.bytes > 0xFFFFFFFFull ? 0xFFFFFFFFu : (u32)totals.bytes);
            mini_snprintf(detail, sizeof(detail), "%s%d 个文件，%d 个文件夹\n共 %s\n%04d-%02d-%02d %02d:%02d",
                whole ? "" : "至少 ", (int)totals.files, (int)totals.folders, size,
                stat.year, stat.month, stat.day, stat.hour, stat.minute);
        }
        else
        {
            gbaFormatSize(size, sizeof(size), stat.size > 0xFFFFFFFFull ? 0xFFFFFFFFu : (u32)stat.size);
            mini_snprintf(detail, sizeof(detail), "%s\n%04d-%02d-%02d %02d:%02d%s%s", size, stat.year, stat.month,
                stat.day, stat.hour, stat.minute, stat.readOnly ? "\n只读" : "", stat.hidden ? "\n隐藏" : "");
        }
        job.Alert(path_name(path), detail, AlertKind::Info);
    }
}

void fileActions_run(FileJob& job, const FileActionRequest& request)
{
    // the folder shown is read again when the job is over, whatever came of it
    job.RefreshFolder();
    const bool gba = needsGba(request);
    const bool wasMounted = GbaVolume::IsMounted();
    bool mounted = true;
    if (gba && !wasMounted)
    {
        job.Busy("正在读取 GBA 卡的 SD 卡");
        int error = 0;
        mounted = GbaVolume::Mount(error);
        if (!mounted)
            job.Alert("无法使用 GBA 卡的 SD 卡", GbaVolume::ErrorText(error, true), AlertKind::Warning);
    }
    if (mounted)
    {
        switch (request.action)
        {
            case FileAction::Paste: doPaste(job, request); break;
            case FileAction::Rename: doRename(job, request); break;
            case FileAction::NewFolder: doNewFolder(job, request); break;
            case FileAction::Delete: doDelete(job, request); break;
            case FileAction::Info: doInfo(job, request); break;
            default: break;
        }
    }
    // the card the page was not showing goes back to the firmware
    if (gba && !wasMounted)
        GbaVolume::Unmount();
}
