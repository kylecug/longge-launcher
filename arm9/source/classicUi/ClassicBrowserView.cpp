#include "common.h"
#include <string.h>
#include <stdlib.h>
#include <algorithm>
#include <malloc.h>
#include <memory>
#include <nds/arm9/cache.h>
#include <libtwl/rtos/rtosIrq.h>
#include <libtwl/dma/dmaNitro.h>
#include "core/StringUtil.h"
#include "core/mini-printf.h"
#include "gui/GraphicsContext.h"
#include "gui/OamBuilder.h"
#include "gui/OamScaler.h"
#include "gui/IVramManager.h"
#include "gui/VramContext.h"
#include "gui/KeySounds.h"
#include "gui/input/InputProvider.h"
#include "gui/palette/DirectPalette.h"
#include "themes/IFontRepository.h"
#include "services/clock/Clock.h"
#include "services/gamedata/IGameDataService.h"
#include "romBrowser/IRomBrowserController.h"
#include "romBrowser/FileInfoManager.h"
#include "romBrowser/FileType/FileType.h"
#include "romBrowser/FileType/FileIcon.h"
#include "romBrowser/FileType/InternalFileInfo.h"
#include "romBrowser/viewModels/RomBrowserViewModel.h"
#include "romBrowser/viewModels/RomBrowserItemViewModel.h"
#include "romBrowser/viewModels/MenuViewModel.h"
#include "romBrowser/viewModels/FileMenuViewModel.h"
#include "romBrowser/viewModels/GlobalSettingsViewModel.h"
#include "romBrowser/viewModels/RecentsViewModel.h"
#include "romBrowser/viewModels/StatisticsViewModel.h"
#include "romBrowser/viewModels/SavePickerViewModel.h"
#include "romBrowser/viewModels/DeleteConfirmViewModel.h"
#include "romBrowser/viewModels/CheatsViewModel.h"
#include "ClassicColors.h"
#include "ClassicBrowserView.h"

// Main engine background memory (VRAM A, 128 KB at 0x06000000). Below 0x5800 are the bottom
// sheet's tiles and maps (DialogPresenter).
#define PAGE_MAP_BASE       11                  // 0x5800
#define LIST_MAP_BASE       12                  // 0x6000
#define LIST_TILE_BASE      2                   // 0x08000, 1024 tiles
#define PAGE_TILE_BASE      4                   // 0x10000, 768 tiles
#define BG_VRAM             ((u8*)0x06000000)
#define PAGE_MAP            ((vu16*)(BG_VRAM + PAGE_MAP_BASE * 0x800))
#define LIST_MAP            ((vu16*)(BG_VRAM + LIST_MAP_BASE * 0x800))
#define LIST_TILES          ((vu32*)(BG_VRAM + LIST_TILE_BASE * 0x4000))
#define PAGE_TILES          ((u8*)(BG_VRAM + PAGE_TILE_BASE * 0x4000))
#define PAGE_SIZE           (32 * 24 * 32)

// the registers by address (the names differ between the libraries)
#define R_BG0CNT            (*(vu16*)0x04000008)
#define R_BG3CNT            (*(vu16*)0x0400000E)
#define R_BG0HOFS           (*(vu16*)0x04000010)
#define R_BG0VOFS           (*(vu16*)0x04000012)
#define R_BG3HOFS           (*(vu16*)0x0400001C)
#define R_BG3VOFS           (*(vu16*)0x0400001E)
#define R_WIN0H             (*(vu16*)0x04000040)
#define R_WIN1H             (*(vu16*)0x04000042)
#define R_WIN0V             (*(vu16*)0x04000044)
#define R_WIN1V             (*(vu16*)0x04000046)
#define R_WININ             (*(vu16*)0x04000048)
#define R_WINOUT            (*(vu16*)0x0400004A)
#define R_BLDCNT            (*(vu16*)0x04000050)
#define R_BLDALPHA          (*(vu16*)0x04000052)
// 16 colours, 256x256: priority, tile base (16 KB steps), map base (2 KB steps)
#define BGCNT(prio, tileBase, mapBase)  ((u16)((prio) | ((tileBase) << 2) | ((mapBase) << 8)))

// Background palette banks (the sheet uses 0 and 1)
#define BANK_PAGE           10
#define BANK_BARS           11
#define BANK_ROW            12
#define BANK_ROW_SELECTED   13
#define BANK_ROW_MARKED     14

// the list bank's ramps
#define ROW_NORMAL          1
#define ROW_SELECTED        6
#define ROW_MARKED          11

// Colour numbers in the page and bar banks
#define C_SHADE0            1                   // page: the gradient, 5 shades
#define C_GLOSS0            1                   // bars: the gloss, 4 shades from the top
#define C_EDGE              5
#define C_FG                6                   // page: frames; bars: the page colour (open tab)
#define C_TEXT0             7                   // 8 levels of text, 7 to 14
#define C_HI                15

#define LIST_X              2
// the list ends further left when the information panel is on (members, see the constructor)
#define LIST_WIDTH          (_listRight - LIST_X)
#define TEXT_X              22
#define TEXT_RIGHT          (_listRight - 4)
#define TRACK_X             (_listRight + 3)
#define PANEL_X             (_listRight + 10)
#define PANEL_ICON_Y        26

// SuperFW's push: the new list comes in 64 px from its side in 14 frames (cubic ease out), fading in
#define SLIDE_FRAMES        14
#define SLIDE_PX            64
// a message: a box on BG1 (tiles from 0x1C000, the map with the old list's, 0x6800)
#define TOAST_TILE_BASE     7
#define TOAST_Y             152
#define TOAST_X             24
#define TOAST_W             208

// a new folder or page pushes the old one out: the old list goes on BG1, copied there whole
// (tiles from 0x18000, map at 0x6800), and both move the width of the list
#define OLD_TILE_BASE       6
#define OLD_MAP_BASE        13
#define R_BG1CNT            (*(vu16*)0x0400000A)
#define R_BG1HOFS           (*(vu16*)0x04000014)
#define R_BG1VOFS           (*(vu16*)0x04000016)
#define TOAST_FRAMES        120

ClassicBrowserView* ClassicBrowserView::sToastSink = nullptr;
bool gClassicNoAnimations = false;

namespace
{
    // a row of 256 x 16 coverage and the words of its 64 tiles
    alignas(4) u8 sRowCoverage[256 * 16];
    alignas(4) u32 sRowTiles[64 * 8];
    alignas(4) u8 sLineCoverage[256 * 16];

    const u8 kBayer[4][4] =
    {
        { 0, 8, 2, 10 },
        { 12, 4, 14, 6 },
        { 3, 11, 1, 9 },
        { 15, 7, 13, 5 }
    };

    inline int Level(int coverage)
    {
        return (coverage + 1) >> 1; // 1..15 to 1..8
    }

    // each step goes 5/16 of the way, at least a pixel (16 sixteenths)
    inline int Glide(int value, int target)
    {
        if (gClassicNoAnimations)
            return target;
        int d = target - value;
        if (d == 0)
            return value;
        int step = d * 5 / 16;
        if (step == 0 || (step > -16 && step < 16))
            step = d > 0 ? std::min(d, 16) : std::max(d, -16);
        return value + step;
    }

    const char* PageName(BrowserPage page)
    {
        switch (page)
        {
            case BrowserPage::Favorites: return "收藏";
            case BrowserPage::NdsSd: return "NDS";
            case BrowserPage::GbaSd: return "GBA";
            case BrowserPage::GbaNor: return "NOR";
            default: return "";
        }
    }
}

ClassicBrowserView::ClassicBrowserView(IRomBrowserController* controller,
    const IThemeFileIconFactory* iconFactory, const IFontRepository* fontRepository)
    : _controller(controller), _iconFactory(iconFactory)
{
    // Fusion Pixel 12px, the Longge SC firmware's font, from /_pico/fonts/cjk.nft2; without it the
    // built-in font
    const nft2_header_t* pixel = nft2_getFallbackFont();
    _rowFont = pixel ? pixel : fontRepository->GetFont(FontType::Medium11);
    _barFont = _rowFont;
    _listRight = controller->IsInfoPanelEnabled() ? 178 : 246;
    const int line = classic::LineHeight(_rowFont);
    _rowH = std::clamp(line + 4, 10, 16);
    _visibleRows = (kListBottom - kListTop) / _rowH;
    _popupRowH = std::clamp(line + 3, 10, 18);
    _page = (u8*)memalign(32, PAGE_SIZE);
    if (_page)
        memset(_page, 0, PAGE_SIZE);
    sToastSink = this;
}

ClassicBrowserView::~ClassicBrowserView()
{
    if (sToastSink == this)
        sToastSink = nullptr;
    ResetSlots();
    free(_page);
    free(_win);
}

void ClassicBrowserView::InitVram(const VramContext& vramContext)
{
    auto objVram = vramContext.GetObjVramManager();
    if (!objVram)
        return;
    // the selection bar: 8 sprites of 32x16, then the thumb (8x8)
    _barVramOffset = objVram->Alloc(8 * 256);
    DrawBarShape((vu16*)objVram->GetVramAddress(_barVramOffset));
    _thumbVramOffset = objVram->Alloc(128);
    vu16* thumb = (vu16*)objVram->GetVramAddress(_thumbVramOffset);
    for (int y = 0; y < 8; y++)
    {
        // pixels 0..3 in colour 7, 4..7 clear
        thumb[y * 2] = 0x7777;
        thumb[y * 2 + 1] = 0;
    }
    for (auto& slot : _slots)
    {
        slot.iconVramOffset = objVram->Alloc(FILE_ICON_VRAM_SIZE);
        slot.iconVram = (vu16*)objVram->GetVramAddress(slot.iconVramOffset);
    }
}

void ClassicBrowserView::DrawBarShape(vu16* vram)
{
    // the firmware's selection bar: rounded ends, a light top line, two lighter quarters,
    // the colour, a darker quarter and a darker bottom line
    static const u8 kInset[4] = { 3, 2, 1, 1 };
    alignas(4) static u8 tiles[8 * 256];
    memset(tiles, 0, sizeof(tiles));
    const int h = _rowH;
    for (int y = 0; y < h; y++)
    {
        int color;
        if (y == 0)
            color = 1;
        else if (y == h - 1)
            color = 6;
        else
            color = 2 + (y - 1) * 4 / (h - 2);
        int inset = 0;
        if (y < 4)
            inset = kInset[y];
        else if (h - 1 - y < 4)
            inset = kInset[h - 1 - y];
        for (int x = inset; x < LIST_WIDTH - inset; x++)
        {
            int piece = x >> 5;
            int px = x & 31;
            int tile = (y >> 3) * 4 + (px >> 3);
            u8* byte = &tiles[piece * 256 + tile * 32 + (y & 7) * 4 + ((px & 7) >> 1)];
            if (px & 1)
                *byte = (*byte & 0x0F) | (color << 4);
            else
                *byte = (*byte & 0xF0) | color;
        }
    }
    memcpy((void*)vram, tiles, sizeof(tiles));
}

void ClassicBrowserView::ResetSlots()
{
    for (auto& slot : _slots)
    {
        slot.task.CancelTask();
        slot.generation++;
        u32 irqs = rtos_disableIrqs();
        FileIcon* pending = slot.pendingIcon;
        slot.pendingIcon = nullptr;
        rtos_restoreIrqs(irqs);
        delete pending;
        slot.icon.reset();
        slot.row = -1;
        slot.titleReady = false;
        slot.title[0] = 0;
        slot.dirty = false;
    }
}

void ClassicBrowserView::SetViewModel(const SharedPtr<RomBrowserViewModel>& viewModel)
{
    ResetSlots();
    _viewModel = viewModel;
    _count = viewModel.IsValid() ? (int)viewModel->GetFileInfoManager().GetItemCount() : 0;
    _selected = viewModel.IsValid() ? viewModel->GetSelectedItem() : 0;
    if (_selected < 0 || _selected >= _count)
        _selected = 0;
    if (viewModel.IsValid() && _count > 0)
        viewModel->SetSelectedItem(_selected);

    // the selected row about a third down, as the list keeps it
    int maxTop = std::max(0, _count - _visibleRows);
    _scrollTargetRow = std::clamp(_selected - _visibleRows / 3, 0, maxTop);
    _scrollFx = _scrollTargetRow * _rowH * 16;
    _barFx = _selected * _rowH * 16;
    _drawnSelected = -1;
    _marquee = 0;
    _marqueeUnits = 0;

    // which way it comes in: a later page or a deeper folder from the right. Only a page or a
    // folder that really changed is a push: the same folder read again (after a delete, a paste)
    // just takes its place
    BrowserPage page = _controller->GetPage();
    const TCHAR* path = _controller->GetCurrentPath();
    if (!path)
        path = "";
    const bool changed = page != _lastPage || strncmp(path, _lastPath, sizeof(_lastPath) - 1) != 0;
    gClassicNoAnimations = !_controller->IsAnimEnabled();
    if (_haveShown && changed && !gClassicNoAnimations)
    {
        // the new list comes in from its side while it fades in (nothing of the old one is kept)
        if (page != _lastPage)
            _slideDir = (int)page > (int)_lastPage ? 1 : -1;
        else
            _slideDir = strlen(path) >= strlen(_lastPath) ? 1 : -1;
        _slideFrame = 0;
    }
    _haveShown = true;
    _lastPage = page;
    strncpy(_lastPath, path, sizeof(_lastPath) - 1);
    _lastPath[sizeof(_lastPath) - 1] = 0;
    _pageKey = 0xFFFFFFFF;

    // clear the ring: every row is drawn again as it comes into view
    for (int i = 0; i < 32 * 32; i++)
        LIST_MAP[i] = (u16)(i | (BANK_ROW << 12));
    for (int i = 0; i < 1024 * 8; i++)
        LIST_TILES[i] = 0;
}

void ClassicBrowserView::ShowToast(const char* text)
{
    classic::Utf8To16(text, _toast, 64);
    _toastFrames = TOAST_FRAMES;
    _toastDraw = true;
    _pageKey = 0xFFFFFFFF;
}

void ClassicBrowserView::RenderRow(Slot& slot)
{
    const int row = slot.row;
    if (row < 0 || row >= _count || !_viewModel.IsValid())
        return;
    const auto& item = _viewModel->GetFileInfoManager().GetItem(row);
    // always the file's own name, whatever the type (a game's title is on the top screen)
    char16_t name[128];
    classic::Utf8To16(item.GetFileName(), name, 128);

    classic::Coverage cov { sRowCoverage, 256, 16 };
    cov.Clear();
    const int y = (_rowH - classic::LineHeight(_rowFont)) / 2;
    const int maxWidth = TEXT_RIGHT - TEXT_X;
    if (row == _selected && classic::Measure(_rowFont, name) > maxWidth)
    {
        // the selected name runs along when it is too long: name, a gap, name again
        // (a gap of six spaces, as SuperFW's)
        static const char16_t kGap[] = u"      ";
        int width = classic::Measure(_rowFont, name) + classic::Measure(_rowFont, kGap);
        int x = TEXT_X - (_marquee % width);
        classic::Draw(cov, _rowFont, name, x, y, TEXT_X, TEXT_RIGHT);
        classic::Draw(cov, _rowFont, name, x + width, y, TEXT_X, TEXT_RIGHT);
    }
    else
    {
        classic::DrawFit(cov, _rowFont, name, TEXT_X, y, maxWidth);
    }

    // into the ring line by line (a row need not start on a tile), coloured by its state
    int base = ROW_NORMAL;
    if (row == _selected)
        base = ROW_SELECTED;
    else if (_controller->GetMarkedCount() != 0 && _controller->IsMarked(item.GetFileName()))
        base = ROW_MARKED;
    for (int ly = 0; ly < _rowH && ly < 16; ly++)
    {
        const int ringLine = (row * _rowH + ly) & 255;
        vu32* dst = LIST_TILES + (ringLine >> 3) * 32 * 8 + (ringLine & 7);
        const u8* src = &sRowCoverage[ly * 256];
        for (int c = 0; c < 32; c++, src += 8)
        {
            u32 word = 0;
            for (int tx = 0; tx < 8; tx++)
                if (src[tx])
                    word |= (u32)(base + (src[tx] * 5 + 14) / 15 - 1) << (tx * 4);
            dst[c * 8] = word;
        }
    }
    slot.dirty = false;
}

void ClassicBrowserView::BindSlot(Slot& slot, int row)
{
    slot.task.CancelTask();
    slot.generation++;
    {
        u32 irqs = rtos_disableIrqs();
        FileIcon* pending = slot.pendingIcon;
        slot.pendingIcon = nullptr;
        slot.titleReady = false;
        rtos_restoreIrqs(irqs);
        delete pending;
    }
    const int oldRow = slot.row;
    slot.icon.reset();
    slot.title[0] = 0;
    slot.row = row;
    RenderRow(slot);

    // the icon and the game's title come from the card, on the io thread
    auto viewModel = _viewModel;
    auto iconFactory = _iconFactory;
    Slot* target = &slot;
    const u32 generation = slot.generation;
    slot.task = _controller->GetIoTaskQueue()->Enqueue(
        [viewModel, iconFactory, target, generation, row, oldRow] (const vu8& cancelRequested)
    {
        auto& manager = viewModel->GetFileInfoManager();
        if (oldRow >= 0 && oldRow < (int)manager.GetItemCount())
            manager.ReleaseFileInfo(oldRow);
        if (cancelRequested)
            return TaskResult<void>::Canceled();
        manager.LoadFileInfo(row);
        if (cancelRequested)
            return TaskResult<void>::Canceled();
        const auto& item = manager.GetItem(row);
        const InternalFileInfo* info = manager.GetInternalFileInfo(row);
        std::unique_ptr<FileIcon> icon = info ? info->CreateGameIcon() : nullptr;
        if (!icon)
            icon = item.GetFileType()->CreateFileIcon("", iconFactory);
        char16_t title[64];
        title[0] = 0;
        if (info)
        {
            const char16_t* gameTitle = info->GetGameTitle();
            if (gameTitle)
            {
                int n = 0;
                while (gameTitle[n] && gameTitle[n] != u'\n' && n < 63)
                {
                    title[n] = gameTitle[n];
                    n++;
                }
                title[n] = 0;
            }
        }
        if (icon)
        {
            icon->SetVramAddress(target->iconVram, target->iconVramOffset);
            icon->UploadGraphics();
        }
        u32 irqs = rtos_disableIrqs();
        if (!cancelRequested && target->generation == generation)
        {
            target->pendingIcon = icon.release();
            memcpy(target->pendingTitle, title, sizeof(title));
            target->titleReady = true;
        }
        rtos_restoreIrqs(irqs);
        return TaskResult<void>::Completed();
    });
}

void ClassicBrowserView::UpdateRows()
{
    if (!_viewModel.IsValid() || _count == 0)
        return;
    const int first = std::max(0, FirstRow() - 1);
    const int last = std::min(_count - 1, FirstRow() + _visibleRows + 1);
    for (int row = first; row <= last; row++)
    {
        Slot& slot = _slots[row & 15];
        if (slot.row != row)
            BindSlot(slot, row);
        // what the io thread found
        u32 irqs = rtos_disableIrqs();
        FileIcon* icon = slot.pendingIcon;
        slot.pendingIcon = nullptr;
        bool titleReady = slot.titleReady;
        slot.titleReady = false;
        if (titleReady)
            memcpy(slot.title, slot.pendingTitle, sizeof(slot.title));
        rtos_restoreIrqs(irqs);
        if (icon)
            slot.icon.reset(icon);
        if (slot.dirty)
            RenderRow(slot);
    }
}

void ClassicBrowserView::Select(int index, bool sound)
{
    if (_count == 0)
        return;
    index = std::clamp(index, 0, _count - 1);
    if (index == _selected)
        return;
    _selected = index;
    if (_viewModel.IsValid())
        _viewModel->SetSelectedItem(index);
    // the list keeps a row of room above and below the selection where it can
    int maxTop = std::max(0, _count - _visibleRows);
    if (_selected < _scrollTargetRow + 1)
        _scrollTargetRow = _selected - 1;
    else if (_selected > _scrollTargetRow + _visibleRows - 2)
        _scrollTargetRow = _selected - _visibleRows + 2;
    _scrollTargetRow = std::clamp(_scrollTargetRow, 0, maxTop);
    _marquee = 0;
    _marqueeUnits = 0;
    if (sound)
        KeySounds::Play(KeySounds::Sound::Move);
}

void ClassicBrowserView::Move(FocusMoveDirection direction)
{
    if (_popup != Popup::None)
    {
        if (WantedPopup() == _popup)
            PopupMove(direction);
        return;
    }
    switch (direction)
    {
        case FocusMoveDirection::Up:
            Select(_selected - 1, true);
            break;
        case FocusMoveDirection::Down:
            Select(_selected + 1, true);
            break;
        case FocusMoveDirection::Left:
            Select(_selected - (_visibleRows - 1), true);
            break;
        case FocusMoveDirection::Right:
            Select(_selected + (_visibleRows - 1), true);
            break;
    }
}

void ClassicBrowserView::Activate()
{
    if (_count == 0 || !_viewModel.IsValid())
        return;
    if (!_controller->IsMultiSelect())
    {
        // on the Supercard's card and its NOR everything runs in its firmware: ask first
        BrowserPage page = _controller->GetPage();
        if (page == BrowserPage::GbaSd || page == BrowserPage::GbaNor)
        {
            const FileInfo& file = _viewModel->GetFileInfoManager().GetItem(_selected);
            if (file.GetFileType()->GetClassification() != FileTypeClassification::Folder)
            {
                StringUtil::Copy(_gbaAskName, file.GetFileName(), sizeof(_gbaAskName));
                _gbaAskNor = page == BrowserPage::GbaNor;
                _gbaAsk = true;
                return;
            }
        }
    }
    _pressFlash = 7;
    RomBrowserItemViewModel item(_controller);
    item.SetIndex(_selected);
    item.Activate();
}

bool ClassicBrowserView::HandleInput(const InputProvider& inputProvider, FocusManager& focusManager)
{
    // a job has the screen: its window comes up on the next frame, the keys are not the list's meanwhile
    if (_popup == Popup::None && _controller->GetFileJob())
        return true;
    if (_popup != Popup::None)
        return WantedPopup() == _popup ? PopupInput(inputProvider) : true;
    if (inputProvider.Triggered(InputKey::A))
    {
        Activate();
        return true;
    }
    if (inputProvider.Triggered(InputKey::B))
    {
        _controller->NavigateUp();
        return true;
    }
    if (inputProvider.Triggered(InputKey::Y))
    {
        if (_count > 0)
            _controller->ShowMenu();
        return true;
    }
    if (inputProvider.Triggered(InputKey::X))
    {
        _xHeld = 1;
        return true;
    }
    // X: a tap marks a favorite, holding it marks the game completed
    if (_xHeld > 0)
    {
        if (inputProvider.Current(InputKey::X))
        {
            if (++_xHeld == 30 && _count > 0)
            {
                RomBrowserItemViewModel item(_controller);
                item.SetIndex(_selected);
                item.ToggleCompleted();
                _xHeld = -1;
            }
        }
        else
        {
            if (_count > 0)
            {
                RomBrowserItemViewModel item(_controller);
                item.SetIndex(_selected);
                item.ToggleFavorite();
            }
            _xHeld = 0;
        }
    }
    else if (_xHeld < 0 && !inputProvider.Current(InputKey::X))
    {
        _xHeld = 0;
    }
    return false;
}

void ClassicBrowserView::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    if (_popup == Popup::Job)
    {
        if (_jobKind == JobKind::Text && _popupAnim == 16)
            JobKeyboardTouch(touchPoint);
        return;
    }
    if (_popup != Popup::None)
        return;
    if (touchPoint.y < kListTop || touchPoint.y >= kListBottom || _count == 0)
        return;
    int row = ((_scrollFx >> 4) + touchPoint.y - kListTop) / _rowH;
    if (row < 0 || row >= _count)
        return;
    if (row == _selected)
        Activate();
    else
        Select(row, true);
}

void ClassicBrowserView::Update()
{
    gClassicNoAnimations = !_controller->IsAnimEnabled();
    UpdatePopup();
    // the controller may have moved the selection (a jump to a file, a delete)
    if (_viewModel.IsValid() && _count > 0)
    {
        int vmSelected = _viewModel->GetSelectedItem();
        if (vmSelected != _selected && vmSelected >= 0 && vmSelected < _count)
            Select(vmSelected, false);
    }

    _barFx = Glide(_barFx, _selected * _rowH * 16);
    _scrollFx = Glide(_scrollFx, _scrollTargetRow * _rowH * 16);

    if (_slideFrame >= 0)
    {
        // both lists move together, fast at first and settling (cubic ease out)
        // the animation speed stretches or shortens the push (6 is the default: 14 frames)
        static const u8 kAnimUnits[5] = { 2, 3, 6, 8, 12 };
        const int frames = std::max(2, SLIDE_FRAMES * 6 / kAnimUnits[std::min<int>(_controller->GetAnimSpeed(), 4)]);
        int r = frames - _slideFrame;
        int left = SLIDE_PX * r * r * r / (frames * frames * frames);
        _slideDx = _slideDir * left;
        _oldDx = 0;
        if (++_slideFrame > frames)
        {
            _slideFrame = -1;
            _slideDx = 0;
            _oldDx = 0;
        }
    }

    // the selected row: its bank, and the run of a long name
    if (_drawnSelected != _selected)
    {
        if (_drawnSelected >= 0 && _drawnSelected < _count)
        {
            Slot& old = _slots[_drawnSelected & 15];
            if (old.row == _drawnSelected)
                old.dirty = true; // drawn again without the run
        }
        if (_selected < _count)
        {
            Slot& now = _slots[_selected & 15];
            if (now.row == _selected)
                now.dirty = true;
        }
        _drawnSelected = _selected;
    }
    if (_count > 0)
    {
        Slot& slot = _slots[_selected & 15];
        if (slot.row == _selected && _viewModel.IsValid())
        {
            // SuperFW's marquee: units a frame by its animation speed (menu.c animspd_lut), a wait of 128 of them, then
            // a pixel for every 16; counted in real time so it is the same at 75 Hz
            static const u8 kAnimUnits[5] = { 2, 3, 6, 8, 12 };
            _marqueeUnits += (kAnimUnits[std::min<int>(_controller->GetAnimSpeed(), 4)] * 263 + FrameRate::Lines() / 2) / FrameRate::Lines();
            int px = _marqueeUnits > 128 ? (int)((_marqueeUnits - 128) >> 4) : 0;
            if (px != _marquee)
            {
                _marquee = px;
                slot.dirty = true;
            }
        }
    }

    u32 marks = _controller->GetMarkedCount() | (_controller->IsMultiSelect() ? 0x80000000u : 0);
    if (marks != _drawnMarks)
    {
        _drawnMarks = marks;
        for (auto& slot : _slots)
            if (slot.row >= 0)
                slot.dirty = true;
    }
    UpdateRows();

    if (_pressFlash > 0)
        _pressFlash--;
    // a message waits for a push to end, then slides up, stays and slides back down
    if (_toastFrames > 0 && _slideFrame < 0 && _popup == Popup::None)
        _toastFrames--;
    if (_toastDraw && _slideFrame < 0)
        DrawToast();
    UpdatePage();
}

void ClassicBrowserView::UpdatePage()
{
    // what the page shows: drawn again only when one of these changes
    Clock::Poll();
    Clock::Now now;
    int minute = Clock::Get(now) ? now.hour * 60 + now.minute : -1;
    u32 key = (u32)_controller->GetPage() | ((u32)_count << 4) | ((u32)(minute & 0x7FF) << 20);
    key ^= _controller->GetMarkedCount() * 2654435761u;
    key ^= (_controller->IsMultiSelect() ? 0x80000000u : 0);
    const TCHAR* path = _controller->GetCurrentPath();
    for (const TCHAR* p = path; p && *p; p++)
        key = key * 31 + (u8)*p;
    if (_listRight < 246 && _count > 0)
    {
        key = key * 31 + (u32)_selected;
        key = key * 31 + (_viewModel->GetFileInfoManager().IsFileInfoLoaded(_selected) ? 1 : 0);
    }
    if (key == _pageKey)
        return;
    _pageKey = key;
    _lastMinute = minute;
    DrawPage();
}

namespace
{
    inline void PagePixel(u8* page, int x, int y, int color)
    {
        u8* byte = page + ((y >> 3) * 32 + (x >> 3)) * 32 + (y & 7) * 4 + ((x & 7) >> 1);
        if (x & 1)
            *byte = (*byte & 0x0F) | (color << 4);
        else
            *byte = (*byte & 0xF0) | color;
    }

    void PageRect(u8* page, int x, int y, int w, int h, int color)
    {
        int x1 = std::min(256, x + w), y1 = std::min(192, y + h);
        for (int yy = std::max(0, y); yy < y1; yy++)
            for (int xx = std::max(0, x); xx < x1; xx++)
                PagePixel(page, xx, yy, color);
    }

    // the coverage strip onto the page at y, as the text ramp of the bank there
    void PageText(u8* page, int y)
    {
        for (int ty = 0; ty < 16; ty++)
        {
            int py = y + ty;
            if (py < 0 || py >= 192)
                continue;
            const u8* src = &sLineCoverage[ty * 256];
            for (int x = 0; x < 256; x++)
                if (src[x])
                    PagePixel(page, x, py, C_TEXT0 + Level(src[x]) - 1);
        }
    }

    // a glossy bar: the top bar's lines get lighter upwards, its edge is the last line; the
    // footer has the edge first
    void PageBar(u8* page, int y, bool edgeAtBottom)
    {
        for (int line = 0; line < 16; line++)
        {
            int color;
            if (edgeAtBottom)
                color = line == 15 ? C_EDGE : C_GLOSS0 + line * 4 / 15;
            else
                color = line == 0 ? C_EDGE : C_GLOSS0 + (line - 1) * 4 / 15;
            PageRect(page, 0, y + line, 256, 1, color);
        }
    }
}

namespace
{
    // SuperFW's table: the last letter of a game code is where it was released
    const char* GameRegion(char c)
    {
        switch (c)
        {
            case 'J': return "JPN";
            case 'E': return "USA";
            case 'P': case 'X': case 'Y': case 'Z': case 'V': case 'L': case 'M': return "EUR";
            case 'D': return "GER";
            case 'F': return "FRA";
            case 'S': return "ESP";
            case 'I': return "ITA";
            case 'K': return "KOR";
            case 'C': return "CHN";
            case 'T': return "TWN";
            case 'U': return "AUS";
            case 'H': return "NED";
            case 'A': return "ASI";
            case 'B': return "BRA";
            case 'N': return "CAN";
            case 'R': return "RUS";
            case 'W': return "SWE";
            case 'Q': return "DEN";
            case 'O': return "INT";
        }
        return "";
    }

    // /_pico/savelist.bin, the loader's own list: 8 bytes an entry, sorted by the game code (the first letter lowest):
    // code u32, kind u8 (0 none, 1 EEPROM, 2 flash, 3 NAND), size u8 (a power of two), 2 spare. Read once, when the first
    // panel is drawn.
    struct SaveListEntry
    {
        u32 gameCode;
        u8 kind;
        u8 sizeLog2;
        u8 spare[2];
    };
    static_assert(sizeof(SaveListEntry) == 8, "savelist entry");
    SaveListEntry* sSaveList = nullptr;
    u32 sSaveListCount = 0;
    bool sSaveListTried = false;

    void SaveKindText(const char* code, char* out, int size)
    {
        if (!sSaveListTried)
        {
            sSaveListTried = true;
            auto file = std::make_unique<FIL>();
            if (f_open(file.get(), "/_pico/savelist.bin", FA_OPEN_EXISTING | FA_READ) == FR_OK)
            {
                u32 count = f_size(file.get()) / sizeof(SaveListEntry);
                auto* list = (SaveListEntry*)malloc(count * sizeof(SaveListEntry));
                UINT read = 0;
                if (list && f_read(file.get(), list, count * sizeof(SaveListEntry), &read) == FR_OK && read == count * sizeof(SaveListEntry))
                {
                    sSaveList = list;
                    sSaveListCount = count;
                }
                else
                    free(list);
                f_close(file.get());
            }
        }
        const u32 key = (u8)code[0] | ((u8)code[1] << 8) | ((u8)code[2] << 16) | ((u32)(u8)code[3] << 24);
        const SaveListEntry* found = nullptr;
        u32 lo = 0, hi = sSaveListCount;
        while (lo < hi)
        {
            u32 mid = (lo + hi) / 2;
            if (sSaveList[mid].gameCode < key)
                lo = mid + 1;
            else
                hi = mid;
        }
        if (lo < sSaveListCount && sSaveList[lo].gameCode == key)
            found = &sSaveList[lo];
        if (!found)
        {
            StringUtil::Copy(out, "存档：未知", size);
            return;
        }
        static const char* const kKinds[] = { "无存档", "EEPROM", "FLASH", "NAND" };
        const u32 bytes = found->sizeLog2 ? (1u << found->sizeLog2) : 0;
        if (found->kind == 0 || bytes == 0)
            StringUtil::Copy(out, kKinds[found->kind < 4 ? found->kind : 0], size);
        else if (bytes >= 1024 * 1024)
            mini_snprintf(out, size, "%s %uMB", kKinds[found->kind < 4 ? found->kind : 0], (unsigned)(bytes >> 20));
        else
            mini_snprintf(out, size, "%s %uKB", kKinds[found->kind < 4 ? found->kind : 0], (unsigned)(bytes >> 10));
    }
}

void ClassicBrowserView::DrawPage()
{
    if (!_page)
        return;
    u8* page = _page;
    classic::Coverage line { sLineCoverage, 256, 16 };
    const int barTextY = (16 - classic::LineHeight(_barFont)) / 2;

    // the page: five shades from the page colour towards the bars, dithered
    for (int y = kListTop; y < kListBottom; y++)
    {
        int pos = (y - kListTop) * 4 * 16 / (kListBottom - kListTop);
        int shade = pos >> 4;
        int frac = pos & 15;
        for (int x = 0; x < 256; x++)
        {
            int s = shade + (frac > kBayer[y & 3][x & 3] ? 1 : 0);
            PagePixel(page, x, y, C_SHADE0 + std::min(s, 4));
        }
    }

    // the top bar: the folder tabs of the pages, then the path
    PageBar(page, 0, true);
    line.Clear();
    int x = 4;
    const BrowserPage current = _controller->GetPage();
    for (int i = 0; i < (int)BrowserPage::Count; i++)
    {
        BrowserPage p = (BrowserPage)i;
        if (!_controller->IsPageAvailable(p))
            continue;
        char16_t name[16];
        classic::Utf8To16(PageName(p), name, 16);
        int width = classic::Measure(_barFont, name) + 12;
        if (p == current)
        {
            // the open tab is the page's colour, its top corners rounded: a folder's tab
            PageRect(page, x + 2, 2, width - 4, 1, C_FG);
            PageRect(page, x + 1, 3, width - 2, 1, C_FG);
            PageRect(page, x, 4, width, 12, C_FG);
        }
        classic::Draw(line, _barFont, name, x + 6, barTextY);
        x += width + 2;
    }
    // the path, or what the page is
    char16_t info[128];
    info[0] = 0;
    {
        if (_controller->IsMultiSelect() || _controller->GetMarkedCount())
        {
            char text[48];
            mini_snprintf(text, sizeof(text), "已标记 %u", (unsigned)_controller->GetMarkedCount());
            classic::Utf8To16(text, info, 128);
        }
        else if (current == BrowserPage::NdsSd || current == BrowserPage::GbaSd)
        {
            const TCHAR* path = _controller->GetCurrentPath();
            const char* p = path ? path : "";
            const char* colon = strchr(p, ':');
            if (colon)
                p = colon + 1;
            classic::Utf8To16(p[0] ? p : "/", info, 128);
        }
    }
    if (info[0])
        classic::DrawFitEnd(line, _barFont, info, x + 6, barTextY, 252 - (x + 6));
    PageText(page, 0);

    // the scroll bar's track
    if (_count > _visibleRows)
        PageRect(page, TRACK_X, kListTop + 2, 4, kListBottom - kListTop - 4, C_FG);

    // an empty page: a folder and two lines, as the firmware has
    if (_count == 0)
    {
        const int cx = 128;
        PageRect(page, cx - 24, 52, 20, 8, C_FG);
        PageRect(page, cx - 24, 58, 48, 34, C_FG);
        PageRect(page, cx - 24, 70, 48, 22, C_HI);
        const char* first;
        const char* second;
        switch (current)
        {
            case BrowserPage::Favorites:
                first = "暂无收藏";
                second = "在游戏上按 X 可加入收藏";
                break;
            case BrowserPage::GbaNor:
                first = "NOR 中没有游戏";
                second = "请通过 GBA 卡的菜单写入 NOR";
                break;
            default:
                first = "空目录";
                second = "按 B 返回上一级";
                break;
        }
        line.Clear();
        char16_t text[64];
        classic::Utf8To16(first, text, 64);
        classic::Draw(line, _barFont, text, 128 - classic::Measure(_barFont, text) / 2, 0);
        PageText(page, 104);
        line.Clear();
        classic::Utf8To16(second, text, 64);
        classic::Draw(line, _barFont, text, 128 - classic::Measure(_barFont, text) / 2, 0);
        PageText(page, 124);
    }

    // the information panel: the icon (a sprite, see Draw) and SuperFW's three lines under it: the size and the play
    // time, the game code and its region, the kind of save
    if (_listRight < 246 && _count > 0 && _viewModel.IsValid())
    {
        const int px = PANEL_X, pw = 252 - PANEL_X;
        PageRect(page, px + 1, 20, pw - 2, 1, C_FG);
        PageRect(page, px + 1, 171, pw - 2, 1, C_FG);
        PageRect(page, px, 21, 1, 150, C_FG);
        PageRect(page, px + pw - 1, 21, 1, 150, C_FG);
        auto& manager = _viewModel->GetFileInfoManager();
        const auto& item = manager.GetItem(_selected);
        const int lineH = classic::LineHeight(_barFont) + 3;
        int y = PANEL_ICON_Y + 32 + 8;
        // a line with something at its left and, when there is a right one, something at its right edge
        auto panelLine = [&] (const char* left, const char* right)
        {
            char16_t text16[64];
            int rightWidth = 0;
            if (right && right[0])
            {
                classic::Utf8To16(right, text16, 64);
                rightWidth = classic::Measure(_barFont, text16);
                line.Clear();
                classic::Draw(line, _barFont, text16, px + pw - 3 - rightWidth, 0);
                PageText(page, y);
            }
            classic::Utf8To16(left, text16, 64);
            line.Clear();
            classic::DrawFit(line, _barFont, text16, px + 3, 0, pw - 6 - (rightWidth ? rightWidth + 3 : 0));
            PageText(page, y);
            y += lineH;
        };

        // 1: the size, the play time at the right
        char size[16];
        const u32 bytes = item.GetFileSize();
        if (item.GetFileType()->GetClassification() == FileTypeClassification::Folder)
            size[0] = 0;
        else if (bytes >= 1024 * 1024)
            mini_snprintf(size, sizeof(size), "%u.%uMB", (unsigned)(bytes >> 20), (unsigned)(((bytes & 0xFFFFF) * 10) >> 20));
        else
            mini_snprintf(size, sizeof(size), "%uKB", (unsigned)((bytes + 1023) >> 10));
        char played[16] = "";
        const IGameDataService* data = _controller->GetGameDataService();
        const auto* entry = data ? data->GetEntry(item.GetFileName()) : nullptr;
        if (entry && entry->playSeconds >= 60)
        {
            u32 minutes = entry->playSeconds / 60;
            mini_snprintf(played, sizeof(played), "%uh%02um", (unsigned)(minutes / 60), (unsigned)(minutes % 60));
        }
        if (size[0] || played[0])
            panelLine(size, played);

        // 2 and 3: a game's code with its region (the last letter of the code), and its kind of save
        char code[8] = "";
        if (manager.IsFileInfoLoaded(_selected))
        {
            const InternalFileInfo* info = manager.GetInternalFileInfo(_selected);
            const char* gameCode = info ? info->GetGameCode() : nullptr;
            if (gameCode)
            {
                int k = 0;
                while (k < 4 && gameCode[k] >= 0x20 && gameCode[k] < 0x7F)
                {
                    code[k] = gameCode[k];
                    k++;
                }
                code[k] = 0;
            }
        }
        if (code[0])
        {
            panelLine(code, GameRegion(code[3]));
            char save[24];
            SaveKindText(code, save, sizeof(save));
            panelLine(save, nullptr);
        }
    }

    // the footer: the keys on the left, the clock on the right; a message takes it over
    PageBar(page, kListBottom, false);
    line.Clear();
    {
        char16_t clock[8] = u"";
        Clock::Now now;
        if (Clock::Get(now))
        {
            char text[8];
            mini_snprintf(text, sizeof(text), "%02d:%02d", now.hour, now.minute);
            classic::Utf8To16(text, clock, 8);
        }
        int clockWidth = classic::Measure(_barFont, clock);
        classic::Draw(line, _barFont, clock, 252 - clockWidth, barTextY + 1);

        static const char* const kHints[] = { "A 打开", "B 返回", "X 收藏", "Y 菜单", "SELECT 文件", "START 设置" };
        static const char* const kMarkHints[] = { "A 标记", "SELECT 操作", "START 设置" };
        const bool marking = _controller->IsMultiSelect();
        const char* const* hints = marking ? kMarkHints : kHints;
        int hintCount = marking ? 3 : 6;
        // the hints that fit, dropped from the front (the firmware keeps the START part)
        int first = 0;
        char16_t hint[16];
        while (first < hintCount)
        {
            int width = 0;
            for (int i = first; i < hintCount; i++)
            {
                classic::Utf8To16(hints[i], hint, 16);
                width += classic::Measure(_barFont, hint) + 10;
            }
            if (width <= 252 - clockWidth - 12)
                break;
            first++;
        }
        int hx = 4;
        for (int i = first; i < hintCount; i++)
        {
            classic::Utf8To16(hints[i], hint, 16);
            hx = classic::Draw(line, _barFont, hint, hx, barTextY + 1) + 10;
        }
    }
    PageText(page, kListBottom);

    DC_FlushRange(_page, PAGE_SIZE);
    _pageUpload = true;
}

void ClassicBrowserView::UploadPalettes()
{
    const auto& t = classic::Current();
    const bool dark = classic::IsDark(t);
    vu16* pal = (vu16*)0x05000000;
    u16 shades[5];
    static const u8 kShadeMix[5] = { 0, 1, 2, 3, 5 };
    for (int i = 0; i < 5; i++)
        shades[i] = classic::Mix(t.bg, t.fg, kShadeMix[i]);
    const u16 mid = shades[2];

    vu16* page = pal + BANK_PAGE * 16;
    page[0] = shades[0];
    for (int i = 0; i < 5; i++)
        page[C_SHADE0 + i] = shades[i];
    page[C_FG] = t.fg;
    for (int i = 0; i < 8; i++)
        page[C_TEXT0 + i] = classic::Mix(mid, t.ft, (i + 1) * 2);
    page[C_HI] = t.hi;

    vu16* bars = pal + BANK_BARS * 16;
    bars[0] = t.fg;
    for (int i = 0; i < 4; i++)
        bars[C_GLOSS0 + i] = classic::Mix(t.fg, classic::kWhite, (3 - i) * (dark ? 1 : 3));
    bars[C_EDGE] = classic::Mix(t.fg, classic::kBlack, 3);
    bars[C_FG] = t.bg;
    for (int i = 0; i < 8; i++)
        bars[C_TEXT0 + i] = classic::Mix(t.fg, t.ft, (i + 1) * 2);
    bars[C_HI] = t.hi;

    vu16* row = pal + BANK_ROW * 16;
    vu16* selected = pal + BANK_ROW_SELECTED * 16;
    vu16* marked = pal + BANK_ROW_MARKED * 16;
    row[0] = selected[0] = marked[0] = mid;
    // one bank for the whole ring (rows of the font's height share tiles): 5 levels each of the
    // text on the page, on the selection bar and of a marked item
    for (int i = 0; i < 5; i++)
    {
        row[ROW_NORMAL + i] = classic::Mix(mid, t.ft, (i + 1) * 16 / 5);
        row[ROW_SELECTED + i] = classic::Mix(t.hiBlend, t.ft, (i + 1) * 16 / 5);
        row[ROW_MARKED + i] = classic::Mix(mid, t.hi, (i + 1) * 16 / 5);
    }
    (void)selected;
    (void)marked;
    _palettesSet = true;
}

void ClassicBrowserView::Draw(GraphicsContext& graphicsContext)
{
    const auto& t = classic::Current();
    auto& oamManager = graphicsContext.GetOamManager();
    const int scrollPx = _scrollFx >> 4;
    const int dx = _slideDx;

    // the icons, halved, in front of the text layer
    u32 oldPriority = graphicsContext.SetPriority(2);
    if (_viewModel.IsValid())
    {
        for (auto& slot : _slots)
        {
            if (slot.row < 0 || !slot.icon)
                continue;
            int y = kListTop + slot.row * _rowH - scrollPx;
            if (y < kListTop - 4 || y > kListBottom - _rowH + 4)
                continue;
            slot.icon->SetPosition(4 - 8 + dx, y - 8);
            auto before = oamManager.PeekOams();
            slot.icon->Draw(graphicsContext, Rgb<8, 8, 8>(0, 0, 0));
            auto after = oamManager.PeekOams();
            OamScaler::HalveRange(oamManager, after, before, Point(4 + 8 + dx, y + 8));
        }
    }

    // the selected item's icon at full size in the information panel
    if (_listRight < 246 && _count > 0 && _popup == Popup::None && _slideFrame < 0)
    {
        Slot& slot = _slots[_selected & 15];
        if (slot.row == _selected && slot.icon)
        {
            slot.icon->SetPosition(PANEL_X + (252 - PANEL_X) / 2 - 16, PANEL_ICON_Y);
            slot.icon->Draw(graphicsContext, Rgb<8, 8, 8>(0, 0, 0));
        }
    }

    // the scroll bar's thumb
    u16 barColors[16] = { 0 };
    const u16 sel = _pressFlash > 0 ? t.hi : t.hiBlend;
    barColors[1] = classic::Mix(sel, classic::kWhite, 8);
    barColors[2] = classic::Mix(sel, classic::kWhite, 4);
    barColors[3] = classic::Mix(sel, classic::kWhite, 2);
    barColors[4] = sel;
    barColors[5] = classic::Mix(sel, classic::kBlack, 2);
    barColors[6] = classic::Mix(sel, classic::kBlack, 4);
    barColors[7] = classic::Mix(t.hiBlend, classic::kBlack, 1);
    // (during a push the thumb waits: the sprites are cut to the two lists' areas by the windows)
    if (_count > _visibleRows && _slideFrame < 0)
    {
        const int track = kListBottom - kListTop - 4;
        int thumb = std::max(8, track * _visibleRows / _count);
        int maxScroll = (_count - _visibleRows) * _rowH;
        int y = kListTop + 2 + (track - thumb) * std::clamp(scrollPx, 0, maxScroll) / maxScroll;
        int pieces = (thumb + 7) / 8;
        u32 rowPal = graphicsContext.GetPaletteManager().AllocRow(DirectPalette(barColors), y, y + thumb);
        auto oams = oamManager.AllocOams(pieces);
        for (int i = 0; i < pieces; i++)
        {
            int py = std::min(y + i * 8, y + thumb - 8);
            OamBuilder::OamWithSize<8, 8>(TRACK_X, py, _thumbVramOffset >> 7)
                .WithPalette16(rowPal).WithPriority(2).Build(oams[i]);
        }
    }

    // the selection bar, under the text
    if (_count > 0)
    {
        int y = kListTop + (_barFx >> 4) - scrollPx;
        y = std::clamp(y, kListTop, kListBottom - _rowH);
        u32 rowPal = graphicsContext.GetPaletteManager().AllocRow(DirectPalette(barColors), y, y + _rowH);
        auto oams = oamManager.AllocOams(8);
        for (int i = 0; i < 8; i++)
        {
            OamBuilder::OamWithSize<32, 16>(LIST_X + i * 32 + dx, y, (_barVramOffset + i * 256) >> 7)
                .WithPalette16(rowPal).WithPriority(3).Build(oams[i]);
        }
    }
    graphicsContext.SetPriority(oldPriority);
}

void ClassicBrowserView::VBlank()
{
    if (!_palettesSet)
        UploadPalettes();
    if (_pageUpload && _page)
    {
        dma_ntrCopy32(3, _page, PAGE_TILES, PAGE_SIZE);
        // the map: 32 x 24 tiles, the bars in their bank, the page in its own
        for (int ty = 0; ty < 32; ty++)
        {
            int bank = (ty < 2 || ty >= 22) ? BANK_BARS : BANK_PAGE;
            for (int tx = 0; tx < 32; tx++)
                PAGE_MAP[ty * 32 + tx] = ty < 24 ? (u16)((ty * 32 + tx) | (bank << 12)) : 0;
        }
        _pageUpload = false;
    }

    R_BG3CNT = BGCNT(3, PAGE_TILE_BASE, PAGE_MAP_BASE);
    R_BG3HOFS = 0;
    R_BG3VOFS = 0;
    R_BG0CNT = BGCNT(2, LIST_TILE_BASE, LIST_MAP_BASE);
    R_BG0HOFS = (u16)(-_slideDx);
    R_BG0VOFS = (u16)(((_scrollFx >> 4) - kListTop) & 255);

    // DISPCNT: window 0, and window 1 while a window of START, SELECT or Y is up
    vu32& dispcnt = *(vu32*)0x04000000;
    // BG2, the old bottom sheets' scrim, stays off: with the windows' darkening it would be an
    // opaque black over the page (the old sheets are gone)
    if (dispcnt & 0x0F00)
        dispcnt = ((dispcnt | 0x2000 | 0x0200) & ~0x0400u) & ~(_popup != Popup::None ? 0 : 0x4000);
    if (_popup != Popup::None)
    {
        dispcnt |= 0x4000;
        PopupRegisters();
        _blendRestore = true;
        return;
    }
    PopupRegisters(); // gives BG1 back to the bottom sheets

    // the list only inside its area; outside it everything else, with the effects
    R_WIN0V = (kListTop << 8) | kListBottom;
    R_WININ = 0x3F;
    if (_slideFrame < 0 && _toastFrames > 0 && _toastReady)
    {
        // the message box on BG1, in front, sliding (SuperFW's toast: 8 frames in, 8 out)
        const int shown = TOAST_FRAMES - _toastFrames;
        int off = 0;
        if (shown < 8)
            off = (8 - shown) * 6;
        else if (_toastFrames < 8)
            off = (8 - _toastFrames) * 6;
        R_BG1CNT = BGCNT(0, TOAST_TILE_BASE, OLD_MAP_BASE);
        R_BG1HOFS = 0;
        R_BG1VOFS = (u16)(-off);
        vu16* pal = (vu16*)0x05000000 + 9 * 16;
        const auto& t = classic::Current();
        pal[1] = t.hi;
        pal[2] = classic::Mix(t.hi, classic::kWhite, 5);
        for (int i = 0; i < 4; i++)
            pal[9 + i] = classic::Mix(t.hi, t.ft, (i + 1) * 4);
    }
    if (_slideFrame >= 0)
    {
        // the push: the new list in window 0 only (a layer is 256 wide and wraps, so it is cut to where
        // its own content is), nothing of it or of the sprites anywhere else; it fades in (below)
        int lo = std::max(0, _slideDx);
        int hi = std::min(_listRight + 2, _slideDx + _listRight + 2);
        R_WIN0H = lo < hi ? (u16)((lo << 8) | hi) : (u16)((255 << 8) | 255);
        R_WININ = 0x3F;
        R_WINOUT = 0x2C;
    }
    else
    {
        R_WIN0H = (0 << 8) | 255;
        R_WINOUT = 0x3E;
    }

    if (_slideFrame >= 0)
    {
        // the list fades in: SuperFW's eva = 16 - min(|dx| * 16 / 64, 12), BG0 over the page and the backdrop
        const int eva = 16 - std::min(std::abs(_slideDx) * 16 / SLIDE_PX, 12);
        R_BLDCNT = 0x2841;
        R_BLDALPHA = (u16)(eva | ((16 - eva) << 8));
        *(vu16*)0x04000054 = 0;
        _blendRestore = true;
    }
    else if (_blendRestore)
    {
        // the bottom sheet's scrim (BG2) over everything else, see DialogPresenter
        R_BLDCNT = 0x3944;
        R_BLDALPHA = 16 << 8;
        *(vu16*)0x04000054 = 0;
        _blendRestore = false;
    }
}

void ClassicBrowserView::DrawToast()
{
    // the box: the highlight colour, rounded, the text centred in its light ramp (window bank 9)
    alignas(4) static u8 tiles[(TOAST_W / 8) * 2 * 32];
    memset(tiles, 0, sizeof(tiles));
    const int tw = TOAST_W / 8;
    auto pixel = [&] (int x, int y, int color)
    {
        u8* b = tiles + ((y >> 3) * tw + (x >> 3)) * 32 + (y & 7) * 4 + ((x & 7) >> 1);
        *b = (x & 1) ? ((*b & 0x0F) | (color << 4)) : ((*b & 0xF0) | color);
    };
    for (int y = 0; y < 16; y++)
    {
        int inset = (y == 0 || y == 15) ? 2 : ((y == 1 || y == 14) ? 1 : 0);
        for (int x = inset; x < TOAST_W - inset; x++)
            pixel(x, y, y == 0 ? 2 : 1);
    }
    classic::Coverage cov { sLineCoverage, 256, 16 };
    cov.Clear();
    int w = classic::Measure(_barFont, _toast);
    classic::Draw(cov, _barFont, _toast, std::max(4, (TOAST_W - w) / 2), (16 - classic::LineHeight(_barFont)) / 2);
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < TOAST_W; x++)
        {
            int c = sLineCoverage[y * 256 + x];
            if (c)
                pixel(x, y, 9 + ((c + 3) >> 2) - 1);
        }
    // tiles from 1 (0 stays clear), the box at its row in an otherwise empty map
    vu32* dst = (vu32*)(0x06000000 + TOAST_TILE_BASE * 0x4000);
    for (int i = 0; i < 8; i++)
        dst[i] = 0;
    memcpy((void*)(dst + 8), tiles, sizeof(tiles));
    vu16* map = (vu16*)(0x06000000 + OLD_MAP_BASE * 0x800);
    for (int i = 0; i < 32 * 32; i++)
        map[i] = 0;
    for (int ty = 0; ty < 2; ty++)
        for (int tx = 0; tx < tw; tx++)
            map[(TOAST_Y / 8 + ty) * 32 + TOAST_X / 8 + tx] = (u16)((1 + ty * tw + tx) | (9 << 12));
    _toastDraw = false;
    _toastReady = true;
}
