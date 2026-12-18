#pragma once
#include "common.h"
#include <vector>
#include "TextSource.h"
#include "ViewerScreen.h"
#include "ViewerInput.h"
#include "ViewerMenu.h"

/// The .txt reader, built as SuperFW's is: no pages and no layout of the whole book. The text is a flow of lines
/// around the reading place (a ring of lines, made as it scrolls); a page turn glides two screens' worth of lines;
/// the footer tells a percentage and the chapter; the chapters are looked for in the background; a setting that
/// changes the lines (width, spacing, encoding) makes the flow again from the line the text is at, at once. Bookmarks,
/// a remembered place per book, automatic scrolling and reading with the console held like a book.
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
        char16_t title[30];
    };

    struct Settings
    {
        u8 rotation = 0;   // ViewerScreen::Rotation
        u8 spacing = 1;    // compact, normal, loose
        u8 theme = 1;      // the firmware's eight page colours (night), then the interface's
        u8 autoTurn = 0;   // off, 5, 10, 20, 30 seconds a page
        u8 full = 0;       // full screen: no footer
        u8 hz75 = 1;       // the screens at 75 Hz
        u8 screens = 0;    // both screens, the top one only, the bottom one only (the other is switched off)
    };

    enum class MenuKind { None, Root, Chapters, Bookmarks };

    // layout
    void ConfigureLayout();
    u32 Layout(TextSource& src, u32 pos, Line* lines, int& count);
    bool PrecededByNewline(TextSource& src, u32 pos);
    bool ProbeChapter(TextSource& src, u32 start, u32 end);
    void ResetChapters();
    void ScanChapters(int paragraphs);
    int ChapterOfOffset(u32 offset) const;
    void ShowProgress(const char* text, int percent);
    u32 CharStep() const;
    u32 ParagraphStart(u32 pos);
    u32 LineBefore(u32 from, u32 limit);
    u32 AlignToLine(u32 offset);

    // drawing
    void ApplyTheme();
    void ApplyRefresh();
    void RenderFooter(const vgfx::Canvas8& canvas, u32 offset, bool first);
    // turned right or upside down, the touch screen comes first
    // one screen only: the main engine, which has the menu's layer; it is shown on the screen the reader picked
    ViewerScreen& FirstScreen() { return _screens == 1 ? _bottom : (_settings.rotation >= 2 ? _bottom : _top); }
    ViewerScreen& SecondScreen() { return _settings.rotation >= 2 ? _top : _bottom; }
    /// How many screens show the text (1 or 2), and whether the touch screen is the one that is lit.
    int _screens = 2;
    bool TouchLit() const { return _settings.screens != 1; }
    /// A runs and stops the automatic scrolling; it starts stopped.
    bool _autoRunning = false;
    void ApplyScreens();

    // turning
    /// Left and Right: the text glides a page (two screens' worth of lines).
    void Turn(int direction);
    /// Up and Down: the text glides \p count lines (the two screens are one flow).
    void ScrollBy(int count);

    // smooth scrolling: each screen is a 256 row ring the hardware scrolls; a line is drawn
    // into a ring only when it is about to come into view
    struct FlowLine
    {
        u32 start;
        u32 end;
    };
    void StartFlow(u32 start);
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
    /// Where the first screen's text starts now: the line at its top.
    u32 CurrentOffset() const;
    u32 FooterOffset(int screen) const;
    void JumpToOffset(u32 offset);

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

    std::vector<Chapter> _chapters;
    u32 _chapPos = 0;         // where the search for chapter headings has got to
    bool _chapDone = false;
    Line _lineBuf[24];

    u32 _savedOffset = 0;
    bool _dirtyPosition = false;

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
    u32 _footerKey = 0;      // what the footers tell now: the tenth of a percent and the chapter
    bool _layoutLastBlank = true;
    int _layoutInAtPara = -1;     // -1: look at the text before the position
    bool _layoutOutAtPara = false; // where the last Layout left off: in a paragraph's end
    bool _flAtPara = true;
    int _idleFrames = 0;
    std::vector<u32> _bookmarks;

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
