#include "common.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "core/StringUtil.h"
#include "services/clock/Clock.h"
#include "gui/KeySounds.h"
#include <libtwl/sys/sysPower.h>
#include "backlightIpc.h"
#include "VBlank.h"
#include "fat/ff.h"
#include "TextReader.h"
#include "classicUi/ClassicColors.h"
#include "gui/FrameRate.h"
#include "probe/DebugProbe.h"

using namespace vgfx;

#define RGB15(r, g, b) ((u16)((r) | ((g) << 5) | ((b) << 10) | 0x8000))

// The Longge SC firmware's eight page colours (page, panel, text, secondary text, from its
// text reader), then the classic screen's theme. Accent: a blue that reads on all of them.
static Colors MakeTheme(u16 page, u16 panel, u16 text, u16 dim, u16 accent)
{
    // the text on the accent is white on a dark accent and near black on a light one
    int brightness = (accent & 31) + ((accent >> 5) & 31) + ((accent >> 10) & 31);
    u16 onAccent = brightness > 48 ? 0x8421 : 0xFFFF;
    return { (u16)(page | 0x8000), (u16)(text | 0x8000), (u16)(dim | 0x8000), (u16)(accent | 0x8000),
        (u16)(panel | 0x8000), onAccent, (u16)(classic::Mix(panel, text, 5) | 0x8000) };
}

static const u16 kPageColors[8][4] =
{
    { 0x7BDE, 0x6739, 0x0C63, 0x56B5 },     // day: near white page, dark grey text
    { 0x0842, 0x14A5, 0x4E73, 0x2529 },     // night: dark grey page, light grey text
    { 0x575D, 0x42D9, 0x0CC8, 0x471A },     // parchment: yellowed paper, dark brown ink
    { 0x6FBE, 0x5F5B, 0x0C85, 0x637C },     // book: cream paper, near black text
    { 0x67B9, 0x5734, 0x10C3, 0x5B56 },     // eye care: pale green page, dark green text
    { 0x7FFF, 0x5EF7, 0x0000, 0x4210 },     // unlit LCD: white page, pure black text
    { 0x0000, 0x00A0, 0x23E8, 0x0940 },     // terminal: black page, phosphor green text
    { 0x779F, 0x6F1E, 0x184A, 0x5E7C },     // sakura: pink page, dark wine text
};
#define READER_THEMES       9               // the eight, then the interface's

static Colors ReaderTheme(int index)
{
    if (index >= 0 && index < 8)
    {
        const u16* c = kPageColors[index];
        bool dark = (c[0] & 31) + ((c[0] >> 5) & 31) + ((c[0] >> 10) & 31) < 45;
        return MakeTheme(c[0], c[1], c[2], c[3], dark ? 0x7E8B : 0x50E4);
    }
    const auto& t = classic::Current();
    return MakeTheme(t.bg, classic::Mix(t.bg, t.fg, 8), t.ft, t.sh, t.hi);
}

static const int kAutoSeconds[] = { 0, 5, 10, 20, 30 };
// SELECT turns the text as SuperFW does: 0, 90, 180, 270 degrees clockwise. The rotation values are how the console is
// held (ViewerScreen::Rotation): none, left (the text 90), upside down (180), right (270).
static const int kRotationOrder[4] = { 0, 1, 3, 2 };
static int rotationStep(int rotation, int delta)
{
    int q = 0;
    for (int i = 0; i < 4; i++)
        if (kRotationOrder[i] == rotation)
            q = i;
    return kRotationOrder[(q + delta + 4) & 3];
}
static const int kLineSpace[] = { -1, 0, 2, 4 };    // the firmware's spacings, added to the font

#define T(zh, en) (_zh ? (zh) : (en))

static bool isClosingPunct(u16 c)
{
    switch (c)
    {
        case u'，': case u'。': case u'、': case u'；': case u'：': case u'？': case u'！':
        case u'）': case u'」': case u'』': case u'”': case u'’': case u'》': case u'〉':
        case u'…': case u'—': case u'·':
        case ',': case '.': case ';': case ':': case '?': case '!': case ')':
            return true;
    }
    return false;
}

static bool isWordChar(u16 c)
{
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') ||
        c == '\'' || (c >= 0xC0 && c < 0x2000);
}

static bool isSpace(u16 c)
{
    return c == ' ' || c == '\t' || c == 0x3000 || c == 0xA0;
}

static int advanceOf(u16 c)
{
    if (c == '\t')
        return 24;
    return TextFont::Advance(c);
}

// ---------------------------------------------------------------- files

static void makeDirs()
{
    f_mkdir("/_pico/reader");
    f_mkdir("/_pico/reader/books");
}

static int readIni(const char* path, char* buf, u32 size)
{
    // main RAM, not the stack: the stack is in DTCM, which the card driver on the
    // ARM7 can't reach
    static File file;
    if (file.Open(path, FA_READ | FA_OPEN_EXISTING) != FR_OK)
        return 0;
    u32 read = 0;
    file.Read(buf, size - 1, read);
    file.Close();
    buf[read] = 0;
    return read;
}

static bool iniValue(const char* text, const char* key, int& out)
{
    u32 keyLen = strlen(key);
    const char* p = text;
    while (*p)
    {
        if (!strncmp(p, key, keyLen) && p[keyLen] == '=')
        {
            out = atoi(p + keyLen + 1);
            return true;
        }
        const char* nl = strchr(p, '\n');
        if (!nl)
            break;
        p = nl + 1;
    }
    return false;
}

void TextReader::LoadSettings()
{
    static char buf[256];
    if (!readIni("/_pico/reader/reader.ini", buf, sizeof(buf)))
        return;
    int v;
    if (iniValue(buf, "rotation", v) && v >= 0 && v <= 3) _settings.rotation = v;
    if (iniValue(buf, "spacing", v) && v >= 0 && v <= 3) _settings.spacing = v;
    if (iniValue(buf, "theme", v) && v >= 0 && v < READER_THEMES) _settings.theme = v;
    if (iniValue(buf, "full", v) && v >= 0 && v <= 1) _settings.full = v;
    if (iniValue(buf, "auto", v) && v >= 0 && v <= 4) _settings.autoTurn = v;
    if (iniValue(buf, "hz75", v) && v >= 0 && v <= 1) _settings.hz75 = v;
    if (iniValue(buf, "screens", v) && v >= 0 && v <= 2) _settings.screens = v;
}

void TextReader::SaveSettings()
{
    makeDirs();
    static File file;
    if (file.Open("/_pico/reader/reader.ini", FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
        return;
    static char buf[128];
    int n = snprintf(buf, sizeof(buf), "rotation=%d\nspacing=%d\ntheme=%d\nauto=%d\nfull=%d\nhz75=%d\nscreens=%d\n",
        _settings.rotation, _settings.spacing, _settings.theme, _settings.autoTurn, _settings.full, _settings.hz75,
        _settings.screens);
    u32 written;
    file.Write(buf, n, written);
    file.Close();
}

void TextReader::LoadBook()
{
    static char buf[1024];
    _bookmarks.clear();
    _savedOffset = 0;
    _encodingChoice = 0;
    if (!readIni(_bookFile, buf, sizeof(buf)))
        return;
    int v;
    if (iniValue(buf, "pos", v) && v >= 0) _savedOffset = v;
    if (iniValue(buf, "enc", v) && v >= 0 && v <= 4) _encodingChoice = v;
    const char* p = buf;
    while ((p = strstr(p, "bm=")) != nullptr)
    {
        p += 3;
        _bookmarks.push_back((u32)atoi(p));
        if (_bookmarks.size() >= 64)
            break;
    }
}

void TextReader::SaveBook()
{
    makeDirs();
    static File file;
    if (file.Open(_bookFile, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
        return;
    static char buf[1024];
    u32 offset = _flHi >= _flLo ? CurrentOffset() : _savedOffset;
    int n = snprintf(buf, sizeof(buf), "pos=%u\nenc=%d\n", (unsigned)offset, _encodingChoice);
    for (u32 bm : _bookmarks)
    {
        if (n > (int)sizeof(buf) - 24)
            break;
        n += snprintf(buf + n, sizeof(buf) - n, "bm=%u\n", (unsigned)bm);
    }
    u32 written;
    file.Write(buf, n, written);
    file.Close();
    _dirtyPosition = false;
}

// ---------------------------------------------------------------- open

bool TextReader::Open(const char* path)
{
    StringUtil::Copy(_path, path, sizeof(_path));
    _zh = TextFont::HasCjk();
    const char* name = strrchr(path, '/');
    name = name ? name + 1 : path;
    StringUtil::Copy(_title, name, sizeof(_title));
    char* dot = strrchr(_title, '.');
    if (dot)
        *dot = 0;
    snprintf(_bookFile, sizeof(_bookFile), "/_pico/reader/books/%s.ini", name);

    if (!_renderSource.Open(path) || !_indexSource.Open(path))
        return false;
    LoadSettings();
    LoadBook();
    _detected = _renderSource.Detect();
    _indexSource.Detect();
    ApplyEncoding();

    ApplyTheme();
    ApplyRefresh();
    ApplyScreens();
    _top.SetRotation((ViewerScreen::Rotation)_settings.rotation);
    _bottom.SetRotation((ViewerScreen::Rotation)_settings.rotation);
    _input.SetRotation(_settings.rotation);
    ConfigureLayout();
    // the chapters are looked for behind the text, paragraph by paragraph (see Update); nothing waits for them
    ResetChapters();
    // SuperFW's reader: no pages, no layout of the whole book. The text is a flow of lines around the reading place,
    // made as it scrolls; a setting that changes the lines (width, spacing) only makes the flow again from the
    // line the text is at.
    StartFlow(AlignToLine(_savedOffset));
    return true;
}
void TextReader::ApplyEncoding()
{
    static const TextEncoding kChoices[] =
        { TextEncoding::Utf8, TextEncoding::Utf8, TextEncoding::Gbk, TextEncoding::Utf16Le, TextEncoding::Utf16Be };
    TextEncoding e = _encodingChoice == 0 ? _detected : kChoices[_encodingChoice];
    _renderSource.SetEncoding(e);
    _indexSource.SetEncoding(e);
}

/// Both screens, or one of them: the other is switched off (its backlight) to save power. With one screen the main
/// engine, which carries the menu, is shown on the screen picked.
void TextReader::ApplyScreens()
{
    const int mode = _settings.screens;
    _screens = mode == 0 ? 2 : 1;
    if (mode == 1)
        REG_POWCNT |= POWCNT_DISP_MAIN_TOP_SUB_BOTTOM;
    else
        REG_POWCNT &= ~POWCNT_DISP_MAIN_TOP_SUB_BOTTOM;
    backlight_setScreens(mode != 2, mode != 1);
}

void TextReader::ApplyRefresh()
{
    FrameRate::SetFrameUses3D(false);   // no 3D here: all the frame's lines but the blank ones are free for 75 Hz
    FrameRate::SetLevel(_settings.hz75 ? 4 : 0);
}

void TextReader::ApplyTheme()
{
    const Colors colors = ReaderTheme(_settings.theme);
    BuildPalette(_top.Palette(), colors);
    BuildPalette(_bottom.Palette(), colors);
}

void TextReader::Close()
{
    // both screens lit and the screens as the browser has them
    REG_POWCNT &= ~POWCNT_DISP_MAIN_TOP_SUB_BOTTOM;
    backlight_setScreens(true, true);
    _input.SetRotation(0);
    SaveBook();
    _renderSource.Close();
    _indexSource.Close();
}
// ---------------------------------------------------------------- layout

void TextReader::ConfigureLayout()
{
    int w = _top.Width();
    int h = _top.Height();
    _marginX = (_settings.rotation == 1 || _settings.rotation == 2) ? 10 : 12;
    _width = w - 2 * _marginX;
    _lineHeight = TextFont::LineHeight() + 1 + kLineSpace[_settings.spacing];
    int contentH = h - 8 - (_settings.full ? 4 : 20); // top margin and footer (none in full screen)
    _lines = contentH / _lineHeight;
    if (_lines > 24)
        _lines = 24;
    _textTop = 8 + (contentH - _lines * _lineHeight) / 2;
}

bool TextReader::PrecededByNewline(TextSource& src, u32 pos)
{
    if (pos <= src.Start())
        return true;
    u32 len;
    TextEncoding e = src.GetEncoding();
    u32 back = (e == TextEncoding::Utf16Le || e == TextEncoding::Utf16Be) ? 2 : 1;
    if (pos < back)
        return true;
    u16 c = src.Get(pos - back, len);
    return c == '\n';
}

static bool isChineseNumeral(u16 c)
{
    static const char16_t kNumerals[] = u"零一二三四五六七八九十百千万两〇壹贰叁肆伍陆柒捌玖拾佰仟";
    if ((c >= '0' && c <= '9') || (c >= 0xFF10 && c <= 0xFF19) || c == ' ' || c == 0x3000)
        return true;
    for (const char16_t* p = kNumerals; *p; p++)
        if (*p == c)
            return true;
    return false;
}

bool TextReader::ProbeChapter(TextSource& src, u32 start, u32 end)
{
    char16_t text[44];
    int n = 0;
    u32 pos = start;
    while (pos < end && n < 42)
    {
        u32 len;
        u16 c = src.Get(pos, len);
        if (len == 0)
            break;
        pos += len;
        if (c == '\r')
            continue;
        if (n == 0 && isSpace(c))
            continue;
        text[n++] = c;
    }
    if (pos < end || n == 0)
        return false; // longer than a heading
    while (n > 0 && isSpace(text[n - 1]))
        n--;
    text[n] = 0;

    bool heading = false;
    if (text[0] == u'第' && n >= 3)
    {
        for (int i = 1; i < n && i < 12; i++)
        {
            u16 c = text[i];
            if (c == u'章' || c == u'回' || c == u'节' || c == u'卷' || c == u'集' || c == u'部' || c == u'篇' || c == u'幕')
            {
                heading = i >= 2;
                break;
            }
            if (!isChineseNumeral(c))
                break;
        }
    }
    else if ((text[0] == 'C' || text[0] == 'c') && n >= 9)
    {
        static const char16_t kChapter[] = u"hapter ";
        static const char16_t kChapterUpper[] = u"HAPTER ";
        bool lower = true, upper = true;
        for (int i = 0; i < 7; i++)
        {
            lower &= text[1 + i] == kChapter[i];
            upper &= text[1 + i] == kChapterUpper[i];
        }
        heading = lower || upper;
    }
    else if (n <= 20)
    {
        static const char16_t* const kWords[] =
            { u"序章", u"序言", u"序幕", u"楔子", u"引子", u"前言", u"尾声", u"后记", u"番外", u"终章", u"序" };
        for (const char16_t* word : kWords)
        {
            int len = 0;
            while (word[len]) len++;
            bool match = n >= len;
            for (int i = 0; match && i < len; i++)
                match = text[i] == word[i];
            if (match && (n == len || len >= 2))
            {
                heading = true;
                break;
            }
        }
    }
    if (!heading)
        return false;
    if (!_chapters.empty() && _chapters.back().offset >= start)
        return true;
    Chapter chapter;
    chapter.offset = start;
    int copy = n < 29 ? n : 29;
    memcpy(chapter.title, text, copy * 2);
    chapter.title[copy] = 0;
    _chapters.push_back(chapter);
    return true;
}

u32 TextReader::Layout(TextSource& src, u32 pos, Line* lines, int& count)
{
    count = 0;
    u32 size = src.Size();
    bool atPara = _layoutInAtPara >= 0 ? _layoutInAtPara != 0 : PrecededByNewline(src, pos);
    bool lastBlank = _layoutLastBlank; // no blank line at the top of a page
    while (count < _lines && pos < size)
    {
        u32 len;
        u16 c = src.Get(pos, len);
        if (len == 0)
            break;
        if (c == '\r')
        {
            pos += len;
            continue;
        }
        if (c == '\n')
        {
            pos += len;
            if (!atPara)
            {
                // the newline of a paragraph that filled its last line exactly
                atPara = true;
                continue;
            }
            if (!lastBlank)
            {
                lines[count++] = { pos - len, pos - len, false };
                lastBlank = true;
            }
            continue;
        }
        // a line of only spaces is a blank line
        if (atPara && isSpace(c))
        {
            u32 p = pos;
            u16 d = c;
            u32 l = len;
            while (l != 0 && isSpace(d))
            {
                p += l;
                d = src.Get(p, l);
            }
            if (d == '\n' || d == '\r' || l == 0)
            {
                pos = p;
                continue;
            }
        }
        if (!atPara)
        {
            while (c == ' ')
            {
                pos += len;
                c = src.Get(pos, len);
            }
            if (len == 0)
                break;
            if (c == '\n' || c == '\r')
                continue;
        }
        u32 lineStart = pos;
        u32 lineEnd = pos;
        u32 lastBreak = 0;
        int x = 0;
        int chars = 0;
        bool endsPara = false;
        while (true)
        {
            c = src.Get(pos, len);
            if (len == 0)
            {
                lineEnd = pos;
                endsPara = true;
                break;
            }
            if (c == '\r')
            {
                pos += len;
                continue;
            }
            if (c == '\n')
            {
                lineEnd = pos;
                pos += len;
                endsPara = true;
                break;
            }
            int adv = advanceOf(c);
            if (x + adv > _width && chars > 0)
            {
                // CJK punctuation draws in the left half of its cell, so it may hang into the margin
                if (isClosingPunct(c) && x + (c >= 0x2E80 ? adv / 2 : adv) <= _width + _marginX - 3)
                {
                    pos += len;
                    lineEnd = pos;
                    break;
                }
                if (isWordChar(c) && lastBreak > lineStart)
                {
                    pos = lastBreak;
                    lineEnd = lastBreak;
                    break;
                }
                lineEnd = pos;
                break;
            }
            x += adv;
            pos += len;
            chars++;
            if (c == ' ' || c >= 0x2E80 || c == '-' || c == '/')
                lastBreak = pos;
        }
        lines[count++] = { lineStart, lineEnd, false };
        lastBlank = false;
        atPara = endsPara;
        if (endsPara && pos >= size)
            break;
    }
    // leave a newline that ends the page's last paragraph with this page
    if (pos < size)
    {
        u32 len;
        u16 c = src.Get(pos, len);
        while (len != 0 && (c == '\r' || (c == '\n' && !atPara)))
        {
            if (c == '\n')
                atPara = true;
            pos += len;
            c = src.Get(pos, len);
        }
    }
    _layoutOutAtPara = atPara;
    return pos;
}

void TextReader::ShowProgress(const char* text, int percent)
{
    ViewerScreen& s = _bottom;
    Canvas8 c = s.Front();
    int w = c.width, h = c.height;
    int cardW = w - 40;
    int x = 20, y = h / 2 - 28;
    c.Fill(Bg());
    c.RoundRect(x, y, cardW, 56, 12, kRampPanel);
    TextFont::DrawUtf8(c, x + 14, y + 10, text, kRampPanelText, cardW - 28);
    c.RoundRect(x + 14, y + 34, cardW - 28, 6, 3, kRampTrack);
    int fill = (cardW - 28) * percent / 100;
    if (fill >= 6)
        c.RoundRect(x + 14, y + 34, fill, 6, 3, kRampPanelAccent);
    VBlank::Wait();
    _bottom.Apply(0, 0, false, 0, false, 0);
    _top.Apply(0, 0, false, 0, false, 0);
}

int TextReader::ChapterOfOffset(u32 offset) const
{
    int found = -1;
    int lo = 0, hi = (int)_chapters.size() - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        if (_chapters[mid].offset <= offset)
        {
            found = mid;
            lo = mid + 1;
        }
        else
            hi = mid - 1;
    }
    return found;
}

void TextReader::ResetChapters()
{
    _chapters.clear();
    _chapPos = _indexSource.Start();
    _chapDone = _chapPos >= _indexSource.Size();
}

/// Looks at the next paragraphs for chapter headings (a short paragraph that reads as one), behind the reading.
void TextReader::ScanChapters(int paragraphs)
{
    const u32 size = _indexSource.Size();
    for (int i = 0; i < paragraphs && !_chapDone; i++)
    {
        if (_chapPos >= size)
        {
            _chapDone = true;
            break;
        }
        const u32 start = _chapPos;
        u32 pos = start;
        u32 lineEnd = start;
        int chars = 0;
        while (pos < size)
        {
            u32 len;
            u16 c = _indexSource.Get(pos, len);
            if (len == 0)
            {
                pos = size;
                lineEnd = pos;
                break;
            }
            if (c == '\n')
            {
                lineEnd = pos;
                pos += len;
                break;
            }
            pos += len;
            lineEnd = pos;
            chars++;
        }
        if (chars > 0 && chars <= 40)
            ProbeChapter(_indexSource, start, lineEnd);
        _chapPos = pos > start ? pos : start + 1;
        if (_chapPos >= size)
            _chapDone = true;
    }
}
// ---------------------------------------------------------------- drawing

void TextReader::RenderFooter(const Canvas8& canvas, u32 offset, bool first)
{
    if (_settings.full)
        return; // full screen: the text alone
    int w = canvas.width, h = canvas.height;
    int y = h - 17;
    canvas.FillRect(0, y - 2, w, 19, Bg());
    canvas.FillRect(_marginX, y - 2, w - 2 * _marginX, 1, kRampDim + 4);
    char right[40];
    if (first)
    {
        Clock::Now now;
        if (Clock::Get(now))
            snprintf(right, sizeof(right), "%02d:%02d", now.hour, now.minute);
        else
            right[0] = 0;
        int rw = TextFont::MeasureUtf8(right);
        TextFont::DrawUtf8(canvas, w - _marginX - rw, y, right, kRampDim);
        TextFont::DrawUtf8(canvas, _marginX, y, _title, kRampDim, w - 2 * _marginX - rw - 10);
    }
    else
    {
        // where the reading is in the book, as SuperFW shows it: a percentage, and the chapter
        u32 size = _renderSource.Size() ? _renderSource.Size() : 1;
        int permille = (int)((u64)offset * 1000 / size);
        snprintf(right, sizeof(right), "%d.%d%%", permille / 10, permille % 10);
        int rw = TextFont::MeasureUtf8(right);
        TextFont::DrawUtf8(canvas, w - _marginX - rw, y, right, kRampDim);
        int chapter = ChapterOfOffset(offset);
        if (chapter >= 0)
            TextFont::DrawString(canvas, _marginX, y, _chapters[chapter].title, kRampDim, w - 2 * _marginX - rw - 10);
    }
}
void TextReader::DrawLineText(const Canvas8& canvas, u32 start, u32 end, int y, bool heading)
{
    int x = _marginX;
    u32 pos = start;
    u8 ramp = heading ? kRampAccent : kRampText;
    while (pos < end)
    {
        u32 len;
        u16 c = _renderSource.Get(pos, len);
        if (len == 0)
            break;
        pos += len;
        if (c == '\r' || c == '\n')
            continue;
        if (c == '\t')
        {
            x += 24;
            continue;
        }
        x += TextFont::DrawChar(canvas, x, y, c, ramp);
    }
}

bool TextReader::IsHeadingAt(u32 start) const
{
    int lo = 0, hi = (int)_chapters.size() - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        if (_chapters[mid].offset == start)
            return true;
        if (_chapters[mid].offset < start)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return false;
}

// ---------------------------------------------------------------- smooth scrolling
//
// Line n of the book flow sits at row n * lineHeight. The first screen shows the flow from
// the scroll position on, the second the lines a screenful further. Each screen's page
// layer is a ring of 256 rows that the hardware wraps, so scrolling is only a register: a
// line is drawn once, into the rows of the line that left the ring, when it is one step
// from coming in.

/// Appends the line after the last one generated. False at the end of the book.
bool TextReader::GenForward()
{
    if (_flEof)
        return false;
    u32 size = _renderSource.Size();
    if (_flNextPos >= size)
    {
        _flEof = true;
        return false;
    }
    int savedLines = _lines;
    _lines = 1;
    _layoutLastBlank = _flLastBlank;
    _layoutInAtPara = _flAtPara ? 1 : 0;
    int n = 0;
    u32 next = Layout(_renderSource, _flNextPos, _lineBuf, n);
    _layoutLastBlank = true;
    _layoutInAtPara = -1;
    _lines = savedLines;
    if (n == 0)
    {
        _flEof = true;
        return false;
    }
    if (next <= _flNextPos)
        next = _flNextPos + 1;
    _flHi++;
    if (_flHi - _flLo >= 60)
    {
        _flLo++;
        _flBof = false;
    }
    _fl[_flHi & 63] = { _lineBuf[0].start, _lineBuf[0].end };
    _flLastBlank = _lineBuf[0].start == _lineBuf[0].end;
    _flAtPara = _layoutOutAtPara;
    _flNextPos = next;
    if (next >= size)
        _flEof = true;
    return true;
}

/// Puts the line before the first one generated in front. False at the start of the book.
bool TextReader::GenBack()
{
    if (_flBof)
        return false;
    u32 first = _fl[_flLo & 63].start;
    u32 prev = PrevLineStart(first);
    if (prev >= first)
    {
        _flBof = true;
        _flFirstKnown = true;
        _flFirstIdx = _flLo;
        return false;
    }
    _flLo--;
    _fl[_flLo & 63] = { prev, first };
    return true;
}

/// Draws line n into the ring of one screen (0: first, 1: second), over what was there.
void TextReader::DrawFlowLine(int screen, int n)
{
    ViewerScreen& s = screen == 0 ? FirstScreen() : SecondScreen();
    Canvas8 canvas = s.Front();
    canvas.height = 256;
    int y = (n * _lineHeight - screen * _lines * _lineHeight + _textTop) & 255;
    bool valid = n >= _flLo && n <= _flHi;
    for (int pass = 0; pass < 2; pass++)
    {
        int oy = pass == 0 ? y : y - 256;
        if (pass == 1 && y + _lineHeight <= 256)
            break;
        canvas.FillRect(0, oy, canvas.width, _lineHeight, Bg());
        if (valid)
        {
            const FlowLine& line = Flow(n);
            DrawLineText(canvas, line.start, line.end, oy + (_lineHeight - TextFont::LineHeight()) / 2,
                IsHeadingAt(line.start));
        }
    }
}

void TextReader::DrawOverlay()
{
    for (int screen = 0; screen < _screens; screen++)
    {
        ViewerScreen& s = screen == 0 ? FirstScreen() : SecondScreen();
        Canvas8 back = s.Back();
        u32* p = (u32*)back.pixels;
        for (int i = 0; i < 256 * 256 / 4; i++)
            p[i] = 0;
        back.FillRect(0, 0, back.width, _textTop, Bg());
        int end = _textTop + _lines * _lineHeight;
        back.FillRect(0, end, back.width, back.height - end, Bg());
        RenderFooter(back, FooterOffset(screen), screen == 0);
    }
    _lastMinute = -1;
}

/// The place the footer of a screen tells: the line at the top of that screen.
u32 TextReader::FooterOffset(int screen) const
{
    if (_flHi < _flLo)
        return 0;
    int c = _flowC + screen * _lines;
    if (c < _flLo) c = _flLo;
    if (c > _flHi) c = _flHi;
    return Flow(c).start;
}
/// Makes the flow of lines from the line that starts at \p start, and draws the two screens.
void TextReader::StartFlow(u32 start)
{
    _flLo = 0;
    _flHi = -1;
    _flowC = 0;
    _flNextPos = start;
    _flLastBlank = true;
    _flAtPara = PrecededByNewline(_renderSource, start);
    _flEof = false;
    _flBof = false;
    _flFirstKnown = false;
    // the line the place starts with comes first, then the lines the screens show
    for (int i = 0; i < _screens * _lines + 3 && GenForward(); i++) { }
    if (_flHi < 0)
    {
        // an empty book: two clear pages
        for (int screen = 0; screen < _screens; screen++)
        {
            Canvas8 canvas = (screen == 0 ? FirstScreen() : SecondScreen()).Front();
            canvas.height = 256;
            canvas.Fill(Bg());
        }
        _posFx = 0;
        _targetFx = 0;
        DrawOverlay();
        return;
    }
    for (int i = 0; i < 2 && GenBack(); i++) { }
    _posFx = 0;
    _targetFx = 0;
    _autoAcc = 0;
    _footerKey = 0xFFFFFFFFu;
    for (int screen = 0; screen < _screens; screen++)
    {
        Canvas8 canvas = (screen == 0 ? FirstScreen() : SecondScreen()).Front();
        canvas.height = 256;
        canvas.Fill(Bg());
        for (int n = _flowC + screen * _lines - 1; n <= _flowC + screen * _lines + _lines; n++)
            DrawFlowLine(screen, n);
    }
    DrawOverlay();
}
void TextReader::ScrollBy(int count)
{
    if (_flHi < _flLo || count == 0)
        return;
    const int lh256 = _lineHeight << 8;
    const int base = _targetFx;
    const int line = base >= 0 ? base / lh256 : -((-base + lh256 - 1) / lh256);
    int target;
    if (count > 0)
        target = (line + count) * lh256;
    else
        target = (base == line * lh256 ? line + count : line + count + 1) * lh256;
    // a screenful of lines at most (a page turn is two screens' worth)
    const int limit = (count > 1 || count < -1 ? _screens * _lines : _lines) * lh256;
    if (target - _posFx > limit) target = _posFx + limit;
    if (_posFx - target > limit) target = _posFx - limit;
    _targetFx = target;
    _autoFrames = 0;
    _dirtyPosition = true;
    _idleFrames = 0;
}
void TextReader::SmoothStep(int direction)
{
    _flowC += direction;
    int c = _flowC;
    while (_flHi < c + _screens * _lines + 1 && GenForward()) { }
    while (_flLo > c - 2 && GenBack()) { }
    for (int screen = 0; screen < _screens; screen++)
    {
        int n = direction > 0 ? c + screen * _lines + _lines : c + screen * _lines - 1;
        DrawFlowLine(screen, n);
    }
    // the footers follow the reading: when its tenth of a percent, or its chapter, changes
    const u32 size = _renderSource.Size() ? _renderSource.Size() : 1;
    const u32 key = (u32)((u64)FooterOffset(_screens - 1) * 1000 / size) * 64 + (u32)(ChapterOfOffset(FooterOffset(_screens - 1)) + 1) % 64;
    if (key != _footerKey)
    {
        _footerKey = key;
        DrawOverlay();
    }
}
void TextReader::SmoothFrame()
{
    int lh256 = _lineHeight << 8;
    int autoSeconds = kAutoSeconds[_settings.autoTurn];
    int d = _targetFx - _posFx;
    if (d == 0 && autoSeconds > 0 && _autoRunning && _menuKind == MenuKind::None)
    {
        // a page's height over the seconds it is given, a fraction of a row a frame
        int rate = _lines * lh256 / (int)FrameRate::Frames(autoSeconds * 60);
        _posFx += rate < 1 ? 1 : rate;
        _targetFx = _posFx;
        _dirtyPosition = true;
        _idleFrames = 0;
    }
    else if (d != 0)
    {
        // the glide takes the same time at 75 Hz as at 60: its per-frame steps shrink with the frame
        const int divide = (int)FrameRate::Frames(4);
        const int minStep = FrameRate::PerFrame(96) > 0 ? FrameRate::PerFrame(96) : 1;
        const int maxStep = FrameRate::PerFrame(12 * 256);
        int step = d / divide;
        if (step > 0 && step < minStep) step = d < minStep ? d : minStep;
        if (step < 0 && step > -minStep) step = d > -minStep ? d : -minStep;
        if (step > maxStep) step = maxStep;
        if (step < -maxStep) step = -maxStep;
        _posFx += step;
    }
    // lines that came into view
    int c = _posFx >= 0 ? _posFx / lh256 : -((-_posFx + lh256 - 1) / lh256);
    // the ends of the book stop it: the last line lands on the bottom of the second screen
    int minC = _flFirstKnown ? _flFirstIdx : -0x7FFFFFF;
    int maxC = _flEof ? _flHi - (_screens * _lines - 1) : 0x7FFFFFF;
    if (maxC < _flowC && _flEof)
        maxC = _flowC;
    int guard = 0;
    while (_flowC < c && _flowC < maxC && guard++ < 4)
        SmoothStep(1);
    while (_flowC > c && _flowC > minC && guard++ < 8)
        SmoothStep(-1);
    int minFx = _flFirstKnown ? _flFirstIdx * lh256 : -0x7FFFFFFF;
    int maxFx = _flEof ? maxC * lh256 : 0x7FFFFFFF;
    if (_posFx > maxFx) { _posFx = maxFx; _targetFx = maxFx; }
    if (_posFx < minFx) { _posFx = minFx; _targetFx = minFx; }
    if (_targetFx > maxFx) _targetFx = maxFx;
    if (_targetFx < minFx) _targetFx = minFx;
    int sy = (_posFx >> 8) & 255;
    _top.SetScroll(sy, true);
    _bottom.SetScroll(sy, true);
}

// ---------------------------------------------------------------- turning

u32 TextReader::CurrentOffset() const
{
    if (_flHi < _flLo)
        return _savedOffset;
    int c = _flowC;
    if (c < _flLo) c = _flLo;
    if (c > _flHi) c = _flHi;
    return Flow(c).start;
}

/// How many bytes a character of the text takes at least: its lines end on these (2 for UTF-16).
u32 TextReader::CharStep() const
{
    TextEncoding e = _renderSource.GetEncoding();
    return (e == TextEncoding::Utf16Le || e == TextEncoding::Utf16Be) ? 2 : 1;
}

/// The start of the paragraph that holds \p pos: the byte after the line break before it. A paragraph longer than
/// 8 KB is taken from where the look back ended.
u32 TextReader::ParagraphStart(u32 pos)
{
    const u32 floorPos = _renderSource.Start();
    const u32 step = CharStep();
    if (pos <= floorPos)
        return floorPos;
    u32 limit = pos > floorPos + 8192 ? pos - 8192 : floorPos;
    u32 p = pos;
    while (p >= limit + step && p >= floorPos + step)
    {
        u32 len;
        u16 c = _renderSource.Get(p - step, len);
        if (c == '\n')
            return p;
        p -= step;
    }
    return limit;
}

/// The lines of a paragraph, from its start, as the flow makes them: the start of the last one that begins before \p limit.
u32 TextReader::LineBefore(u32 from, u32 limit)
{
    const int savedLines = _lines;
    _lines = 1;
    u32 pos = from;
    u32 best = from;
    bool atPara = true;
    bool lastBlank = true;
    for (int guard = 0; guard < 4000 && pos < limit; guard++)
    {
        _layoutLastBlank = lastBlank;
        _layoutInAtPara = atPara ? 1 : 0;
        int n = 0;
        u32 next = Layout(_renderSource, pos, _lineBuf, n);
        if (n == 0 || next <= pos || _lineBuf[0].start >= limit)
            break;
        best = _lineBuf[0].start;
        lastBlank = _lineBuf[0].start == _lineBuf[0].end;
        atPara = _layoutOutAtPara;
        pos = next;
    }
    _layoutLastBlank = true;
    _layoutInAtPara = -1;
    _lines = savedLines;
    return best;
}

/// The start of the line before the one starting at \p start (as SuperFW's txt_prev_line: the paragraph is laid out
/// from its start and the line before is taken from that).
u32 TextReader::PrevLineStart(u32 start)
{
    const u32 floorPos = _renderSource.Start();
    if (start <= floorPos)
        return start;
    const u32 step = CharStep();
    const u32 ps = ParagraphStart(start);
    if (ps < start)
        return LineBefore(ps, start);
    // a paragraph begins here: the line before is the last of the paragraph before it, or a blank line
    const u32 q = start - step;                 // the line break that ends the paragraph before
    const u32 pps = ParagraphStart(q);
    if (pps >= q)
        return q;                               // nothing in it: the blank line is the break itself
    return LineBefore(pps, q);
}

/// The start of the line that holds \p offset, as the flow would make it from the start of its paragraph.
u32 TextReader::AlignToLine(u32 offset)
{
    const u32 size = _renderSource.Size();
    if (size == 0)
        return _renderSource.Start();
    if (offset >= size)
        offset = size - 1;
    const u32 ps = ParagraphStart(offset);
    const int savedLines = _lines;
    _lines = 1;
    u32 pos = ps;
    u32 lineStart = ps;
    bool atPara = true;
    bool lastBlank = true;
    for (int guard = 0; guard < 4000; guard++)
    {
        _layoutLastBlank = lastBlank;
        _layoutInAtPara = atPara ? 1 : 0;
        int n = 0;
        u32 next = Layout(_renderSource, pos, _lineBuf, n);
        if (n == 0 || next <= pos)
            break;
        lineStart = _lineBuf[0].start;
        lastBlank = _lineBuf[0].start == _lineBuf[0].end;
        atPara = _layoutOutAtPara;
        if (next > offset)
            break;
        pos = next;
    }
    _layoutLastBlank = true;
    _layoutInAtPara = -1;
    _lines = savedLines;
    return lineStart;
}
void TextReader::Turn(int direction)
{
    if (_flHi < _flLo)
        return;
    // a page: the two screens' worth of lines, glided to (SuperFW scrolls its text a screenful at a time)
    ScrollBy(direction * _screens * _lines);
    KeySounds::Play(KeySounds::Sound::Move);
}
void TextReader::JumpToOffset(u32 offset)
{
    StartFlow(AlignToLine(offset));
    _dirtyPosition = true;
    _idleFrames = 0;
}
void TextReader::Relayout()
{
    const u32 offset = CurrentOffset();
    _top.SetRotation((ViewerScreen::Rotation)_settings.rotation);
    _bottom.SetRotation((ViewerScreen::Rotation)_settings.rotation);
    _input.SetRotation(_settings.rotation);
    ConfigureLayout();
    // only the lines around the reading place are made again, from the line the text is at: nothing else depends on them
    StartFlow(offset);
}
void TextReader::Rotate(int rotation)
{
    _settings.rotation = rotation & 3;
    SaveSettings();
    Relayout();
}
// ---------------------------------------------------------------- menus

void TextReader::RootRow(void* ctx, int index, char* label, u32 labelSize, char* value, u32 valueSize)
{
    TextReader* r = (TextReader*)ctx;
    bool zh = r->_zh;
    static const char* const kAutoZh[] = { "关", "5 秒", "10 秒", "20 秒", "30 秒" };
    static const char* const kAutoEn[] = { "Off", "5 s", "10 s", "20 s", "30 s" };
    static const char* const kRotZh[] = { "0°", "90°", "270°", "180°" };   // by the value: none, left, right, upside down
    static const char* const kRotEn[] = { "0°", "90°", "270°", "180°" };
    static const char* const kSpaceZh[] = { "紧凑", "标准", "宽松", "超宽" };
    static const char* const kSpaceEn[] = { "Compact", "Normal", "Loose", "Wide" };
    static const char* const kThemeZh[] = { "日间", "夜间", "羊皮纸", "书页", "护眼", "无背光屏", "终端", "樱花", "跟随界面" };
    static const char* const kThemeEn[] = { "Day", "Night", "Parchment", "Book", "Eye care", "Unlit LCD", "Terminal", "Sakura", "Interface" };
    static const char* const kEnc[] = { "UTF-8", "UTF-8", "GBK", "UTF-16", "UTF-16 BE" };
    switch (index)
    {
        case 0:
            StringUtil::Copy(label, zh ? "目录" : "Contents", labelSize);
            if (r->_chapDone)
                snprintf(value, valueSize, zh ? "%d 章" : "%d", (int)r->_chapters.size());
            else
                snprintf(value, valueSize, zh ? "%d 章…" : "%d...", (int)r->_chapters.size());
            break;
        case 1:
            StringUtil::Copy(label, zh ? "书签" : "Bookmarks", labelSize);
            snprintf(value, valueSize, "%d", (int)r->_bookmarks.size());
            break;
        case 2:
            StringUtil::Copy(label, zh ? "跳转到进度" : "Go to", labelSize);
            snprintf(value, valueSize, "◀ %d%% ▶", r->_gotoPercent);
            break;
        case 3:
            StringUtil::Copy(label, zh ? "自动滚动" : "Auto scroll", labelSize);
            StringUtil::Copy(value, (zh ? kAutoZh : kAutoEn)[r->_settings.autoTurn], valueSize);
            // it starts stopped: A runs and stops it
            if (r->_settings.autoTurn > 0 && !r->_autoRunning)
                strlcat(value, zh ? " 已暂停" : " paused", valueSize);
            break;
        case 4:
            StringUtil::Copy(label, zh ? "阅读方向" : "Orientation", labelSize);
            StringUtil::Copy(value, (zh ? kRotZh : kRotEn)[r->_settings.rotation], valueSize);
            break;
        case 5:
            StringUtil::Copy(label, zh ? "行距" : "Line spacing", labelSize);
            StringUtil::Copy(value, (zh ? kSpaceZh : kSpaceEn)[r->_settings.spacing], valueSize);
            break;
        case 6:
            StringUtil::Copy(label, zh ? "配色" : "Colours", labelSize);
            StringUtil::Copy(value, (zh ? kThemeZh : kThemeEn)[r->_settings.theme], valueSize);
            break;
        case 7:
        {
            StringUtil::Copy(label, zh ? "文字编码" : "Encoding", labelSize);
            if (r->_encodingChoice == 0)
            {
                int d = (int)r->_detected;
                static const char* const kDet[] = { "UTF-8", "GBK", "UTF-16", "UTF-16 BE" };
                snprintf(value, valueSize, zh ? "自动 %s" : "Auto %s", kDet[d]);
            }
            else
                StringUtil::Copy(value, kEnc[r->_encodingChoice], valueSize);
            break;
        }
        case 8:
            StringUtil::Copy(label, zh ? "全屏阅读" : "Full screen", labelSize);
            StringUtil::Copy(value, r->_settings.full ? (zh ? "开" : "On") : (zh ? "关" : "Off"), valueSize);
            break;
        case 9:
            StringUtil::Copy(label, zh ? "刷新率" : "Refresh rate", labelSize);
            StringUtil::Copy(value, r->_settings.hz75 ? "75 Hz" : "60 Hz", valueSize);
            break;
        case 10:
        {
            static const char* const kScreenZh[] = { "双屏", "只用上屏", "只用下屏" };
            static const char* const kScreenEn[] = { "Both", "Top only", "Bottom only" };
            StringUtil::Copy(label, zh ? "显示屏幕" : "Screens", labelSize);
            StringUtil::Copy(value, (zh ? kScreenZh : kScreenEn)[r->_settings.screens], valueSize);
            break;
        }
        case 11:
            StringUtil::Copy(label, zh ? "另存为 UTF-8" : "Save as UTF-8", labelSize);
            break;
        case 12:
            StringUtil::Copy(label, zh ? "关闭阅读" : "Close", labelSize);
            break;
    }
}

void TextReader::ChapterRow(void* ctx, int index, char* label, u32 labelSize, char* value, u32 valueSize)
{
    TextReader* r = (TextReader*)ctx;
    if (index >= (int)r->_chapters.size())
        return;
    const Chapter& c = r->_chapters[index];
    // UTF-16 title to UTF-8 for the row
    char* out = label;
    char* end = label + labelSize - 4;
    for (const char16_t* p = c.title; *p && out < end; p++)
    {
        u16 ch = *p;
        if (ch < 0x80) *out++ = ch;
        else if (ch < 0x800) { *out++ = 0xC0 | (ch >> 6); *out++ = 0x80 | (ch & 0x3F); }
        else { *out++ = 0xE0 | (ch >> 12); *out++ = 0x80 | ((ch >> 6) & 0x3F); *out++ = 0x80 | (ch & 0x3F); }
    }
    *out = 0;
    {
        u32 size = r->_renderSource.Size() ? r->_renderSource.Size() : 1;
        int permille = (int)((u64)c.offset * 1000 / size);
        snprintf(value, valueSize, "%d.%d%%", permille / 10, permille % 10);
    }
}

void TextReader::BookmarkRow(void* ctx, int index, char* label, u32 labelSize, char* value, u32 valueSize)
{
    TextReader* r = (TextReader*)ctx;
    if (index == 0)
    {
        StringUtil::Copy(label, r->_zh ? "+ 为当前页添加书签" : "+ Bookmark the current page", labelSize);
        return;
    }
    u32 offset = r->_bookmarks[index - 1];
    u32 size = r->_renderSource.Size() ? r->_renderSource.Size() : 1;
    int permille = (int)((u64)offset * 1000 / size);
    int chapter = r->ChapterOfOffset(offset);
    if (chapter >= 0)
        ChapterRow(ctx, chapter, label, labelSize, value, valueSize);
    else
        snprintf(label, labelSize, r->_zh ? "书签 %d" : "Bookmark %d", index);
    snprintf(value, valueSize, "%d.%d%%", permille / 10, permille % 10);
}

void TextReader::OpenMenu(MenuKind kind)
{
    _menuKind = kind;
    _menuClosing = false;
    switch (kind)
    {
        case MenuKind::Root:
        {
            u32 size = _renderSource.Size() ? _renderSource.Size() : 1;
            _gotoPercent = (int)((u64)CurrentOffset() * 100 / size);
            _menu.Open(T("阅读菜单", "Reader"), T("START / B 关闭", "START / B close"), 13, RootRow, this, _menu.IsOpen() ? _menu.GetSelected() : 0);
            break;
        }
        case MenuKind::Chapters:
        {
            int current = ChapterOfOffset(CurrentOffset());
            _menu.Open(T("目录", "Contents"), _chapDone ? "" : T("仍在扫描", "scanning"),
                (int)_chapters.size(), ChapterRow, this, current < 0 ? 0 : current);
            break;
        }
        case MenuKind::Bookmarks:
            _menu.Open(T("书签", "Bookmarks"), T("X 删除", "X delete"), 1 + (int)_bookmarks.size(), BookmarkRow, this, 0);
            break;
        default:
            break;
    }
    _menu.Invalidate();
    // the layers outside the sheet must be clear the moment they show
    _bottom.ClearMenu();
    KeySounds::Play(KeySounds::Sound::Open);
}

void TextReader::CloseMenu()
{
    _menuClosing = true;
    KeySounds::Play(KeySounds::Sound::Back);
}

void TextReader::Toast(const char* text)
{
    StringUtil::Copy(_toastText, text, sizeof(_toastText));
    _toastFrames = (int)FrameRate::Frames(120);
    Canvas8 c = _bottom.Menu();
    c.Fill(kClear);
    int tw = TextFont::MeasureUtf8(_toastText);
    int w = tw + 28;
    int x = (c.width - w) / 2;
    int y = c.height - 52;
    c.Pill(x, y, w, 26, kRampOnAccent);
    TextFont::DrawUtf8(c, x + 14, y + 6, _toastText, kRampOnAccent);
    _bottom.SwapMenu();
}

void TextReader::ActivateRoot(int row, int delta)
{
    switch (row)
    {
        case 0:
            if (delta == 0)
                OpenMenu(MenuKind::Chapters);
            break;
        case 1:
            if (delta == 0)
                OpenMenu(MenuKind::Bookmarks);
            break;
        case 2:
        {
            if (delta != 0)
            {
                int step = (_input.Held() & (ViewerInput::L | ViewerInput::R)) ? 10 : 1;
                _gotoPercent += delta * step;
                if (_gotoPercent < 0) _gotoPercent = 0;
                if (_gotoPercent > 100) _gotoPercent = 100;
                KeySounds::Play(KeySounds::Sound::Move);
            }
            else
            {
                // the menu stays: only START and B close it
                u32 offset = (u32)((u64)_renderSource.Size() * _gotoPercent / 100);
                JumpToOffset(offset);
            }
            break;
        }
        case 3:
            _settings.autoTurn = (_settings.autoTurn + (delta < 0 ? 4 : 1)) % 5;
            _autoRunning = _settings.autoTurn > 0; // picked just now: it runs when the menu is closed
            _autoFrames = 0;
            SaveSettings();
            break;
        case 4:
            // the menu stays: the page turns behind it, and the sheet is drawn again for the new screen shape
            Rotate(rotationStep(_settings.rotation, delta < 0 ? -1 : 1));
            _bottom.ClearMenu();
            break;
        case 5:
            _settings.spacing = (_settings.spacing + (delta < 0 ? 3 : 1)) % 4;
            SaveSettings();
            Relayout();
            _bottom.ClearMenu();
            break;
        case 6:
            _settings.theme = (_settings.theme + (delta < 0 ? READER_THEMES - 1 : 1)) % READER_THEMES;
            ApplyTheme();
            SaveSettings();
            break;
        case 7:
            _encodingChoice = (_encodingChoice + (delta < 0 ? 4 : 1)) % 5;
            ApplyEncoding();
            ResetChapters(); // other characters: the chapters are looked for again
            _dirtyPosition = true;
            Relayout();
            _bottom.ClearMenu();
            break;
        case 8:
            _settings.full = !_settings.full;
            SaveSettings();
            Relayout();
            _bottom.ClearMenu();
            break;
        case 9:
            // the screens run at 75 Hz (a frame of 210 lines instead of 263), the reader draws in 2D only
            _settings.hz75 = !_settings.hz75;
            ApplyRefresh();
            SaveSettings();
            break;
        case 10:
            _settings.screens = (_settings.screens + (delta < 0 ? 2 : 1)) % 3;
            ApplyScreens();
            SaveSettings();
            Relayout();
            _bottom.ClearMenu();
            break;
        case 11:
            if (delta == 0)
            {
                SaveAsUtf8();
                Relayout(); // the progress card covered the page
                _bottom.ClearMenu();
            }
            break;
        case 12:
            if (delta == 0)
                _exit = true;
            break;
    }
    _menu.Invalidate();
}

void TextReader::HandleMenu()
{
    // START closes the menu, from any of its lists; nothing else does but B
    if (_input.Pressed() & ViewerInput::Start)
    {
        CloseMenu();
        return;
    }
    Point touch = _bottom.ToPage(_input.TouchPos());
    ViewerMenu::Action action = _menu.Update(_input, _input.TouchDown() && TouchLit(), touch, _bottom.Height());
    int before = _menu.GetSelected();
    (void)before;
    switch (_menuKind)
    {
        case MenuKind::Root:
            if (action == ViewerMenu::Action::Back)
                CloseMenu();
            else if (action == ViewerMenu::Action::Activate)
            {
                KeySounds::Play(KeySounds::Sound::Select);
                ActivateRoot(_menu.GetSelected(), 0);
            }
            else if (action == ViewerMenu::Action::Left || action == ViewerMenu::Action::Right)
                ActivateRoot(_menu.GetSelected(), action == ViewerMenu::Action::Left ? -1 : 1);
            break;
        case MenuKind::Chapters:
            if (action == ViewerMenu::Action::Back)
                OpenMenu(MenuKind::Root);
            else if (action == ViewerMenu::Action::Activate && !_chapters.empty())
            {
                KeySounds::Play(KeySounds::Sound::Select);
                u32 offset = _chapters[_menu.GetSelected()].offset;
                JumpToOffset(offset); // the menu stays
            }
            break;
        case MenuKind::Bookmarks:
            if (action == ViewerMenu::Action::Back)
                OpenMenu(MenuKind::Root);
            else if (action == ViewerMenu::Action::Activate)
            {
                KeySounds::Play(KeySounds::Sound::Select);
                int sel = _menu.GetSelected();
                if (sel == 0)
                {
                    u32 offset = CurrentOffset();
                    bool exists = false;
                    for (u32 b : _bookmarks)
                        exists |= b == offset;
                    if (!exists && _bookmarks.size() < 64)
                    {
                        // keep them in reading order
                        auto it = _bookmarks.begin();
                        while (it != _bookmarks.end() && *it < offset)
                            ++it;
                        _bookmarks.insert(it, offset);
                        SaveBook();
                    }
                    _menu.SetRowCount(1 + _bookmarks.size());
                    _menu.Invalidate();
                }
                else
                {
                    u32 offset = _bookmarks[sel - 1];
                    JumpToOffset(offset); // the menu stays
                }
            }
            else if (action == ViewerMenu::Action::Delete)
            {
                int sel = _menu.GetSelected();
                if (sel > 0)
                {
                    _bookmarks.erase(_bookmarks.begin() + (sel - 1));
                    SaveBook();
                    _menu.SetRowCount(1 + _bookmarks.size());
                    KeySounds::Play(KeySounds::Sound::Back);
                }
            }
            break;
        default:
            break;
    }
    if (_menu.GetSelected() != before)
        KeySounds::Play(KeySounds::Sound::Move);
}

// ---------------------------------------------------------------- convert

static int putUtf8(u8* out, u16 c)
{
    if (c < 0x80) { out[0] = c; return 1; }
    if (c < 0x800) { out[0] = 0xC0 | (c >> 6); out[1] = 0x80 | (c & 0x3F); return 2; }
    out[0] = 0xE0 | (c >> 12); out[1] = 0x80 | ((c >> 6) & 0x3F); out[2] = 0x80 | (c & 0x3F);
    return 3;
}

void TextReader::SaveAsUtf8()
{
    char outPath[300];
    StringUtil::Copy(outPath, _path, sizeof(outPath));
    char* dot = strrchr(outPath, '.');
    char* slash = strrchr(outPath, '/');
    if (dot && (!slash || dot > slash))
        *dot = 0;
    strlcat(outPath, "_utf8.txt", sizeof(outPath));
    static File out; // main RAM: the card driver on the ARM7 can't reach the DTCM stack
    if (out.Open(outPath, FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
    {
        Toast(T("无法写入 SD 卡", "Unable to write to the SD card"));
        return;
    }
    static u8 buf[8192];
    u32 n = 0;
    buf[n++] = 0xEF; buf[n++] = 0xBB; buf[n++] = 0xBF;
    TextSource& src = _indexSource;
    u32 pos = src.Start();
    u32 size = src.Size();
    u32 written;
    int counter = 0;
    bool ok = true;
    while (pos < size)
    {
        u32 len;
        u16 c = src.Get(pos, len);
        if (len == 0)
            break;
        pos += len;
        n += putUtf8(buf + n, c);
        if (n > sizeof(buf) - 4)
        {
            if (out.Write(buf, n, written) != FR_OK || written != n)
            {
                ok = false;
                break;
            }
            n = 0;
            if (++counter % 8 == 0)
                ShowProgress(T("正在转存为 UTF-8…", "Saving as UTF-8..."), (int)((u64)pos * 100 / size));
        }
    }
    if (ok && n > 0 && (out.Write(buf, n, written) != FR_OK || written != n))
        ok = false;
    out.Close();
    // the index source was read out of order: start its window again
    _indexSource.Open(_path);
    _indexSource.Detect();
    ApplyEncoding();
    const char* name = strrchr(outPath, '/');
    char msg[64];
    if (ok)
        snprintf(msg, sizeof(msg), T("已保存为 %s", "Saved %s"), name ? name + 1 : outPath);
    else
        StringUtil::Copy(msg, T("SD 卡空间不足，未能完成写入", "Writing was not completed"), sizeof(msg));
    Toast(msg);
}

// ---------------------------------------------------------------- frame

bool TextReader::Update()
{
    if (_exit)
        return false;
    Clock::Poll();

    // look for the chapter headings in the rest of the book in the background (the reading does not wait for it)
    if (!_chapDone)
    {
        ScanChapters(240);
        if (_menuKind == MenuKind::Chapters)
            _menu.SetRowCount(_chapters.size());
    }

    if (_menuKind != MenuKind::None && !_menuClosing)
    {
        HandleMenu();
        if (_exit)
            return false;
    }
    else if (_menuKind == MenuKind::None)
    {
        u32 rep = _input.Repeat();
        u32 down = _input.Pressed();
        if (down & ViewerInput::B)
        {
            KeySounds::Play(KeySounds::Sound::Back);
            _exit = true;
            return false;
        }
        if (down & ViewerInput::Select)
        {
            // as in the firmware: SELECT turns the text, a quarter at a time
            KeySounds::Play(KeySounds::Sound::Select);
            Rotate(rotationStep(_settings.rotation, 1));
        }
        else if (down & (ViewerInput::Y | ViewerInput::X | ViewerInput::Start))
            OpenMenu(MenuKind::Root);
        // Left and Right move the text a page (two screens' worth of lines), Up and Down a line; the directions are
        // the page's own (ViewerInput maps them when the console is held turned)
        else if ((down & ViewerInput::A) && _settings.autoTurn > 0)
        {
            // with the automatic scrolling set, A runs and stops it (it starts stopped)
            _autoRunning = !_autoRunning;
            KeySounds::Play(KeySounds::Sound::Select);
            Toast(_autoRunning ? T("自动滚动：继续", "Auto scroll: on") : T("自动滚动：暂停", "Auto scroll: paused"));
        }
        else if (rep & ((_settings.autoTurn > 0 ? 0u : (u32)ViewerInput::A) | ViewerInput::Right | ViewerInput::R))
            Turn(1);
        else if (rep & (ViewerInput::Left | ViewerInput::L))
            Turn(-1);
        else if (rep & ViewerInput::Down)
            ScrollBy(1);
        else if (rep & ViewerInput::Up)
            ScrollBy(-1);
        else if (_input.TouchDown() && TouchLit())
        {
            Point p = _bottom.ToPage(_input.TouchPos());
            int w = _bottom.Width();
            if (p.x < w * 2 / 5)
                Turn(-1);
            else if (p.x > w * 3 / 5)
                Turn(1);
            else
                OpenMenu(MenuKind::Root);
        }
    }

    // the text glides to where it is going (a line, a page, or slowly up when the reader turns by itself)
    if (_flHi >= _flLo)
        SmoothFrame();

    // the clock in the footer
    Clock::Now now;
    if (Clock::Get(now) && now.minute != _lastMinute)
    {
        _lastMinute = now.minute;
        RenderFooter(FirstScreen().Back(), FooterOffset(0), true);
    }

    // what the reader is doing, for the test tools (probe/DebugProbe.h)
    gDebugProbe.rdOffset = CurrentOffset();
    gDebugProbe.rdSize = _renderSource.Size();
    gDebugProbe.rdRotation = _settings.rotation;
    gDebugProbe.rdSpacing = _settings.spacing;
    gDebugProbe.rdTheme = _settings.theme;
    gDebugProbe.rdFull = _settings.full;
    gDebugProbe.rdChapters = (s32)_chapters.size();
    gDebugProbe.rdAuto = _settings.autoTurn;
    debugProbe_flush();

    // save the place once the reader has stayed on a page for a while
    if (_dirtyPosition && ++_idleFrames > (int)FrameRate::Frames(300))
        SaveBook();

    if (_toastFrames > 0)
        _toastFrames--;

    // menu slide
    if (_menuKind != MenuKind::None)
    {
        if (_menuClosing)
        {
            if (_menuAnim > 0)
                _menuAnim--;
            if (_menuAnim == 0)
            {
                _menuKind = MenuKind::None;
                _menu.Close();
                _menuClosing = false;
            }
        }
        else if (_menuAnim < (int)FrameRate::Frames(10))
            _menuAnim++;
        if (_menu.IsOpen() && _menu.IsDirty())
        {
            _menu.Draw(_bottom.Menu());
            _bottom.SwapMenu(); // drawn out of sight, shown whole
        }
    }
    else if (_menuAnim > 0 && !_menu.IsOpen())
        _menuAnim = 0;

    return true;
}

void TextReader::Apply()
{
    // the text moves under the margins and footers, which sit on the other layer
    bool menu = _menuKind != MenuKind::None;
    int menuShift = 0;
    int darken = 0;
    if (menu)
    {
        int sheet = _menu.SheetHeight(_bottom.Height());
        int t = _menuAnim * 256 / (int)FrameRate::Frames(10);
        if (t > 256) t = 256;
        int inv = 256 - t;
        int e = 256 - (inv * inv / 256) * inv / 256;
        menuShift = -sheet * (256 - e) / 256;
        darken = 9 * e / 256;
    }
    bool toast = !menu && _toastFrames > 0;
    _top.Apply(0, 0, true, 0, false, 0);
    _bottom.Apply(0, 0, !menu && !toast, menuShift, menu || toast, darken);
}
