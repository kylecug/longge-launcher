#include "common.h"
#include <string.h>
#include "core/mini-printf.h"
#include "core/StringUtil.h"
#include "FileJob.h"

void gbaFormatSize(char* dst, int size, u32 bytes)
{
    if (bytes < 1024)
        mini_snprintf(dst, size, "%u B", (unsigned)bytes);
    else if (bytes < 1024 * 1024)
        mini_snprintf(dst, size, "%u.%u K", (unsigned)(bytes >> 10), (unsigned)((bytes & 1023) * 10 >> 10));
    else if (bytes < 1024u * 1024 * 1024)
        mini_snprintf(dst, size, "%u.%u M", (unsigned)(bytes >> 20), (unsigned)(((bytes >> 10) & 1023) * 10 >> 10));
    else
        mini_snprintf(dst, size, "%u.%u G", (unsigned)(bytes >> 30), (unsigned)(((bytes >> 20) & 1023) * 10 >> 10));
}

FileJob::FileJob()
{
    rtos_createEvent(&_answerEvent);
}

FileJob::~FileJob()
{
    // the thread is over when the body is; a job dropped while it waits would wait for ever
    _queue.StopThread();
}

void FileJob::Copy(char* dst, int size, const char* src)
{
    StringUtil::Copy(dst, src ? src : "", size);
}

void FileJob::Start(std::function<void(FileJob&)> body)
{
    _body = std::move(body);
    _active = true;
    _finished = false;
    _refresh = false;
    _launch = false;
    _conflictAll = 0;
    _skipped = 0;
    _dialog.cancelRequested = false;
    Busy("请稍候");
    _queue.StartThread(1, _stack, sizeof(_stack));
    _queue.Enqueue([this] (const vu8& cancelRequested)
    {
        _body(*this);
        _finished = true;
        return TaskResult<void>::Completed();
    });
}

bool FileJob::Update()
{
    if (!_active || !_finished)
        return false;
    _queue.StopThread();
    _active = false;
    return true;
}

void FileJob::SetEditText(const char* text)
{
    Copy(_dialog.edit, sizeof(_dialog.edit), text);
}

void FileJob::Answer(int value)
{
    if (_answered)
        return; // a second press of the same key
    _answer = value;
    _answered = true;
    rtos_signalEvent(&_answerEvent);
}

int FileJob::Publish(JobKind kind)
{
    _answered = false;
    _answer = 0;
    rtos_clearEvent(&_answerEvent);
    _dialog.generation = _dialog.generation + 1;
    _dialog.kind = kind; // last: the window reads the rest once it sees this
    while (!_answered)
        rtos_waitEvent(&_answerEvent, false, true);
    int answer = _answer;
    _dialog.kind = JobKind::None;
    return answer;
}

bool FileJob::Confirm(const char* title, const char* detail, const char* yes, const char* no, bool danger)
{
    Copy(_dialog.title, sizeof(_dialog.title), title);
    Copy(_dialog.text, sizeof(_dialog.text), detail);
    Copy(_dialog.yes, sizeof(_dialog.yes), yes);
    Copy(_dialog.no, sizeof(_dialog.no), no);
    _dialog.danger = danger;
    return Publish(JobKind::Confirm) == 1;
}

int FileJob::Choose(const char* title, const char* detail, const char* const* labels, int count, int initial)
{
    if (count > 8)
        count = 8;
    Copy(_dialog.title, sizeof(_dialog.title), title);
    Copy(_dialog.text, sizeof(_dialog.text), detail);
    for (int i = 0; i < count; i++)
        Copy(_dialog.labels[i], sizeof(_dialog.labels[i]), labels[i]);
    _dialog.labelCount = count;
    _dialog.initial = initial;
    return Publish(JobKind::Choice);
}

bool FileJob::EditText(const char* title, char* text, int size)
{
    Copy(_dialog.title, sizeof(_dialog.title), title);
    Copy(_dialog.edit, sizeof(_dialog.edit), text);
    int max = size - 1 < (int)sizeof(_dialog.edit) - 1 ? size - 1 : (int)sizeof(_dialog.edit) - 1;
    _dialog.editMax = max > 200 ? 200 : max; // a name, not a path
    if (Publish(JobKind::Text) != 1)
        return false;
    // no empty names, no leading or trailing spaces
    char* start = _dialog.edit;
    while (*start == ' ')
        start++;
    int end = strlen(start);
    while (end > 0 && start[end - 1] == ' ')
        start[--end] = 0;
    if (!*start)
        return false;
    Copy(text, size, start);
    return true;
}

void FileJob::Alert(const char* title, const char* detail, AlertKind kind)
{
    Copy(_dialog.title, sizeof(_dialog.title), title);
    Copy(_dialog.text, sizeof(_dialog.text), detail);
    _dialog.alert = kind;
    Publish(JobKind::Alert);
}

void FileJob::SetOperation(const char* operation, bool cancellable)
{
    Copy(_dialog.operation, sizeof(_dialog.operation), operation);
    _dialog.name[0] = 0;
    _dialog.cancellable = cancellable;
    _dialog.cancelRequested = false;
    _dialog.done = 0;
    _dialog.total = 0;
    _dialog.item = 0;
    _dialog.items = 0;
    _dialog.generation = _dialog.generation + 1;
    _dialog.kind = JobKind::Progress;
}

void FileJob::Busy(const char* text, const char* detail)
{
    SetOperation(text, false);
    Copy(_dialog.name, sizeof(_dialog.name), detail);
}

void FileJob::ShowUsb(const char* title)
{
    Copy(_dialog.title, sizeof(_dialog.title), title);
    Publish(JobKind::Usb);
}

bool FileJob::Progress(const char* name, u32 done, u32 total, int item, int items)
{
    Copy(_dialog.name, sizeof(_dialog.name), name);
    _dialog.done = done;
    _dialog.total = total;
    _dialog.item = item;
    _dialog.items = items;
    if (_dialog.kind != JobKind::Progress)
    {
        _dialog.generation = _dialog.generation + 1;
        _dialog.kind = JobKind::Progress;
    }
    return !(_dialog.cancellable && _dialog.cancelRequested);
}

FileConflict FileJob::Conflict(const char* targetPath, bool isDir)
{
    if (_conflictAll == 1)
        return FileConflict::Overwrite;
    if (_conflictAll == 2)
    {
        _skipped++;
        return FileConflict::Skip;
    }
    static const char* const kLabels[5] = { "覆盖", "跳过", "全部覆盖", "全部跳过", "取消" };
    int choice = Choose(isDir ? "已经有同名的文件夹" : "已经有同名的文件", path_name(targetPath), kLabels, 5, 1);
    switch (choice)
    {
        case 0: return FileConflict::Overwrite;
        case 2: _conflictAll = 1; return FileConflict::Overwrite;
        case 3: _conflictAll = 2; _skipped++; return FileConflict::Skip;
        case 1: _skipped++; return FileConflict::Skip;
        default: return FileConflict::Cancel;
    }
}

const char* FileJob::ResultText(FileResult result)
{
    switch (result)
    {
        case FileResult::Ok: return "完成";
        case FileResult::Cancelled: return "已取消";
        case FileResult::ReadError: return "读不了文件";
        case FileResult::WriteError: return "写入出错";
        case FileResult::VerifyError: return "写入后读回来对不上";
        case FileResult::NoSpace: return "卡的空间满了";
        case FileResult::NotFound: return "找不到文件";
        case FileResult::Exists: return "已经存在同名的文件或文件夹";
    }
    return "";
}
