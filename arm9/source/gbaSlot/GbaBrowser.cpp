#include "common.h"
#include <string.h>
#include <stdlib.h>
#include "core/mini-printf.h"
#include "GbaPages.h"
#include "GbaBrowser.h"

using namespace ui;

// What the firmware can start: GBA games and the consoles of its emulators
static const char* const kGameExtensions[] =
    { "gba", "gb", "gbc", "nes", "sms", "gg", "sg", "sv", "ngp", "ngc", "pce", "ws", "wsc", nullptr };

#define FW_RECENT    "gba:/.superfw/recent.txt"
#define FW_FAVORITES "gba:/.superfw/favorites.txt"
#define FW_ART_DIR   "gba:/.superfw/art"
#define FW_SHOT_DIR  "gba:/screenshots"
#define FAV_MAX      128

GbaBrowser::GbaBrowser(bool gbaMounted)
    : _gbaMounted(gbaMounted)
{
    for (int i = 0; i < 2; i++)
    {
        memset(&_panes[i], 0, sizeof(Pane));
        _panes[i].list = new GbaDirList();
    }
    strcpy(_panes[0].path, "fat:/");
    strcpy(_panes[1].path, "gba:/");
    _panes[0].available = true;
    _panes[1].available = gbaMounted;
    _lines = new GbaDirList();
    pages::ListView(_list);
    // a key or the pen still down from the press that opened this page is not a new press
    SyncInput();
}

GbaBrowser::~GbaBrowser()
{
    delete _panes[0].list;
    delete _panes[1].list;
    delete _lines;
    delete _favorites;
}

// ---------------------------------------------------------------------------
// Small helpers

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

const char* GbaBrowser::ResultText(GbaFileResult result)
{
    switch (result)
    {
        case GbaFileResult::Ok: return T("Done", "完成");
        case GbaFileResult::Cancelled: return T("Cancelled", "已取消");
        case GbaFileResult::ReadError: return T("Can't read the file", "读不了文件");
        case GbaFileResult::WriteError: return T("Can't write the file", "写入出错");
        case GbaFileResult::VerifyError: return T("Written data reads back different", "写入后读回来对不上");
        case GbaFileResult::NoSpace: return T("The card is full", "卡的空间满了");
        case GbaFileResult::NotFound: return T("Not found", "找不到文件");
        case GbaFileResult::Exists: return T("A file or folder of that name is in the way", "已经存在同名的文件或文件夹");
    }
    return "";
}

static UiIcon iconFor(const char* name, bool dir)
{
    if (dir)
        return UiIcon::Folder;
    const char* ext = gbaPath_ext(name);
    for (int i = 0; kGameExtensions[i]; i++)
        if (!strcasecmp(ext, kGameExtensions[i]))
            return UiIcon::Game;
    if (!strcasecmp(ext, "bmp") || !strcasecmp(ext, "png") || !strcasecmp(ext, "jpg"))
        return UiIcon::Image;
    if (!strcasecmp(ext, "txt"))
        return UiIcon::Book;
    if (!strcasecmp(ext, "sav") || !strcasecmp(ext, "srm"))
        return UiIcon::Save;
    if (!strcasecmp(ext, "fw"))
        return UiIcon::Chip;
    return UiIcon::File;
}

/// @brief The system of a game, as a badge: none for GBA games, the usual case.
static const char* systemBadge(const char* name, char* buffer, int size)
{
    const char* ext = gbaPath_ext(name);
    if (!*ext || !strcasecmp(ext, "gba"))
        return nullptr;
    int i = 0;
    for (; ext[i] && i < size - 1; i++)
        buffer[i] = ext[i] >= 'a' && ext[i] <= 'z' ? ext[i] - 32 : ext[i];
    buffer[i] = 0;
    return buffer;
}

void GbaBrowser::ResetList(int count, int cursor)
{
    _list.Reset(count, cursor < 0 ? 0 : cursor);
    _redraw = true;
}

void GbaBrowser::TopChanged(int wait)
{
    // the top screen waits for the cursor to rest: reading a cover or a
    // screenshot from the SD card takes longer than a frame
    _topWait = wait;
}

bool GbaBrowser::AnimateTabs(int tabCount, int tab)
{
    int target = pages::TabX(tabCount, tab) << 4;
    if (_tab16 < 0)
        _tab16 = target;
    int next = Ease(_tab16, target, 4);
    bool moved = next != _tab16;
    _tab16 = next;
    return moved;
}

// ---------------------------------------------------------------------------
// The dialogs of long operations

bool GbaBrowser::Progress(const char* name, u32 done, u32 total, int item, int items)
{
    if (_cancellable && CancelPressed())
    {
        if (Confirm(T("Stop here?", "停在这里吗？"), T("What is done stays", "已经完成的保留"),
            T("Stop", "停止"), T("Go on", "继续")))
            return false;
    }
    ui::Progress(_operation, name, done, total, item, items, _cancellable);
    return true;
}

GbaConflict GbaBrowser::Conflict(const char* targetPath, bool isDir)
{
    (void)isDir;
    if (_conflictAll == 1)
        return GbaConflict::Overwrite;
    if (_conflictAll == 2)
        return GbaConflict::Skip;
    const SheetItem items[5] = {
        { T("Overwrite", "覆盖"), UiIcon::Restore, true, false },
        { T("Overwrite all", "全部覆盖"), UiIcon::Restore, true, false },
        { T("Skip", "跳过"), UiIcon::Next, false, false },
        { T("Skip all", "全部跳过"), UiIcon::Next, false, false },
        { T("Stop copying", "停止复制"), UiIcon::Close, false, false } };
    char title[GBA_PATH_MAX + 32];
    mini_snprintf(title, sizeof(title), T("Already there: %s", "已经有：%s"), gbaPath_name(targetPath));
    int choice = Choose(title, items, 5, 2);
    switch (choice)
    {
        case 0: return GbaConflict::Overwrite;
        case 1: _conflictAll = 1; return GbaConflict::Overwrite;
        case 2: return GbaConflict::Skip;
        case 3: _conflictAll = 2; return GbaConflict::Skip;
        default: return GbaConflict::Cancel;
    }
}

// ---------------------------------------------------------------------------
// Panes

void GbaBrowser::LoadPane(Pane& pane, const char* const* extensions)
{
    pane.loaded = true;
    if (!pane.available)
        return;
    if (!pane.list->Load(pane.path, extensions))
    {
        // the folder is gone: back to the root
        strcpy(pane.path + 4, "/");
        pane.list->Load(pane.path, extensions);
    }
    if (pane.cursor >= pane.list->Count())
        pane.cursor = pane.list->Count() - 1;
    if (pane.cursor < 0)
        pane.cursor = 0;
}

void GbaBrowser::EnterSelected(Pane& pane, const char* const* extensions)
{
    if (pane.list->Count() == 0 || !pane.list->At(pane.cursor).dir)
        return;
    char path[GBA_PATH_MAX];
    gbaPath_join(path, sizeof(path), pane.path, pane.list->Name(pane.cursor));
    strcpy(pane.path, path);
    pane.cursor = 0;
    LoadPane(pane, extensions);
}

bool GbaBrowser::GoUp(Pane& pane, const char* const* extensions)
{
    char name[GBA_PATH_MAX];
    mini_snprintf(name, sizeof(name), "%s", gbaPath_name(pane.path));
    if (!gbaPath_up(pane.path))
        return false;
    pane.cursor = 0;
    LoadPane(pane, extensions);
    // back on the folder we came from
    int i = pane.list->Find(name);
    if (i >= 0)
        pane.cursor = i;
    return true;
}

// ---------------------------------------------------------------------------
// The file manager

static void paneRow(void* ctx, int index, pages::Row& row)
{
    GbaBrowser::Pane* pane = (GbaBrowser::Pane*)ctx;
    static char size[16];
    const GbaDirEntry& e = pane->list->At(index);
    row.name = pane->list->Name(index);
    row.icon = iconFor(row.name, e.dir);
    row.marked = e.marked;
    if (!e.dir)
    {
        // (one row at a time: the text is cached as it is drawn)
        gbaFormatSize(size, sizeof(size), e.size);
        row.badge = size;
    }
}

static void managerHints(Hint* hints, int& n, bool root)
{
    n = 0;
    hints[n++] = { "B", root ? T("Back", "返回") : T("Up", "上一级"), 1, false, false };
    hints[n++] = { "SELECT", T("Mark", "选"), 2, false, false };
    hints[n++] = { "Y", T("More", "操作"), 3, false, true };
    hints[n++] = { "A", T("Open", "打开"), 4, false, true };
}

void GbaBrowser::DrawPart(int part, int listY, int listH)
{
    // what a part redraws reaches the screen; the toast stays on top
    UiCanvas& c = Bottom();
    int y = 0, h = 192;
    if (part == PART_LIST) { y = listY; h = listH; }
    else if (part == PART_TABS) { y = 0; h = STATUS_H; }
    else if (part == PART_HINTS) { y = HINT_Y; h = HINT_H; }
    if (DrawToast(c) && y + h < 192)
        h = 192 - y;
    Invalidate(false, y, h);
}

void GbaBrowser::DrawManage(int part)
{
    UiCanvas& c = Bottom();
    if (part == PART_ALL)
        Background(c);
    const char* tabs[2] = { T("DS card", "DS 卡"), T("GBA card", "GBA 卡") };
    bool disabled[2] = { false, !_panes[1].available };
    if (part == PART_ALL || part == PART_TABS)
        pages::TabBar(c, tabs, 2, _active, _tab16, disabled);
    Pane& pane = _panes[_active];
    Hint hints[4];
    int n;
    managerHints(hints, n, !pane.available || !strcmp(pane.path + 4, "/"));
    if (!pane.available)
    {
        if (part == PART_ALL)
        {
            Icon(c, UiIcon::Cart, 24, 116, 64, gTheme.text3);
            Text(c, Font::Body, 128, 96, T("No Supercard SD card here", "没插 Supercard，或者读不了它的 SD 卡"),
                gTheme.warn, 240, Align::Center);
            Text(c, Font::Body, 128, 114, T("L / R: back to the DS card", "按 L / R 换回 DS 卡"),
                gTheme.text3, 240, Align::Center);
            Hint back[1] = { { "B", T("Back", "返回"), 1, false, false } };
            HintBar(c, back, 1);
        }
    }
    else
    {
        if (part == PART_ALL)
        {
            char shown[GBA_PATH_MAX + 32], marked[32] = "";
            pages::DisplayPath(shown, sizeof(shown), pane.path);
            int count = pane.list->MarkedCount();
            if (count)
                mini_snprintf(marked, sizeof(marked), T("%d marked", "已选 %d"), count);
            pages::PathLine(c, shown, marked, true);
        }
        if (part == PART_ALL || part == PART_LIST)
        {
            pages::ListModel m = { &_list, paneRow, &pane, T("Empty folder", "空文件夹"), nullptr, true };
            pages::DrawRows(c, m);
        }
        if (part == PART_ALL)
            HintBar(c, hints, n);
    }
    DrawPart(part, _list.Y(), _list.H());
}

void GbaBrowser::DrawManageTop()
{
    Pane& pane = _panes[_active];
    Pane& other = _panes[_active ^ 1];
    pages::FileInfo f = {};
    char size[48], target[GBA_PATH_MAX + 32];
    if (pane.available && pane.list->Count() > 0)
    {
        const GbaDirEntry& e = pane.list->At(pane.cursor);
        f.name = pane.list->Name(pane.cursor);
        f.dir = e.dir;
        char short_[16];
        gbaFormatSize(short_, sizeof(short_), e.size);
        mini_snprintf(size, sizeof(size), T("%s (%u bytes)", "%s（%u 字节）"), short_, (unsigned)e.size);
        f.size = size;
        f.marked = pane.list->MarkedCount();
    }
    if (other.available)
    {
        pages::DisplayPath(target, sizeof(target), other.path);
        f.target = target;
    }
    pages::DrawFilesTop(Top(), f);
    Invalidate(true);
}

void GbaBrowser::Manage()
{
    for (int i = 0; i < 2; i++)
        LoadPane(_panes[i], nullptr);
    if (_active == 1 && !_panes[1].available)
        _active = 0;
    _tab16 = -1;
    ResetList(_panes[_active].list->Count(), _panes[_active].cursor);
    TopChanged(1);
    Transition(1);
    while (true)
    {
        Pane& pane = _panes[_active];
        int moved = _list.Animate();
        bool tabs = AnimateTabs(2, _active);
        if (pane.available)
            pages::ListCursor(_list);
        else
            HideCursor();
        if (_redraw || ToastDirty())
        {
            DrawManage();
            _redraw = false;
        }
        else
        {
            if (tabs)
                DrawManage(PART_TABS);
            if (moved & UiList::ANIM_SCROLL)
                DrawManage(PART_LIST);
        }
        if (_topWait > 0 && --_topWait == 0)
            DrawManageTop();
        Frame();

        const Input& in = In();
        Hint hints[4];
        int n;
        managerHints(hints, n, !pane.available || !strcmp(pane.path + 4, "/"));
        int hint = HintTapped(hints, n);
        int tab = pages::TabHit(2, in.downX, in.downY);
        if (!in.penDown)
            tab = -1;
        if (in.penDown || in.penUp)
            _redraw = true; // the pressed look of the hints

        if (Pressed(key::Start))
        {
            Play(Sfx::Back);
            Transition(-1);
            return;
        }
        if (Pressed(key::L) || Pressed(key::R) || tab >= 0)
        {
            int target = tab >= 0 ? tab : (_active ^ 1);
            if (target != _active)
            {
                pane.cursor = _list.Cursor();
                _active = target;
                if (!_panes[_active].loaded)
                    LoadPane(_panes[_active], nullptr);
                ResetList(_panes[_active].list->Count(), _panes[_active].cursor);
                Play(Sfx::Tab);
                TopChanged(4);
            }
            continue;
        }
        if (Pressed(key::B) || hint == 1)
        {
            if (pane.available && GoUp(pane, nullptr))
            {
                ResetList(pane.list->Count(), pane.cursor);
                Play(Sfx::Back);
                Transition(-1);
                TopChanged(4);
                continue;
            }
            Play(Sfx::Back);
            Transition(-1);
            return;
        }
        if (!pane.available)
            continue;
        pane.cursor = _list.Cursor();
        if (Pressed(key::Y) || hint == 3)
        {
            ManageActions();
            ResetList(pane.list->Count(), pane.cursor);
            TopChanged(1);
        }
        else if (Pressed(key::X) && _panes[_active ^ 1].available)
        {
            CopyMarked();
            ResetList(pane.list->Count(), pane.cursor);
            TopChanged(1);
        }
        else if ((Pressed(key::Select) || hint == 2) && pane.list->Count() > 0)
        {
            GbaDirEntry& e = pane.list->At(pane.cursor);
            e.marked = !e.marked;
            Play(Sfx::Toggle);
            if (pane.cursor + 1 < pane.list->Count())
                _list.SetCursor(pane.cursor + 1);
            pane.cursor = _list.Cursor();
            _redraw = true;
            TopChanged();
        }
        else
        {
            UiList::Action action = hint == 4 ? UiList::OPEN : _list.HandleInput();
            pane.cursor = _list.Cursor();
            if (action == UiList::MOVED)
                TopChanged();
            else if (action == UiList::OPEN && pane.list->Count() > 0)
            {
                if (pane.list->At(pane.cursor).dir)
                {
                    EnterSelected(pane, nullptr);
                    ResetList(pane.list->Count(), pane.cursor);
                    Play(Sfx::Open);
                    Transition(1);
                    TopChanged(4);
                }
                else
                {
                    GbaDirEntry& e = pane.list->At(pane.cursor);
                    e.marked = !e.marked; // A on a file marks it
                    Play(Sfx::Toggle);
                    _redraw = true;
                    TopChanged(1);
                }
            }
        }
    }
}

void GbaBrowser::ManageActions()
{
    Pane& pane = _panes[_active];
    if (!pane.available)
        return;
    int marked = pane.list->MarkedCount();
    bool any = marked > 0 || pane.list->Count() > 0;
    SheetItem items[6];
    int ids[6];
    int count = 0;
    if (any && _panes[_active ^ 1].available)
    {
        ids[count] = 0;
        items[count++] = { _active == 0 ? T("Copy to the GBA card", "复制到 GBA 卡") : T("Copy to the DS card", "复制到 DS 卡"),
            UiIcon::Copy, false, false };
    }
    if (pane.list->Count() > 0 && marked <= 1)
    {
        ids[count] = 2;
        items[count++] = { T("Rename", "改名"), UiIcon::Pencil, false, false };
    }
    ids[count] = 3;
    items[count++] = { T("New folder", "新建文件夹"), UiIcon::FolderPlus, false, false };
    if (pane.list->Count() > 0)
    {
        ids[count] = 4;
        items[count++] = { marked ? T("Unmark all", "全不选") : T("Mark all", "全选"), UiIcon::SelectAll, false, false };
    }
    if (any)
    {
        ids[count] = 1;
        items[count++] = { T("Delete", "删除"), UiIcon::Trash, true, false };
    }

    char title[GBA_PATH_MAX];
    if (marked)
        mini_snprintf(title, sizeof(title), T("%d marked", "已选 %d 项"), marked);
    else if (pane.list->Count() > 0)
        mini_snprintf(title, sizeof(title), "%s", pane.list->Name(pane.cursor));
    else
        mini_snprintf(title, sizeof(title), "%s", T("This folder", "这个文件夹"));
    int choice = Choose(title, items, count);
    if (choice < 0)
        return;
    switch (ids[choice])
    {
        case 0: CopyMarked(); break;
        case 1: DeleteMarked(); break;
        case 2: RenameSelected(); break;
        case 3: NewFolder(); break;
        case 4:
            for (int i = 0; i < pane.list->Count(); i++)
                pane.list->At(i).marked = !marked;
            break;
    }
}

void GbaBrowser::CopyMarked()
{
    Pane& pane = _panes[_active];
    Pane& other = _panes[_active ^ 1];
    if (!pane.available || !other.available || pane.list->Count() == 0)
        return;
    int marked = pane.list->MarkedCount();
    int items = marked ? marked : 1;
    char question[96];
    if (marked)
        mini_snprintf(question, sizeof(question), T("Copy %d items?", "复制这 %d 项？"), marked);
    else
        mini_snprintf(question, sizeof(question), "%s", T("Copy this?", "复制这一项？"));
    char where[GBA_PATH_MAX + 32], detail[GBA_PATH_MAX + 48];
    pages::DisplayPath(where, sizeof(where), other.path);
    mini_snprintf(detail, sizeof(detail), T("To %s", "复制到 %s"), where);
    if (!Confirm(question, detail, T("Copy", "复制"), T("Cancel", "取消")))
        return;

    SetOperation(_active == 0 ? T("Copying to the GBA card", "复制到 GBA 卡") : T("Copying to the DS card", "复制到 DS 卡"), true);
    _conflictAll = 0;
    GbaFileResult result = GbaFileResult::Ok;
    int item = 0;
    char source[GBA_PATH_MAX];
    for (int i = 0; i < pane.list->Count() && result == GbaFileResult::Ok; i++)
    {
        if (marked ? !pane.list->At(i).marked : i != pane.cursor)
            continue;
        gbaPath_join(source, sizeof(source), pane.path, pane.list->Name(i));
        result = gbaFiles_copy(source, other.path, *this, item++, items);
    }
    EndPanel();
    pane.list->ClearMarks();
    LoadPane(other, nullptr);
    if (result == GbaFileResult::Ok)
    {
        Play(Sfx::Select);
        Toast(T("Copied", "复制好了"));
    }
    else
        Alert(result == GbaFileResult::Cancelled ? T("Stopped", "已停止") : T("Copy failed", "复制出错"),
            result == GbaFileResult::Cancelled ? T("What was copied stays", "已经复制的保留") : ResultText(result),
            result == GbaFileResult::Cancelled ? AlertKind::Info : AlertKind::Error);
}

void GbaBrowser::DeleteMarked()
{
    Pane& pane = _panes[_active];
    if (!pane.available || pane.list->Count() == 0)
        return;
    int marked = pane.list->MarkedCount();
    int items = marked ? marked : 1;
    char question[96];
    if (marked)
        mini_snprintf(question, sizeof(question), T("Delete %d items?", "删除这 %d 项？"), marked);
    else
        mini_snprintf(question, sizeof(question), "%s", T("Delete this?", "删除这一项？"));
    const char* detail = marked ? T("Folders go with everything in them", "文件夹连同里面的东西一起删")
        : pane.list->Name(pane.cursor);
    // (the safe button is focused first: a "no" says so, nothing happens silently)
    if (!Confirm(question, detail, T("Delete", "删除"), T("Cancel", "取消"), true))
    {
        Toast(T("Nothing was deleted", "没有删除"));
        return;
    }
    // the second question: this can't be undone
    if (!Confirm(T("Really delete?", "真的删除吗？"), T("This can't be undone", "删了就不能恢复"),
        T("Delete", "删除"), T("Keep", "不删了"), true))
    {
        Toast(T("Nothing was deleted", "没有删除"));
        return;
    }

    SetOperation(T("Deleting", "正在删除"), true);
    GbaFileResult result = GbaFileResult::Ok;
    int item = 0;
    char path[GBA_PATH_MAX];
    for (int i = 0; i < pane.list->Count() && result == GbaFileResult::Ok; i++)
    {
        if (marked ? !pane.list->At(i).marked : i != pane.cursor)
            continue;
        gbaPath_join(path, sizeof(path), pane.path, pane.list->Name(i));
        result = gbaFiles_delete(path, *this, item++, items);
    }
    EndPanel();
    LoadPane(pane, nullptr);
    if (result == GbaFileResult::Ok)
    {
        char done[48];
        mini_snprintf(done, sizeof(done), T("Deleted %d, checked: gone", "删掉了 %d 项，查过已经没了"), item);
        Toast(done);
    }
    else if (result == GbaFileResult::Cancelled)
        Toast(T("Stopped; what was deleted stays deleted", "停了，已经删掉的不恢复"));
    else
    {
        // which step and what the file system said: a photo of this tells why
        static const char* const kStepsZh[] = { "", "查找", "去只读", "打开文件夹", "读文件夹", "删除", "删后检查" };
        static const char* const kStepsEn[] = { "", "find", "clear read-only", "open folder", "read folder", "delete", "check after" };
        const GbaDeleteError& e = gGbaDeleteError;
        int step = e.step >= 0 && e.step <= GBA_DEL_STILL_THERE ? e.step : 0;
        char detail[160];
        if (e.step == GBA_DEL_STILL_THERE)
            mini_snprintf(detail, sizeof(detail), T("Deleted, but still there (code %d, attr %02X)",
                "删除说成功了，但文件还在（代码 %d，属性 %02X）"), e.fresult, e.attrib);
        else
            mini_snprintf(detail, sizeof(detail), T("%s at step \"%s\" (FatFs code %d, attr %02X)",
                "%s：卡在“%s”这步（FatFs 代码 %d，属性 %02X）"), ResultText(result),
                Chinese() ? kStepsZh[step] : kStepsEn[step], e.fresult, e.attrib);
        Alert(T("Delete stopped", "删除没做完"), detail, AlertKind::Warning);
    }
}

static bool badName(const char* name)
{
    return strchr(name, '/') || strchr(name, '\\') || strchr(name, ':') || strchr(name, '*')
        || strchr(name, '?') || strchr(name, '"') || strchr(name, '<') || strchr(name, '>') || strchr(name, '|');
}

void GbaBrowser::RenameSelected()
{
    Pane& pane = _panes[_active];
    if (!pane.available || pane.list->Count() == 0)
        return;
    int index = pane.cursor;
    if (pane.list->MarkedCount() == 1)
        for (int i = 0; i < pane.list->Count(); i++)
            if (pane.list->At(i).marked)
                index = i;
    char name[GBA_PATH_MAX];
    mini_snprintf(name, sizeof(name), "%s", pane.list->Name(index));
    char oldName[GBA_PATH_MAX];
    strcpy(oldName, name);
    bool ok = EditText(T("New name", "新名字"), name, sizeof(name));
    Transition(-1);
    if (!ok || !strcmp(name, oldName))
        return;
    if (badName(name))
    {
        Alert(T("Not a valid name", "名字不能用"), T("A name can't have / \\ : * ? \" < > |", "名字里不能有 / \\ : * ? \" < > |"),
            AlertKind::Warning);
        return;
    }
    char from[GBA_PATH_MAX], to[GBA_PATH_MAX];
    gbaPath_join(from, sizeof(from), pane.path, oldName);
    gbaPath_join(to, sizeof(to), pane.path, name);
    // (FatFs renames inside the volume; the target path keeps no volume)
    const char* toInVolume = strchr(to, ':') ? strchr(to, ':') + 1 : to;
    FRESULT res = f_rename(from, toInVolume);
    LoadPane(pane, nullptr);
    int i = pane.list->Find(name);
    if (i >= 0)
        pane.cursor = i;
    if (res != FR_OK)
        Alert(T("Can't rename", "改名没成功"), res == FR_EXIST ? ResultText(GbaFileResult::Exists) : nullptr, AlertKind::Error);
}

void GbaBrowser::NewFolder()
{
    Pane& pane = _panes[_active];
    if (!pane.available)
        return;
    char name[GBA_PATH_MAX];
    mini_snprintf(name, sizeof(name), "%s", "New folder");
    bool ok = EditText(T("Folder name", "文件夹名字"), name, sizeof(name));
    Transition(-1);
    if (!ok)
        return;
    if (badName(name))
    {
        Alert(T("Not a valid name", "名字不能用"), T("A name can't have / \\ : * ? \" < > |", "名字里不能有 / \\ : * ? \" < > |"),
            AlertKind::Warning);
        return;
    }
    char path[GBA_PATH_MAX];
    gbaPath_join(path, sizeof(path), pane.path, name);
    FRESULT res = f_mkdir(path);
    LoadPane(pane, nullptr);
    int i = pane.list->Find(name);
    if (i >= 0)
        pane.cursor = i;
    if (res != FR_OK)
        Alert(T("Can't make the folder", "新建文件夹没成功"), res == FR_EXIST ? ResultText(GbaFileResult::Exists) : nullptr,
            AlertKind::Error);
}

// ---------------------------------------------------------------------------
// The game picker

bool GbaBrowser::LoadLines(int tab)
{
    if (tab == 1)
        return _lines->LoadLines(FW_RECENT, "gba:", "nor:");
    return _lines->LoadLines(FW_FAVORITES, "gba:", "NOR:");
}

void GbaBrowser::LoadFavorites()
{
    if (!_favorites)
        _favorites = new GbaDirList();
    _favorites->LoadLines(FW_FAVORITES, "gba:", "NOR:");
}

bool GbaBrowser::IsFavorite(const char* path) const
{
    return _favorites && _favorites->Find(path) >= 0;
}

/// @brief Adds the game to the firmware's favourites, or takes it out. Lines
///        of NOR games are kept as they are.
bool GbaBrowser::ToggleFavorite(const char* path)
{
    const char* inVolume = path + 4; // "gba:/x" -> "/x"
    GbaDirList* all = new GbaDirList();
    all->LoadLines(FW_FAVORITES, "", nullptr);
    // (NOR lines don't start with '/', LoadLines leaves them out: read them again raw)
    static char sRaw[16 * 1024];
    UINT rawLength = 0;
    FIL fil;
    if (f_open(&fil, FW_FAVORITES, FA_READ) == FR_OK)
    {
        f_read(&fil, sRaw, sizeof(sRaw) - 1, &rawLength);
        f_close(&fil);
    }
    sRaw[rawLength] = 0;

    int found = all->Find(inVolume);
    if (found < 0 && all->Count() >= FAV_MAX)
    {
        delete all;
        Alert(T("The favourites are full", "收藏满了"), nullptr, AlertKind::Warning);
        return false;
    }
    gbaFiles_mkdirs("gba:/.superfw");
    bool ok = f_open(&fil, FW_FAVORITES, FA_WRITE | FA_CREATE_ALWAYS) == FR_OK;
    if (ok)
    {
        UINT written;
        // the NOR lines first, as they were
        char* line = sRaw;
        while (ok && *line)
        {
            char* end = line;
            while (*end && *end != '\n')
                end++;
            int length = end - line;
            if (length > 0 && line[0] != '/')
                ok = f_write(&fil, line, length, &written) == FR_OK && f_write(&fil, "\n", 1, &written) == FR_OK;
            line = *end ? end + 1 : end;
        }
        for (int i = 0; ok && i < all->Count(); i++)
        {
            if (i == found)
                continue;
            ok = f_write(&fil, all->Name(i), strlen(all->Name(i)), &written) == FR_OK
                && f_write(&fil, "\n", 1, &written) == FR_OK;
        }
        if (ok && found < 0)
            ok = f_write(&fil, inVolume, strlen(inVolume), &written) == FR_OK
                && f_write(&fil, "\n", 1, &written) == FR_OK;
        ok = f_close(&fil) == FR_OK && ok;
    }
    delete all;
    if (!ok)
        Alert(T("Can't save the favourites", "收藏没存上"), nullptr, AlertKind::Error);
    return ok;
}

const char* GbaBrowser::PickSelectedPath(char* buffer, int size)
{
    if (_tab == 0)
    {
        Pane& pane = _panes[1];
        if (!pane.available || pane.list->Count() == 0)
            return nullptr;
        gbaPath_join(buffer, size, pane.path, pane.list->Name(pane.cursor));
        return buffer;
    }
    if (_lines->Count() == 0)
        return nullptr;
    mini_snprintf(buffer, size, "%s", _lines->Name(_list.Cursor()));
    return buffer;
}

bool GbaBrowser::PickSelectedIsDir()
{
    Pane& pane = _panes[1];
    return _tab == 0 && pane.list->Count() > 0 && pane.list->At(pane.cursor).dir;
}

struct PickRowContext
{
    GbaBrowser* browser;
    GbaBrowser::Pane* pane;
    GbaDirList* lines;
    GbaDirList* favorites;
    int tab;
};

static void pickRow(void* ctx, int index, pages::Row& row)
{
    PickRowContext& p = *(PickRowContext*)ctx;
    static char badge[8];
    char full[GBA_PATH_MAX];
    if (p.tab == 0)
    {
        const GbaDirEntry& e = p.pane->list->At(index);
        row.name = p.pane->list->Name(index);
        row.icon = iconFor(row.name, e.dir);
        if (e.dir)
            return;
        row.badge = systemBadge(row.name, badge, sizeof(badge));
        gbaPath_join(full, sizeof(full), p.pane->path, row.name);
        row.star = p.favorites && p.favorites->Find(full) >= 0;
    }
    else
    {
        const char* path = p.lines->Name(index);
        row.name = gbaPath_name(path);
        row.icon = UiIcon::Game;
        row.badge = systemBadge(row.name, badge, sizeof(badge));
        row.star = p.tab == 1 && p.favorites && p.favorites->Find(path) >= 0;
    }
}

static void pickHints(Hint* hints, int& n, bool root, bool canChoose)
{
    n = 0;
    hints[n++] = { "B", root ? T("Back", "返回") : T("Up", "上一级"), 1, false, false };
    if (canChoose)
        hints[n++] = { "X", T("Favourite", "收藏"), 2, false, false };
    hints[n++] = { "A", canChoose ? T("Choose", "选定") : T("Open", "打开"), 3, false, true };
    if (canChoose)
        hints[n++] = { "START", T("Start", "启动"), 4, true, true };
}

void GbaBrowser::DrawPick(int part)
{
    UiCanvas& c = Bottom();
    if (part == PART_ALL)
        Background(c);
    const char* tabs[3] = { T("All", "全部"), T("Recent", "最近"), T("Favourites", "收藏") };
    if (part == PART_ALL || part == PART_TABS)
        pages::TabBar(c, tabs, 3, _tab, _tab16);
    Pane& pane = _panes[1];
    int items = _tab == 0 ? pane.list->Count() : _lines->Count();
    if (part == PART_ALL)
    {
        char shown[GBA_PATH_MAX + 32];
        if (_tab == 0)
            pages::DisplayPath(shown, sizeof(shown), pane.path);
        else
            mini_snprintf(shown, sizeof(shown), "%s", _tab == 1 ? T("Played last on the GBA card", "在 GBA 卡上最近玩过的")
                : T("The GBA card's favourites", "GBA 卡上的收藏"));
        char count[16] = "";
        if (items)
            mini_snprintf(count, sizeof(count), "%d", items);
        pages::PathLine(c, shown, count, false);
    }
    if (part == PART_ALL || part == PART_LIST)
    {
        PickRowContext ctx = { this, &pane, _lines, _favorites, _tab };
        pages::ListModel m = { &_list, pickRow, &ctx,
            _tab == 0 ? T("No games here", "这里没有游戏") : _tab == 1 ? T("Nothing played yet", "还没有玩过的")
                : T("No favourites yet", "还没有收藏"),
            _tab == 2 ? T("X on a game adds it", "在游戏上按 X 就加进来") : nullptr, false };
        pages::DrawRows(c, m);
    }
    if (part == PART_ALL || part == PART_HINTS)
    {
        Hint hints[4];
        int n;
        bool root = _tab != 0 || !strcmp(pane.path + 4, "/");
        bool canChoose = items > 0 && !PickSelectedIsDir();
        pickHints(hints, n, root, canChoose);
        HintBar(c, hints, n);
        _hintsDrawn = (root ? 2 : 0) | (canChoose ? 1 : 0);
    }
    DrawPart(part, _list.Y(), _list.H());
}

/// @brief The screenshots the firmware took of this game, newest first:
///        "/screenshots/<ROM name> 001.bmp". With nth, the path of the index-th.
int GbaBrowser::ScreenshotCount(const char* romPath, char* nth, int nthSize, int index)
{
    char base[GBA_PATH_MAX];
    mini_snprintf(base, sizeof(base), "%s", gbaPath_name(romPath));
    char* dot = strrchr(base, '.');
    if (dot && dot > base)
        *dot = 0;
    int baseLength = strlen(base);
    int numbers[64];
    int count = 0;
    DIR dir;
    FILINFO* info = (FILINFO*)malloc(sizeof(FILINFO));
    if (!info)
        return 0;
    if (f_opendir(&dir, FW_SHOT_DIR) == FR_OK)
    {
        while (f_readdir(&dir, info) == FR_OK && info->fname[0])
        {
            const char* n = info->fname;
            int length = strlen(n);
            if (length != baseLength + 8 || strncmp(n, base, baseLength) || n[baseLength] != ' '
                || strcasecmp(n + baseLength + 4, ".bmp"))
                continue;
            int value = (n[baseLength + 1] - '0') * 100 + (n[baseLength + 2] - '0') * 10 + (n[baseLength + 3] - '0');
            if (count < 64)
                numbers[count++] = value;
        }
        f_closedir(&dir);
    }
    free(info);
    // newest (highest) first
    for (int i = 1; i < count; i++)
        for (int j = i; j > 0 && numbers[j] > numbers[j - 1]; j--)
        {
            int t = numbers[j];
            numbers[j] = numbers[j - 1];
            numbers[j - 1] = t;
        }
    if (nth && index >= 0 && index < count)
        mini_snprintf(nth, nthSize, FW_SHOT_DIR "/%s %03d.bmp", base, numbers[index]);
    return count;
}

static u16 sImage[256 * 192];

/// @brief A 24 bit BMP (the firmware's screenshots, 240x160) into sImage.
static bool loadBmp(const char* path, int& width, int& height)
{
    FIL fil;
    if (f_open(&fil, path, FA_READ) != FR_OK)
        return false;
    u8 header[54];
    UINT got = 0;
    bool ok = f_read(&fil, header, 54, &got) == FR_OK && got == 54 && header[0] == 'B' && header[1] == 'M';
    int bpp = 0;
    u32 offset = 0;
    if (ok)
    {
        offset = header[10] | header[11] << 8 | header[12] << 16 | header[13] << 24;
        width = header[18] | header[19] << 8 | header[20] << 16 | header[21] << 24;
        height = header[22] | header[23] << 8 | header[24] << 16 | header[25] << 24;
        bpp = header[28] | header[29] << 8;
        ok = bpp == 24 && width > 0 && width <= 256 && height != 0 && height >= -176 && height <= 176;
    }
    if (ok)
    {
        bool bottomUp = height > 0;
        if (!bottomUp)
            height = -height;
        int stride = (width * 3 + 3) & ~3;
        static u8 sRow[256 * 3 + 4];
        f_lseek(&fil, offset);
        for (int r = 0; r < height && ok; r++)
        {
            ok = f_read(&fil, sRow, stride, &got) == FR_OK && (int)got == stride;
            int y = bottomUp ? height - 1 - r : r;
            u16* line = sImage + y * width;
            for (int x = 0; x < width && ok; x++)
                line[x] = UiRgb(sRow[x * 3 + 2] >> 3, sRow[x * 3 + 1] >> 3, sRow[x * 3] >> 3);
        }
    }
    f_close(&fil);
    return ok;
}

/// @brief The firmware's cover for the game code ("/.superfw/art/A/B/CODE.img",
///        see tools/cover-convert.py in Longge SC) into sImage.
static bool loadCover(const char* gameCode, int& w, int& h)
{
    char path[64];
    mini_snprintf(path, sizeof(path), FW_ART_DIR "/%c/%c/%s.img", gameCode[0], gameCode[1], gameCode);
    FIL fil;
    if (f_open(&fil, path, FA_READ) != FR_OK)
        return false;
    static u8 sData[12 + 64 * 2 + 72 * 72];
    UINT got = 0;
    f_read(&fil, sData, sizeof(sData), &got);
    f_close(&fil);
    if (got < 12 || memcmp(sData, "SFWA", 4))
        return false;
    w = sData[4] | sData[5] << 8;
    h = sData[6] | sData[7] << 8;
    int n = sData[8] | sData[9] << 8;
    if (w < 2 || w > 72 || h < 1 || h > 72 || n < 1 || n > 64 || got < (UINT)(12 + n * 2 + w * h))
        return false;
    const u8* pal = sData + 12;
    const u8* pix = sData + 12 + n * 2;
    for (int i = 0; i < w * h; i++)
    {
        int p = pix[i];
        sImage[i] = p < n ? (u16)(0x8000 | pal[p * 2] | pal[p * 2 + 1] << 8) : 0x8000;
    }
    return true;
}

void GbaBrowser::DrawPickTop()
{
    UiCanvas& c = Top();
    char path[GBA_PATH_MAX];
    const char* p = PickSelectedPath(path, sizeof(path));
    Pane& pane = _panes[1];
    if (!p || PickSelectedIsDir())
    {
        char shown[GBA_PATH_MAX + 32];
        if (p)
        {
            pages::DrawFolderTop(c, gbaPath_name(p), -1, T("A opens the folder", "按 A 打开文件夹"));
        }
        else
        {
            pages::DisplayPath(shown, sizeof(shown), pane.path);
            pages::DrawFolderTop(c, _tab == 0 ? shown : T("Games", "选游戏"), -1,
                T("Pick a game on the bottom screen", "在下屏选游戏"));
        }
        Invalidate(true);
        return;
    }
    if (_topShot >= 0)
    {
        char shot[GBA_PATH_MAX];
        int count = ScreenshotCount(p, shot, sizeof(shot), _topShot);
        int w = 0, h = 0;
        if (_topShot < count && loadBmp(shot, w, h))
        {
            pages::DrawShotTop(c, sImage, w, h, _topShot, count);
            Invalidate(true);
            return;
        }
        _topShot = -1;
    }

    pages::GameInfo g = {};
    g.name = gbaPath_name(p);
    char title[13] = "", code[5] = "", size[16] = "", badge[8];
    FILINFO info;
    bool exists = f_stat(p, &info) == FR_OK;
    g.missing = !exists;
    g.system = systemBadge(g.name, badge, sizeof(badge));
    if (!g.system)
        g.system = "GBA";
    if (exists)
    {
        gbaFormatSize(size, sizeof(size), (u32)info.fsize);
        g.size = size;
        if (!strcasecmp(gbaPath_ext(p), "gba"))
        {
            // the ROM header: title and game code
            FIL fil;
            if (f_open(&fil, p, FA_READ) == FR_OK)
            {
                u8 header[16];
                UINT got = 0;
                if (f_lseek(&fil, 0xA0) == FR_OK && f_read(&fil, header, 16, &got) == FR_OK && got == 16)
                {
                    for (int i = 0; i < 12; i++)
                        title[i] = header[i] >= 0x20 && header[i] < 0x7F ? header[i] : 0;
                    for (int i = 0; i < 4; i++)
                        code[i] = header[12 + i] >= 0x20 && header[12 + i] < 0x7F ? header[12 + i] : 0;
                }
                f_close(&fil);
            }
            g.title = title;
            g.code = code;
        }
        g.shots = ScreenshotCount(p, nullptr, 0, 0);
        int w, h;
        if (code[0] && code[1] && loadCover(code, w, h))
        {
            g.cover = sImage;
            g.coverW = w;
            g.coverH = h;
        }
    }
    g.favorite = IsFavorite(p);
    pages::DrawGameTop(c, g);
    Invalidate(true);
}

GbaBrowser::PickResult GbaBrowser::Pick(char* path, int pathSize)
{
    Pane& pane = _panes[1];
    if (!pane.available)
        return PICK_CANCEL;
    // start in the folder of the game picked before, on it
    char start[GBA_PATH_MAX] = "";
    if (path[0] && !strncmp(path, "gba:/", 5))
    {
        mini_snprintf(pane.path, sizeof(pane.path), "%s", path);
        mini_snprintf(start, sizeof(start), "%s", gbaPath_name(path));
        if (!gbaPath_up(pane.path))
            strcpy(pane.path, "gba:/");
    }
    pane.cursor = 0;
    LoadPane(pane, kGameExtensions);
    int i = start[0] ? pane.list->Find(start) : -1;
    if (i >= 0)
        pane.cursor = i;
    LoadFavorites();
    _tab = 0;
    _tab16 = -1;
    _topShot = -1;
    ResetList(pane.list->Count(), pane.cursor);
    TopChanged(2);
    Transition(1);

    char selected[GBA_PATH_MAX];
    while (true)
    {
        int moved = _list.Animate();
        bool tabs = AnimateTabs(3, _tab);
        pages::ListCursor(_list);
        if (_redraw || ToastDirty())
        {
            DrawPick();
            _redraw = false;
        }
        else
        {
            if (tabs)
                DrawPick(PART_TABS);
            if (moved & UiList::ANIM_SCROLL)
                DrawPick(PART_LIST);
            // the hints follow the row: a folder opens, a game is chosen
            int items = _tab == 0 ? pane.list->Count() : _lines->Count();
            bool root = _tab != 0 || !strcmp(pane.path + 4, "/");
            int hintsNow = (root ? 2 : 0) | (items > 0 && !PickSelectedIsDir() ? 1 : 0);
            if (hintsNow != _hintsDrawn)
                DrawPick(PART_HINTS);
        }
        if (_topWait > 0 && --_topWait == 0)
            DrawPickTop();
        Frame();

        const Input& in = In();
        int items = _tab == 0 ? pane.list->Count() : _lines->Count();
        bool isDir = PickSelectedIsDir();
        bool canChoose = items > 0 && !isDir;
        Hint hints[4];
        int n;
        pickHints(hints, n, _tab != 0 || !strcmp(pane.path + 4, "/"), canChoose);
        int hint = HintTapped(hints, n);
        int tab = in.penDown ? pages::TabHit(3, in.downX, in.downY) : -1;
        if (in.penDown || in.penUp)
            _redraw = true;

        if (Pressed(key::L) || Pressed(key::R) || tab >= 0)
        {
            int target = tab >= 0 ? tab : (_tab + (Pressed(key::L) ? 2 : 1)) % 3;
            if (target != _tab)
            {
                if (_tab == 0)
                    pane.cursor = _list.Cursor();
                _tab = target;
                if (_tab != 0)
                    LoadLines(_tab);
                ResetList(_tab == 0 ? pane.list->Count() : _lines->Count(), _tab == 0 ? pane.cursor : 0);
                _topShot = -1;
                Play(Sfx::Tab);
                TopChanged(4);
            }
            continue;
        }
        if (Pressed(key::B) || hint == 1)
        {
            if (_tab == 0 && GoUp(pane, kGameExtensions))
            {
                ResetList(pane.list->Count(), pane.cursor);
                Play(Sfx::Back);
                Transition(-1);
                TopChanged(4);
                continue;
            }
            Play(Sfx::Back);
            Transition(-1);
            return PICK_CANCEL;
        }
        if (Pressed(key::Y) && canChoose)
        {
            const char* p = PickSelectedPath(selected, sizeof(selected));
            int count = ScreenshotCount(p, nullptr, 0, 0);
            if (count > 0)
            {
                _topShot = _topShot + 1 < count ? _topShot + 1 : -1;
                Play(Sfx::Move);
                DrawPickTop();
            }
            else
                Toast(T("No screenshots of this game", "这个游戏还没有截图"));
            _redraw = true;
            continue;
        }
        if ((Pressed(key::X) || hint == 2) && canChoose)
        {
            const char* p = PickSelectedPath(selected, sizeof(selected));
            bool was = IsFavorite(p);
            Busy(T("Saving the favourites", "正在存收藏"));
            bool ok = ToggleFavorite(p);
            EndPanel();
            if (ok)
            {
                LoadFavorites();
                if (_tab == 2)
                {
                    int cursor = _list.Cursor();
                    LoadLines(2);
                    ResetList(_lines->Count(), cursor);
                }
                Play(Sfx::Toggle);
                Toast(was ? T("Taken out of the favourites", "已经从收藏去掉") : T("Added to the favourites", "已经加入收藏"));
            }
            _redraw = true;
            TopChanged(2);
            continue;
        }

        bool launch = Pressed(key::Start) || hint == 4;
        UiList::Action action = hint == 3 ? UiList::OPEN : launch ? UiList::NONE : _list.HandleInput();
        if (_tab == 0)
            pane.cursor = _list.Cursor();
        if (action == UiList::MOVED)
        {
            _topShot = -1;
            TopChanged();
        }
        if (action != UiList::OPEN && !launch)
            continue;
        if (items == 0)
            continue;
        if (PickSelectedIsDir())
        {
            if (action == UiList::OPEN)
            {
                EnterSelected(pane, kGameExtensions);
                ResetList(pane.list->Count(), pane.cursor);
                Play(Sfx::Open);
                Transition(1);
                TopChanged(4);
            }
            continue;
        }
        const char* p = PickSelectedPath(selected, sizeof(selected));
        if (!p)
            continue;
        if (!gbaPath_exists(p))
        {
            Alert(T("Not on the card any more", "卡上已经没有这个文件"), p, AlertKind::Warning);
            _redraw = true;
            continue;
        }
        mini_snprintf(path, pathSize, "%s", p);
        Play(launch ? Sfx::Launch : Sfx::Select);
        if (!launch)
            Transition(-1);
        return launch ? PICK_LAUNCH : PICK_CHOSEN;
    }
}
