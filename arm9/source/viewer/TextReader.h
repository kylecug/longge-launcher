#pragma once
#include "common.h"
#include <vector>
#include "TextSource.h"
#include "ViewerScreen.h"
#include "ViewerInput.h"
#include "ViewerMenu.h"

/// The .txt reader: a page on each screen, turned with a slide, chapters found while the
/// book is laid out, bookmarks, a remembered place per book, automatic page turns and
/// reading with the console held like a book.
class TextReader
{
public:
    TextReader(ViewerScreen& top, ViewerScreen& bottom, ViewerInput& input)
        : _top(top), _bottom(bottom), _input(input) { }

    bool Open(const char* path);
    /// One frame. Returns false when the reader closes.
    bool Update();
    /// Writes the layer registers; call right after the vertical blank.
    void Apply();
    void Close();

private:
    struct Line
    {
        u32 start;
        u32 end;
        bool heading;
    };

    struct Chapter
    {
        u32 offset;
        u32 page;
        char16_t title[30];
    };

    struct Settings
    {
        u8 rotation = 0;   // ViewerScreen::Rotation
        u8 spacing = 1;    // compact, normal, loose
        u8 theme = 1;      // the firmware's eight page colours (night), then the interface's
        u8 autoTurn = 0;   // off, 5, 10, 20, 30 seconds a page
        u8 full = 0;       // full screen: no footer
    };

    enum class MenuKind { None, Root, Chapters, Bookmarks };

    // layout
    void ConfigureLayout();
    u32 Layout(TextSource& src, u32 pos, Line* lines, int& count, bool probe, u32 pageIndex);
    bool PrecededByNewline(TextSource& src, u32 pos);
    bool ProbeChapter(TextSource& src, u32 start, u32 end, u32 pageIndex);
    void ResetIndex();
    void IndexStep(int pages);
    bool EnsurePage(u32 page);
    bool EnsureOffset(u32 offset);
    u32 PageOfOffset(u32 offset) const;
    int ChapterOfPage(u32 page) const;
    void ShowProgress(const char* text, int percent);

    // drawing
    void ApplyTheme();
    void RenderPage(const vgfx::Canvas8& canvas, u32 page, bool first);
    void RenderFooter(const vgfx::Canvas8& canvas, u32 page, bool first);
    void RenderEnd(const vgfx::Canvas8& canvas);
    void RenderSpread(bool toBack);
    void RenderLines(const vgfx::Canvas8& canvas, u32 start, u32 page, bool first);
    // turned right or upside down, the touch screen comes first
    ViewerScreen& FirstScreen() { return _settings.rotation >= 2 ? _bottom : _top; }
    ViewerScreen& SecondScreen() { return _settings.rotation >= 2 ? _top : _bottom; }

    // turning
    void Turn(int direction);
    /// Up and Down: the text glides a line at a time, the two screens one flow.
    void ScrollLines(int direction);

    // smooth scrolling: each screen is a 256 row ring the hardware scrolls; a line is drawn
    // into a ring only when it is about to come into view
    struct FlowLine
    {
        u32 start;
        u32 end;
    };
    void EnterSmooth();
    /// Back to a still page, at the line nearest the top.
    void ExitSmooth();
    void SmoothFrame();
    void SmoothStep(int direction);
    bool GenForward();
    bool GenBack();
    void DrawFlowLine(int screen, int n);
    void DrawOverlay();
    void DrawLineText(const vgfx::Canvas8& canvas, u32 start, u32 end, int y, bool heading);
    bool IsHeadingAt(u32 start) const;
    const FlowLine& Flow(int n) const { return _fl[n & 63]; }
    /// The start of the line before the one starting at \p start.
    u32 PrevLineStart(u32 start);
    /// Where the first screen's text starts now: its page, or the line it was scrolled to.
    u32 CurrentOffset() const;
    void JumpToPage(u32 page);
    void FinishSlide();

    // menus
    void OpenMenu(MenuKind kind);
    void CloseMenu();
    void HandleMenu();
    void ActivateRoot(int row, int delta);
    void Toast(const char* text);
    static void RootRow(void* ctx, int index, char* label, u32 labelSize, char* value, u32 valueSize);
    static void ChapterRow(void* ctx, int index, char* label, u32 labelSize, char* value, u32 valueSize);
    static void BookmarkRow(void* ctx, int index, char* label, u32 labelSize, char* value, u32 valueSize);

    // files
    void LoadSettings();
    void SaveSettings();
    void LoadBook();
    void SaveBook();
    void ApplyEncoding();
    void Relayout();
    void Rotate(int rotation);
    void SyncIndex();
    void FinishSync();
    void SaveAsUtf8();

    ViewerScreen& _top;
    ViewerScreen& _bottom;
    ViewerInput& _input;
    ViewerMenu _menu;

    TextSource _renderSource;
    TextSource _indexSource;
    char _path[256] = {};
    char _title[128] = {};
    char _bookFile[300] = {};
    TextEncoding _detected = TextEncoding::Utf8;
    u8 _encodingChoice = 0; // 0 auto, then utf8, gbk, utf16le, utf16be

    Settings _settings;
    int _width = 232;
    int _lines = 9;
    int _lineHeight = 18;
    int _marginX = 12;
    int _textTop = 8;

    std::vector<u32> _pages;
    std::vector<Chapter> _chapters;
    u32 _indexPos = 0;
    bool _indexDone = false;
    // after a quarter turn the page is shown at once, from where it was, and the page numbers follow
    // when the layout of the book has caught up to that place
    bool _syncPending = false;
    u32 _syncOffset = 0;
    Line _lineBuf[24];

    u32 _page = 0;            // page on the first screen
    /// Scrolled by lines: the first screen starts at _scrollStart, not at its page.
    bool _scrolled = false;
    u32 _scrollStart = 0;
    u32 _savedOffset = 0;
    bool _dirtyPosition = false;

    bool _smooth = false;
    FlowLine _fl[64];
    int _flowC = 0;          // the line at the top of the first screen
    int _flLo = 0, _flHi = -1;
    u32 _flNextPos = 0;      // where the line after _flHi starts
    bool _flLastBlank = true;
    bool _flEof = false;     // _flHi is the last line of the book
    bool _flBof = false;     // _flLo is the first
    bool _flFirstKnown = false;
    int _flFirstIdx = 0;
    int _posFx = 0;          // scroll position in 1/256 pixel, line n at n * lineHeight
    int _targetFx = 0;
    int _autoAcc = 0;
    u32 _flPage = 0;
    bool _layoutLastBlank = true;
    int _layoutInAtPara = -1;     // -1: look at the text before the position
    bool _layoutOutAtPara = false; // where the last Layout left off: in a paragraph's end
    bool _flAtPara = true;
    int _idleFrames = 0;
    std::vector<u32> _bookmarks;

    // slide
    int _slideFrame = -1;
    int _slideDir = 0;
    static constexpr int kSlideFrames = 12;

    // menu
    MenuKind _menuKind = MenuKind::None;
    int _menuAnim = 0;        // 0 hidden .. 10 shown
    bool _menuClosing = false;
    int _gotoPercent = 0;
    int _toastFrames = 0;
    char _toastText[64] = {};

    int _autoFrames = 0;
    int _lastMinute = -1;
    bool _exit = false;
    bool _zh = true;
};
