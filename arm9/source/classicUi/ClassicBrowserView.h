#pragma once
#include <memory>
#include "core/SharedPtr.h"
#include "core/task/TaskQueue.h"
#include "gui/views/View.h"
#include "romBrowser/BrowserPage.h"
#include "ClassicText.h"
#include "fileOps/FileJob.h"

class IRomBrowserController;
class RomBrowserViewModel;
class IThemeFileIconFactory;
class IFontRepository;
class FileIcon;
class MenuViewModel;
class FileMenuViewModel;
class GlobalSettingsViewModel;
class RecentsViewModel;
class StatisticsViewModel;
class SavePickerViewModel;
class DeleteConfirmViewModel;
class CheatsViewModel;

/// @brief The main screen in the style of the Longge SC firmware's classic menu: a glossy bar
///        with folder tabs for the pages and the path, the list, and a glossy footer with the
///        keys and the clock.
///
/// The screen is two 4bpp tile backgrounds and a few sprites, so moving costs almost nothing:
/// - BG3 (priority 3) is the page: bars, tabs, the page gradient, the footer. It is drawn into a
///   buffer only when something on it changes, and copied in the vertical blank.
/// - BG0 (priority 2) is the list: a ring of 256 lines that the hardware scrolls (BG0VOFS), each
///   row 16 lines, drawn once when it comes into view. Window 0 keeps it inside the list area.
/// - Sprites: the selection bar (priority 3, under the text, with the firmware's gloss shades),
///   the file icons (16x16, the 32x32 icons halved) and the scroll bar's thumb.
/// Moves glide the way the firmware's do: each frame goes 5/16 of what is left. A new folder or
/// page slides in 64 px with a cubic ease and fades in over the page.
/// @brief The animations are off (the setting): the bar, the list and the windows go straight to where they are going.
extern bool gClassicNoAnimations;

class ClassicBrowserView : public View
{
    SHARED_ONLY(ClassicBrowserView)

public:
    ~ClassicBrowserView() override;

    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    void VBlank() override;

    Rectangle GetBounds() const override { return Rectangle(0, 0, 256, 192); }

    bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
    void HandlePenDown(const Point& touchPoint, FocusManager& focusManager) override;

    /// @brief D-pad presses, handed down by the parent (the focus never leaves this view).
    void Move(FocusMoveDirection direction);

    /// @brief The browser has a new folder or page to show.
    void SetViewModel(const SharedPtr<RomBrowserViewModel>& viewModel);

    /// @brief Shows a message in the footer for two seconds (the launcher's toasts).
    void ShowToast(const char* text);

    /// @brief The view that shows toasts now, if any.
    static ClassicBrowserView* sToastSink;

    static constexpr int kBarHeight = 16;
    static constexpr int kListTop = 16;
    static constexpr int kListBottom = 176;

private:
    // ---- the windows of START, SELECT and Y (ClassicPopup.cpp)
    enum class Popup { None, Settings, Files, Game, Recents, Favorites, Statistics, About, Saves, Delete, Cheats, GbaLaunch, Loading, Job };

    struct Entry
    {
        const char* label = "";
        char value[24] = "";
        char labelText[96] = "";
        bool enabled = true;
    };

    // the question A on the Supercard's card or its NOR asks: run it in the firmware there?
    bool _gbaAsk = false;
    bool _gbaAskNor = false;
    char _gbaAskName[96] = "";

    // ---- the windows of a job: a file action or a tool for the cart in the GBA slot (FileJob). A job asks
    // through them, and shows its progress; the rows are copied here when a dialog comes up
    u32 _jobGen = 0xFFFFFFFFu;
    JobKind _jobKind = JobKind::None;
    char _jobTitle[64] = "";
    char _jobRows[10][96];
    bool _jobButton[10] = {};
    int _jobRowCount = 0;
    int _jobFirstButton = 0;
    bool _jobCancellable = false;
    u32 _jobShownKey = 0;
    char _jobEdit[256] = "";
    int _jobEditMax = 0;
    int _kbRow = 1;
    int _kbCol = 0;
    bool _kbShift = false;
    void LoadJobDialog();
    void AddJobText(const char* text, int maxRows);
    void AddJobButton(const char* label);
    bool JobCurrent(const FileJob* job) const;
    bool JobInput(const InputProvider& inputProvider);
    void JobKeyboardMove(FocusMoveDirection direction);
    void JobKeyboardPress(FileJob* job, int row, int col);
    void JobKeyboardTouch(const Point& touchPoint);
    void UpdateJobPopup();

    Popup _popup = Popup::None;
    Popup _popupDrawn = Popup::None;
    int _popupTab = 0;
    int _popupSel = 0;
    int _popupTop = 0;
    int _popupSelFx = 0;
    int _popupAnim = 0;                     // 0 closed .. 16 open
    int _paneFrame = -1;                    // the slide of a new tab's rows
    int _paneDir = 0;
    int _paneDx = 0;
    bool _popupUpload = false;
    bool _popupMapDirty = false;
    u8* _win = nullptr;
    int _winX = 40, _winY = 24, _winW = 208, _winH = 152;
    std::unique_ptr<MenuViewModel> _menuViewModel;
    std::unique_ptr<FileMenuViewModel> _fileMenuViewModel;
    std::unique_ptr<GlobalSettingsViewModel> _settingsViewModel;
    std::unique_ptr<RecentsViewModel> _recentsViewModel;
    std::unique_ptr<StatisticsViewModel> _statisticsViewModel;
    std::unique_ptr<SavePickerViewModel> _savesViewModel;
    std::unique_ptr<DeleteConfirmViewModel> _deleteViewModel;
    SharedPtr<CheatsViewModel> _cheatsViewModel;
    int _cheatsShownState = -1;
    void ResetPopupModels();

    Popup WantedPopup() const;
    void UpdatePopup();
    void OpenPopup(Popup popup);
    int PopupTabCount() const;
    const char* PopupTabName(int tab) const;
    const char* PopupTitle() const;
    int PopupEntryCount() const;
    void GetPopupEntry(int index, Entry& entry) const;
    bool GetMorePopupEntry(int index, Entry& entry) const;
    bool ActivateMorePopupEntry(int index);
    void ActivatePopupEntry(int index, int delta);
    void ClosePopup();
    bool PopupInput(const InputProvider& inputProvider);
    void PopupMove(FocusMoveDirection direction);
    void DrawPopup();
    void PopupRegisters();

    struct Slot
    {
        int row = -1;                       // the list row drawn in this slot of the ring
        bool dirty = false;                 // drawn again in the next update
        std::unique_ptr<FileIcon> icon;
        FileIcon* volatile pendingIcon = nullptr;
        volatile bool titleReady = false;
        char16_t pendingTitle[64];
        char16_t title[64];                 // the game's title, else empty (the file name is used)
        QueueTask<void> task;
        vu16* iconVram = nullptr;
        u32 iconVramOffset = 0;
        u32 generation = 0;
    };

    IRomBrowserController* _controller;
    const IThemeFileIconFactory* _iconFactory;
    const nft2_header_t* _rowFont;
    const nft2_header_t* _barFont;
    // the layout follows the font: a row is its height and 4, as many rows as fit
    int _rowH = 16;
    int _listRight = 246;
    int _visibleRows = 10;
    int _popupRowH = 15;
    u32 _drawnMarks = 0;
    SharedPtr<RomBrowserViewModel> _viewModel;
    int _count = 0;

    // list state, positions in 1/16 pixel
    int _selected = 0;
    int _barFx = 0;
    int _scrollFx = 0;
    int _scrollTargetRow = 0;
    int _drawnSelected = -1;
    int _pressFlash = 0;
    int _marquee = 0;       // pixels the selected name has run
    u32 _marqueeUnits = 0;  // SuperFW's animation units: it waits 128, then a pixel every 16
    int _xHeld = 0;

    // the slide of a new folder or page
    int _slideFrame = -1;
    int _slideDir = 0;
    int _slideDx = 0;
    int _oldDx = 0;
    u16 _oldVofs = 0;
    BrowserPage _lastPage = BrowserPage::NdsSd;
    char _lastPath[260] = "";
    int _oldBarY = -1; // where the old list's selection bar was (-1: none)
    bool _haveShown = false;

    Slot _slots[16];

    // the page (BG3): 768 tiles of 4bpp
    u8* _page = nullptr;
    bool _pageUpload = false;
    u32 _pageKey = 0xFFFFFFFF;
    char _pageText[160] = "";
    char16_t _toast[64] = u"";
    int _toastFrames = 0;
    bool _toastDraw = false;
    bool _toastReady = false;
    void DrawToast();
    int _lastMinute = -1;

    // sprites
    u32 _barVramOffset = 0;
    u32 _thumbVramOffset = 0;
    bool _palettesSet = false;
    bool _blendRestore = false;

    ClassicBrowserView(IRomBrowserController* controller, const IThemeFileIconFactory* iconFactory,
        const IFontRepository* fontRepository);

    void ResetSlots();
    void BindSlot(Slot& slot, int row);
    void RenderRow(Slot& slot);
    void UpdateRows();
    void Select(int index, bool sound);
    void Activate();
    void UpdatePage();
    void DrawPage();
    void UploadPalettes();
    void DrawBarShape(vu16* vram);
    int FirstRow() const { return (_scrollFx >> 4) / _rowH; }
};
