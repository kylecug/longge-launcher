#include "common.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>
#include "core/StringUtil.h"
#include "services/clock/Clock.h"
#include "gui/KeySounds.h"
#include "VBlank.h"
#include "fat/ff.h"
#include "TextReader.h"
#include "classicUi/ClassicColors.h"

using namespace vgfx;

#define RGB15(r, g, b) ((u16)((r) | ((g) << 5) | ((b) << 10) | 0x8000))

// The Longge SC firmware's eight page colours (page, panel, text, secondary text, from its
// text reader), then the classic screen's theme. Accent: a blue that reads on all of them.
static Colors MakeTheme(u16 page, u16 panel, u16 text, u16 dim, u16 accent)
{
    return { (u16)(page | 0x8000), (u16)(text | 0x8000), (u16)(dim | 0x8000), (u16)(accent | 0x8000),
        (u16)(panel | 0x8000), (u16)0xFFFF, (u16)(classic::Mix(panel, text, 5) | 0x8000) };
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
}

void TextReader::SaveSettings()
{
    makeDirs();
    static File file;
    if (file.Open("/_pico/reader/reader.ini", FA_WRITE | FA_CREATE_ALWAYS) != FR_OK)
        return;
    static char buf[128];
    int n = snprintf(buf, sizeof(buf), "rotation=%d\nspacing=%d\ntheme=%d\nauto=%d\nfull=%d\n",
        _settings.rotation, _settings.spacing, _settings.theme, _settings.autoTurn, _settings.full);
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
    u32 offset = _page < _pages.size() ? CurrentOffset() : _savedOffset;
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
    _top.SetRotation((ViewerScreen::Rotation)_settings.rotation);
    _bottom.SetRotation((ViewerScreen::Rotation)_settings.rotation);
    _input.SetRotation(_settings.rotation);
    ConfigureLayout();
    ResetIndex();
    if (!EnsureOffset(_savedOffset))
        _savedOffset = 0;
    _page = PageOfOffset(_savedOffset);
    // a place saved between pages (it was scrolled to) comes back exactly there
    _scrollStart = _savedOffset;
    _scrolled = _page < _pages.size() && _pages[_page] != _savedOffset;
    EnsurePage(_page + 1);
    RenderSpread(false);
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

void TextReader::ApplyTheme()
{
    const Colors colors = ReaderTheme(_settings.theme);
    BuildPalette(_top.Palette(), colors);
    BuildPalette(_bottom.Palette(), colors);
}

void TextReader::Close()
{
    ExitSmooth();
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

bool TextReader::ProbeChapter(TextSource& src, u32 start, u32 end, u32 pageIndex)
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
    chapter.page = pageIndex;
    int copy = n < 29 ? n : 29;
    memcpy(chapter.title, text, copy * 2);
    chapter.title[copy] = 0;
    _chapters.push_back(chapter);
    return true;
}

u32 TextReader::Layout(TextSource& src, u32 pos, Line* lines, int& count, bool probe, u32 pageIndex)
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
        bool paraStart = atPara;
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
        bool heading = false;
        if (probe && paraStart && endsPara && chars <= 40)
            heading = ProbeChapter(src, lineStart, lineEnd, pageIndex);
        lines[count++] = { lineStart, lineEnd, heading };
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

void TextReader::ResetIndex()
{
    _pages.clear();
    _chapters.clear();
    _indexPos = _indexSource.Start();
    _indexDone = _indexPos >= _indexSource.Size();
    if (_indexDone)
        _pages.push_back(_indexPos);
}

void TextReader::IndexStep(int pages)
{
    for (int i = 0; i < pages && !_indexDone; i++)
    {
        if (_indexPos >= _indexSource.Size())
        {
            _indexDone = true;
            break;
        }
        int n;
        u32 next = Layout(_indexSource, _indexPos, _lineBuf, n, true, _pages.size());
        if (n == 0)
        {
            _indexDone = true;
            break;
        }
        _pages.push_back(_indexPos);
        if (next <= _indexPos)
            next = _indexPos + 1;
        _indexPos = next;
        if (_indexPos >= _indexSource.Size())
            _indexDone = true;
    }
    if (_indexDone && _pages.empty())
        _pages.push_back(_indexSource.Start());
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

bool TextReader::EnsureOffset(u32 offset)
{
    if (offset >= _indexSource.Size())
        offset = _indexSource.Size() ? _indexSource.Size() - 1 : 0;
    bool shown = false;
    int frame = 0;
    while (!_indexDone && _indexPos <= offset)
    {
        IndexStep(24);
        if (++frame > 4)
        {
            int pct = _indexSource.Size() ? (int)((u64)_indexPos * 100 / _indexSource.Size()) : 100;
            ShowProgress(T("正在排版…", "Laying out the book..."), pct);
            shown = true;
        }
    }
    (void)shown;
    return true;
}

bool TextReader::EnsurePage(u32 page)
{
    while (!_indexDone && page >= _pages.size())
        IndexStep(8);
    return page < _pages.size();
}

u32 TextReader::PageOfOffset(u32 offset) const
{
    if (_pages.empty())
        return 0;
    u32 lo = 0, hi = _pages.size() - 1;
    while (lo < hi)
    {
        u32 mid = (lo + hi + 1) / 2;
        if (_pages[mid] <= offset)
            lo = mid;
        else
            hi = mid - 1;
    }
    return lo;
}

int TextReader::ChapterOfPage(u32 page) const
{
    int found = -1;
    int lo = 0, hi = (int)_chapters.size() - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        if (_chapters[mid].page <= page)
        {
            found = mid;
            lo = mid + 1;
        }
        else
            hi = mid - 1;
    }
    return found;
}

// ---------------------------------------------------------------- drawing

void TextReader::RenderPage(const Canvas8& canvas, u32 page, bool first)
{
    canvas.Fill(Bg());
    if (page >= _pages.size())
    {
        if (_indexDone)
            RenderEnd(canvas);
        return;
    }
    RenderLines(canvas, _pages[page], page, first);
}

/// A screen of text from \p start; \p page is what the footer counts and where headings are looked for.
void TextReader::RenderLines(const Canvas8& canvas, u32 start, u32 page, bool first)
{
    canvas.Fill(Bg());
    int n;
    Layout(_renderSource, start, _lineBuf, n, false, page);
    int chapter = ChapterOfPage(page);
    for (int i = 0; i < n; i++)
    {
        const Line& line = _lineBuf[i];
        bool heading = chapter >= 0 && _chapters[chapter].offset == line.start;
        if (!heading)
        {
            // a heading further up the page, or one of the page before when scrolled
            for (int k = chapter - 1; k >= 0 && _chapters[k].page + 1 >= page; k--)
            {
                if (_chapters[k].offset == line.start)
                {
                    heading = true;
                    break;
                }
            }
        }
        int y = _textTop + i * _lineHeight + (_lineHeight - TextFont::LineHeight()) / 2;
        DrawLineText(canvas, line.start, line.end, y, heading);
    }
    RenderFooter(canvas, page, first);
}

void TextReader::RenderFooter(const Canvas8& canvas, u32 page, bool first)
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
        u32 size = _renderSource.Size() ? _renderSource.Size() : 1;
        u32 offset = page < _pages.size() ? _pages[page] : size;
        if (_syncPending)
            offset = _scrollStart; // the page numbers aren't known yet
        int permille = (int)((u64)offset * 1000 / size);
        if (_syncPending)
            snprintf(right, sizeof(right), "%d.%d%%", permille / 10, permille % 10);
        else if (_indexDone)
            snprintf(right, sizeof(right), "%u/%u  %d.%d%%", (unsigned)page + 1, (unsigned)_pages.size(), permille / 10, permille % 10);
        else
            snprintf(right, sizeof(right), "%u  %d.%d%%", (unsigned)page + 1, permille / 10, permille % 10);
        int rw = TextFont::MeasureUtf8(right);
        TextFont::DrawUtf8(canvas, w - _marginX - rw, y, right, kRampDim);
        int chapter = ChapterOfPage(page);
        if (chapter >= 0)
            TextFont::DrawString(canvas, _marginX, y, _chapters[chapter].title, kRampDim, w - 2 * _marginX - rw - 10);
    }
}

void TextReader::RenderEnd(const Canvas8& canvas)
{
    const char* text = T("— 全书完 —", "- The End -");
    int tw = TextFont::MeasureUtf8(text);
    TextFont::DrawUtf8(canvas, (canvas.width - tw) / 2, canvas.height / 2 - 20, text, kRampDim);
    const char* hint = T("按 B 返回，按 Y 打开菜单", "B to close, Y for the menu");
    int hw = TextFont::MeasureUtf8(hint);
    TextFont::DrawUtf8(canvas, (canvas.width - hw) / 2, canvas.height / 2 + 4, hint, kRampDim);
}

void TextReader::RenderSpread(bool toBack)
{
    if (!_syncPending)
        EnsurePage(_page + 1);
    ViewerScreen& first = FirstScreen();
    ViewerScreen& second = SecondScreen();
    if (_scrolled)
    {
        // scrolled by lines: the second screen goes on where the first one ends
        int n = 0;
        u32 next = Layout(_renderSource, _scrollStart, _lineBuf, n, false, _page);
        RenderLines(toBack ? first.Back() : first.Front(), _scrollStart, _page, true);
        if (next >= _renderSource.Size())
            RenderPage(toBack ? second.Back() : second.Front(), _pages.size(), false);
        else
            RenderLines(toBack ? second.Back() : second.Front(), next, _page + 1, false);
        _lastMinute = -1;
        return;
    }
    RenderPage(toBack ? first.Back() : first.Front(), _page, true);
    RenderPage(toBack ? second.Back() : second.Front(), _page + 1, false);
    _lastMinute = -1;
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
    u32 next = Layout(_renderSource, _flNextPos, _lineBuf, n, false, 0);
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

/// The margins and the footers sit on the other layer, still while the text moves under them.
void TextReader::DrawOverlay()
{
    for (int screen = 0; screen < 2; screen++)
    {
        ViewerScreen& s = screen == 0 ? FirstScreen() : SecondScreen();
        Canvas8 back = s.Back();
        u32* p = (u32*)back.pixels;
        for (int i = 0; i < 256 * 256 / 4; i++)
            p[i] = 0;
        back.FillRect(0, 0, back.width, _textTop, Bg());
        int end = _textTop + _lines * _lineHeight;
        back.FillRect(0, end, back.width, back.height - end, Bg());
        RenderFooter(back, screen == 0 ? _flPage : _flPage + 1, screen == 0);
    }
    _lastMinute = -1;
}

void TextReader::EnterSmooth()
{
    if (_smooth)
        return;
    FinishSlide();
    SyncIndex();
    u32 start = CurrentOffset();
    _flLo = 0;
    _flHi = -1;
    _flowC = 0;
    _flNextPos = start;
    _flLastBlank = true;
    _flAtPara = PrecededByNewline(_renderSource, start);
    _flEof = false;
    _flBof = false;
    _flFirstKnown = false;
    // the line the page starts with comes first, then the lines the screens show
    for (int i = 0; i < 2 * _lines + 3 && GenForward(); i++) { }
    if (_flHi < 0)
        return; // nothing to scroll
    for (int i = 0; i < 2 && GenBack(); i++) { }
    // a page start that is not where a line starts the flow (blank line before it): the
    // first generated line is where the position is
    _posFx = 0;
    _targetFx = 0;
    _autoAcc = 0;
    _smooth = true;
    _flPage = PageOfOffset(Flow(_flowC).start);
    for (int screen = 0; screen < 2; screen++)
    {
        Canvas8 canvas = (screen == 0 ? FirstScreen() : SecondScreen()).Front();
        canvas.height = 256;
        canvas.Fill(Bg());
        for (int n = _flowC + screen * _lines - 1; n <= _flowC + screen * _lines + _lines; n++)
            DrawFlowLine(screen, n);
    }
    DrawOverlay();
}

void TextReader::ExitSmooth()
{
    if (!_smooth)
        return;
    int lh256 = _lineHeight << 8;
    int c = (_posFx + lh256 / 2) / lh256;
    if (_posFx < 0)
        c = -((-_posFx + lh256 / 2) / lh256);
    if (c < _flLo) c = _flLo;
    if (c > _flHi) c = _flHi;
    u32 start = Flow(c).start;
    _smooth = false;
    _top.SetScroll(0, false);
    _bottom.SetScroll(0, false);
    EnsureOffset(start);
    _page = PageOfOffset(start);
    _scrollStart = start;
    _scrolled = _page >= _pages.size() || _pages[_page] != start;
    RenderSpread(false);
}

/// One line of scroll in \p direction from where the glide is heading.
void TextReader::ScrollLines(int direction)
{
    SyncIndex();
    if (_page >= _pages.size() && !_smooth)
        return;
    EnterSmooth();
    if (!_smooth)
        return;
    int lh256 = _lineHeight << 8;
    int base = _targetFx;
    int line = base >= 0 ? base / lh256 : -((-base + lh256 - 1) / lh256);
    int target = direction > 0 ? (line + 1) * lh256 : (base == line * lh256 ? line - 1 : line) * lh256;
    int limit = _lines * lh256;
    if (target - _posFx > limit) target = _posFx + limit;
    if (_posFx - target > limit) target = _posFx - limit;
    _targetFx = target;
    _autoFrames = 0;
    _dirtyPosition = true;
    _idleFrames = 0;
}

/// The ring takes the line that is about to come into view, the lines are made ahead.
void TextReader::SmoothStep(int direction)
{
    _flowC += direction;
    int c = _flowC;
    while (_flHi < c + 2 * _lines + 1 && GenForward()) { }
    while (_flLo > c - 2 && GenBack()) { }
    for (int screen = 0; screen < 2; screen++)
    {
        int n = direction > 0 ? c + screen * _lines + _lines : c + screen * _lines - 1;
        DrawFlowLine(screen, n);
    }
    u32 page = PageOfOffset(Flow(c).start);
    if (page != _flPage)
    {
        _flPage = page;
        DrawOverlay();
    }
}

void TextReader::SmoothFrame()
{
    int lh256 = _lineHeight << 8;
    int autoSeconds = kAutoSeconds[_settings.autoTurn];
    int d = _targetFx - _posFx;
    if (d == 0 && autoSeconds > 0 && _menuKind == MenuKind::None)
    {
        // a page's height over the seconds it is given, a fraction of a row a frame
        int rate = _lines * lh256 / (autoSeconds * 60);
        _posFx += rate < 1 ? 1 : rate;
        _targetFx = _posFx;
        _dirtyPosition = true;
        _idleFrames = 0;
    }
    else if (d != 0)
    {
        int step = d / 4;
        if (step > 0 && step < 96) step = d < 96 ? d : 96;
        if (step < 0 && step > -96) step = d > -96 ? d : -96;
        if (step > 7 * 256) step = 7 * 256;
        if (step < -7 * 256) step = -7 * 256;
        _posFx += step;
    }
    // lines that came into view
    int c = _posFx >= 0 ? _posFx / lh256 : -((-_posFx + lh256 - 1) / lh256);
    // the ends of the book stop it: the last line lands on the bottom of the second screen
    int minC = _flFirstKnown ? _flFirstIdx : -0x7FFFFFF;
    int maxC = _flEof ? _flHi - (2 * _lines - 1) : 0x7FFFFFF;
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

void TextReader::FinishSlide()
{
    if (_slideFrame < 0)
        return;
    _top.SwapLayers();
    _bottom.SwapLayers();
    _slideFrame = -1;
}

u32 TextReader::CurrentOffset() const
{
    if (_smooth)
        return Flow(_flowC).start;
    if (_scrolled)
        return _scrollStart;
    return _page < _pages.size() ? _pages[_page] : 0;
}

u32 TextReader::PrevLineStart(u32 start)
{
    if (_pages.empty())
        return start;
    u32 page = PageOfOffset(start);
    int n = 0;
    if (_pages[page] == start)
    {
        // the first line of a page: the one before is the last of the page before
        if (page == 0)
            return start;
        page--;
        Layout(_renderSource, _pages[page], _lineBuf, n, false, page);
        return n > 0 ? _lineBuf[n - 1].start : start;
    }
    Layout(_renderSource, _pages[page], _lineBuf, n, false, page);
    u32 best = start;
    for (int i = 0; i < n; i++)
    {
        if (_lineBuf[i].start < start)
            best = _lineBuf[i].start;
    }
    return best;
}

void TextReader::Turn(int direction)
{
    ExitSmooth();
    FinishSlide();
    SyncIndex();
    if (_scrolled)
    {
        // between pages: the next spread starts where the second screen ends, the one before
        // two screens of lines back from here
        u32 newStart;
        if (direction > 0)
        {
            int n = 0, n2 = 0;
            u32 next = Layout(_renderSource, _scrollStart, _lineBuf, n, false, _page);
            u32 next2 = Layout(_renderSource, next, _lineBuf, n2, false, _page + 1);
            if (next >= _renderSource.Size() || next2 >= _renderSource.Size())
                return; // the end is showing
            newStart = next2;
        }
        else
        {
            newStart = _scrollStart;
            for (int i = 0; i < 2 * _lines; i++)
            {
                u32 previous = PrevLineStart(newStart);
                if (previous >= newStart)
                    break;
                newStart = previous;
            }
            if (newStart >= _scrollStart)
                return;
        }
        EnsureOffset(newStart);
        _page = PageOfOffset(newStart);
        _scrollStart = newStart;
        _scrolled = _page >= _pages.size() || _pages[_page] != newStart;
        RenderSpread(true);
        _slideDir = direction;
        _slideFrame = 0;
        _autoFrames = 0;
        _toastFrames = 0;
        KeySounds::Play(KeySounds::Sound::Move);
        _dirtyPosition = true;
        _idleFrames = 0;
        return;
    }
    u32 target;
    if (direction > 0)
    {
        EnsurePage(_page + 2);
        if (_page + 2 >= _pages.size() && _indexDone)
        {
            if (_page + 1 >= _pages.size())
                return; // the end is showing
            // the last page alone: show it with the end page
        }
        target = _page + 2;
        if (target >= _pages.size())
            target = _pages.size() - 1 > _page ? _pages.size() - 1 : _page + 1;
    }
    else
    {
        if (_page == 0)
            return;
        target = _page >= 2 ? _page - 2 : 0;
    }
    _page = target;
    RenderSpread(true);
    _slideDir = direction;
    _slideFrame = 0;
    _autoFrames = 0;
    _toastFrames = 0;
    KeySounds::Play(KeySounds::Sound::Move);
    _dirtyPosition = true;
    _idleFrames = 0;
}

void TextReader::JumpToPage(u32 page)
{
    ExitSmooth();
    FinishSlide();
    _syncPending = false;
    _scrolled = false;
    EnsurePage(page);
    if (page >= _pages.size())
        page = _pages.empty() ? 0 : _pages.size() - 1;
    int dir = page >= _page ? 1 : -1;
    _page = page;
    RenderSpread(true);
    _slideDir = dir;
    _slideFrame = 0;
    _dirtyPosition = true;
    _idleFrames = 0;
}

void TextReader::Relayout()
{
    ExitSmooth();
    u32 offset = (_page < _pages.size() || _syncPending) ? CurrentOffset() : 0;
    FinishSlide();
    _top.SetRotation((ViewerScreen::Rotation)_settings.rotation);
    _bottom.SetRotation((ViewerScreen::Rotation)_settings.rotation);
    _input.SetRotation(_settings.rotation);
    ConfigureLayout();
    ResetIndex();
    // the text is shown at once from where it was; the book is laid out behind it (a page at a
    // time in Update), and the page numbers are put right when that has reached this place
    IndexStep(24);
    _scrollStart = offset;
    _syncOffset = offset;
    if (_indexDone || _indexPos > offset)
    {
        _syncPending = true;
        FinishSync();
        return;
    }
    _syncPending = true;
    _page = _pages.size();
    _scrolled = true;
    RenderSpread(false);
}

/// The layout of the book has reached the pending place: the page and its number are known.
void TextReader::FinishSync()
{
    if (!_syncPending)
        return;
    _syncPending = false;
    _page = PageOfOffset(_syncOffset);
    _scrollStart = _syncOffset;
    _scrolled = _page < _pages.size() && _pages[_page] != _syncOffset;
    RenderSpread(false);
}

/// Waits (with the progress card) for the layout to reach the pending place, for what needs the page numbers.
void TextReader::SyncIndex()
{
    if (!_syncPending)
        return;
    EnsureOffset(_syncOffset);
    FinishSync();
}

/// Turns the text to \p rotation. A half turn keeps its shape, so the pages stay and only the drawing is
/// turned over; a quarter turn changes the width, and the book is laid out again.
void TextReader::Rotate(int rotation)
{
    rotation &= 3;
    const bool sameShape = (_settings.rotation == 0 || _settings.rotation == 3) == (rotation == 0 || rotation == 3);
    _settings.rotation = rotation;
    SaveSettings();
    if (!sameShape)
    {
        Relayout();
        return;
    }
    ExitSmooth();
    FinishSlide();
    _top.SetRotation((ViewerScreen::Rotation)rotation);
    _bottom.SetRotation((ViewerScreen::Rotation)rotation);
    _input.SetRotation(rotation);
    RenderSpread(false);
}

// ---------------------------------------------------------------- menus

void TextReader::RootRow(void* ctx, int index, char* label, u32 labelSize, char* value, u32 valueSize)
{
    TextReader* r = (TextReader*)ctx;
    bool zh = r->_zh;
    static const char* const kAutoZh[] = { "关", "5 秒", "10 秒", "20 秒", "30 秒" };
    static const char* const kAutoEn[] = { "Off", "5 s", "10 s", "20 s", "30 s" };
    static const char* const kRotZh[] = { "正常", "向左转", "向右转", "倒置" };
    static const char* const kRotEn[] = { "Upright", "Left", "Right", "Upside down" };
    static const char* const kSpaceZh[] = { "紧凑", "标准", "宽松", "很宽" };
    static const char* const kSpaceEn[] = { "Compact", "Normal", "Loose", "Wide" };
    static const char* const kThemeZh[] = { "日间", "夜间", "羊皮纸", "书页", "护眼", "无背光屏", "终端", "樱花", "跟随界面" };
    static const char* const kThemeEn[] = { "Day", "Night", "Parchment", "Book", "Eye care", "Unlit LCD", "Terminal", "Sakura", "Interface" };
    static const char* const kEnc[] = { "UTF-8", "UTF-8", "GBK", "UTF-16", "UTF-16 BE" };
    switch (index)
    {
        case 0:
            StringUtil::Copy(label, zh ? "目录" : "Contents", labelSize);
            if (r->_indexDone)
                snprintf(value, valueSize, zh ? "%d 章" : "%d", (int)r->_chapters.size());
            else
                snprintf(value, valueSize, zh ? "%d 章…" : "%d...", (int)r->_chapters.size());
            break;
        case 1:
            StringUtil::Copy(label, zh ? "书签" : "Bookmarks", labelSize);
            snprintf(value, valueSize, "%d", (int)r->_bookmarks.size());
            break;
        case 2:
            StringUtil::Copy(label, zh ? "跳到进度" : "Go to", labelSize);
            snprintf(value, valueSize, "◀ %d%% ▶", r->_gotoPercent);
            break;
        case 3:
            StringUtil::Copy(label, zh ? "自动滚动" : "Auto scroll", labelSize);
            StringUtil::Copy(value, (zh ? kAutoZh : kAutoEn)[r->_settings.autoTurn], valueSize);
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
            StringUtil::Copy(label, zh ? "另存为 UTF-8" : "Save as UTF-8", labelSize);
            break;
        case 10:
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
    snprintf(value, valueSize, "%u", (unsigned)c.page + 1);
}

void TextReader::BookmarkRow(void* ctx, int index, char* label, u32 labelSize, char* value, u32 valueSize)
{
    TextReader* r = (TextReader*)ctx;
    if (index == 0)
    {
        StringUtil::Copy(label, r->_zh ? "+ 在这一页加书签" : "+ Bookmark this page", labelSize);
        return;
    }
    u32 offset = r->_bookmarks[index - 1];
    u32 size = r->_renderSource.Size() ? r->_renderSource.Size() : 1;
    int permille = (int)((u64)offset * 1000 / size);
    u32 page = r->PageOfOffset(offset);
    int chapter = r->ChapterOfPage(page);
    if (chapter >= 0)
        ChapterRow(ctx, chapter, label, labelSize, value, valueSize);
    else
        snprintf(label, labelSize, r->_zh ? "书签 %d" : "Bookmark %d", index);
    snprintf(value, valueSize, "%d.%d%%", permille / 10, permille % 10);
}

void TextReader::OpenMenu(MenuKind kind)
{
    ExitSmooth();
    _menuKind = kind;
    _menuClosing = false;
    switch (kind)
    {
        case MenuKind::Root:
        {
            u32 size = _renderSource.Size() ? _renderSource.Size() : 1;
            _gotoPercent = (int)((u64)(_page < _pages.size() ? CurrentOffset() : 0) * 100 / size);
            _menu.Open(T("阅读菜单", "Reader"), T("B 返回", "B back"), 11, RootRow, this, _menu.IsOpen() ? _menu.GetSelected() : 0);
            break;
        }
        case MenuKind::Chapters:
        {
            SyncIndex();
            int current = ChapterOfPage(_page);
            _menu.Open(T("目录", "Contents"), _indexDone ? "" : T("还在扫描", "still reading"),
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
    _toastFrames = 120;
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
                u32 offset = (u32)((u64)_renderSource.Size() * _gotoPercent / 100);
                _menuKind = MenuKind::None;
                _menu.Close();
                _menuAnim = 0;
                EnsureOffset(offset);
                JumpToPage(PageOfOffset(offset));
            }
            break;
        }
        case 3:
            _settings.autoTurn = (_settings.autoTurn + (delta < 0 ? 4 : 1)) % 5;
            _autoFrames = 0;
            SaveSettings();
            break;
        case 4:
            _menuKind = MenuKind::None;
            _menu.Close();
            _menuAnim = 0;
            Rotate(_settings.rotation + (delta < 0 ? 3 : 1));
            break;
        case 5:
            _settings.spacing = (_settings.spacing + (delta < 0 ? 3 : 1)) % 4;
            SaveSettings();
            _menuKind = MenuKind::None;
            _menu.Close();
            _menuAnim = 0;
            Relayout();
            break;
        case 6:
            _settings.theme = (_settings.theme + (delta < 0 ? READER_THEMES - 1 : 1)) % READER_THEMES;
            ApplyTheme();
            SaveSettings();
            break;
        case 7:
            _encodingChoice = (_encodingChoice + (delta < 0 ? 4 : 1)) % 5;
            ApplyEncoding();
            _dirtyPosition = true;
            _menuKind = MenuKind::None;
            _menu.Close();
            _menuAnim = 0;
            Relayout();
            break;
        case 8:
            _settings.full = !_settings.full;
            SaveSettings();
            _menuKind = MenuKind::None;
            _menu.Close();
            _menuAnim = 0;
            Relayout();
            break;
        case 9:
            if (delta == 0)
            {
                _menuKind = MenuKind::None;
                _menu.Close();
                _menuAnim = 0;
                SaveAsUtf8();
            }
            break;
        case 10:
            if (delta == 0)
                _exit = true;
            break;
    }
    _menu.Invalidate();
}

void TextReader::HandleMenu()
{
    Point touch = _bottom.ToPage(_input.TouchPos());
    ViewerMenu::Action action = _menu.Update(_input, _input.TouchDown(), touch, _bottom.Height());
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
                u32 page = _chapters[_menu.GetSelected()].page;
                _menuKind = MenuKind::None;
                _menu.Close();
                _menuAnim = 0;
                JumpToPage(page);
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
                    _menuKind = MenuKind::None;
                    _menu.Close();
                    _menuAnim = 0;
                    Toast(T("已加书签", "Bookmarked"));
                }
                else
                {
                    u32 offset = _bookmarks[sel - 1];
                    _menuKind = MenuKind::None;
                    _menu.Close();
                    _menuAnim = 0;
                    EnsureOffset(offset);
                    JumpToPage(PageOfOffset(offset));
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
        Toast(T("无法写入 SD 卡", "Can't write to the SD card"));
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
    if (!_indexDone)
    {
        // carry on where indexing stopped, nothing else changed
    }
    RenderSpread(false);
    const char* name = strrchr(outPath, '/');
    char msg[64];
    if (ok)
        snprintf(msg, sizeof(msg), T("已存为 %s", "Saved %s"), name ? name + 1 : outPath);
    else
        StringUtil::Copy(msg, T("SD 卡写满了？没存完", "Couldn't finish writing"), sizeof(msg));
    Toast(msg);
}

// ---------------------------------------------------------------- frame

bool TextReader::Update()
{
    if (_exit)
        return false;
    Clock::Poll();

    // keep laying out the rest of the book in the background
    if (!_indexDone && _slideFrame < 0)
    {
        IndexStep(6);
        if (_menuKind == MenuKind::Chapters)
            _menu.SetRowCount(_chapters.size());
    }
    // the layout has caught up with where a turned page was shown: its number is known now
    if (_syncPending && _slideFrame < 0 && !_smooth && _menuKind == MenuKind::None && (_indexDone || _indexPos > _syncOffset))
        FinishSync();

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
            Rotate(_settings.rotation + 1);
        }
        else if (down & (ViewerInput::Y | ViewerInput::X | ViewerInput::Start))
            OpenMenu(MenuKind::Root);
        // Left and Right turn the page, Up and Down move the text a line; the directions are the
        // page's own (ViewerInput maps them when the console is held turned)
        else if (rep & (ViewerInput::A | ViewerInput::Right | ViewerInput::R))
            Turn(1);
        else if (rep & (ViewerInput::Left | ViewerInput::L))
            Turn(-1);
        else if (rep & ViewerInput::Down)
            ScrollLines(1);
        else if (rep & ViewerInput::Up)
            ScrollLines(-1);
        else if (_input.TouchDown())
        {
            Point p = _bottom.ToPage(_input.TouchPos());
            int w = _bottom.Width();
            bool bottomIsSecond = _settings.rotation < 2;
            if (p.x < w * 2 / 5)
                Turn(bottomIsSecond ? -1 : -1);
            else if (p.x > w * 3 / 5)
                Turn(1);
            else
                OpenMenu(MenuKind::Root);
        }
    }

    // automatic reading: the text glides up slowly
    int autoSeconds = kAutoSeconds[_settings.autoTurn];
    if (autoSeconds > 0 && _menuKind == MenuKind::None && _slideFrame < 0 && !_smooth && _page < _pages.size())
        EnterSmooth();
    if (_smooth)
        SmoothFrame();

    // the clock in the footer
    Clock::Now now;
    if (_slideFrame < 0 && Clock::Get(now) && now.minute != _lastMinute)
    {
        _lastMinute = now.minute;
        if (_smooth)
            RenderFooter(FirstScreen().Back(), _flPage, true);
        else
            RenderFooter(FirstScreen().Front(), _page, true);
    }

    // save the place once the reader has stayed on a page for a while
    if (_dirtyPosition && ++_idleFrames > 300)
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
        else if (_menuAnim < 10)
            _menuAnim++;
        if (_menu.IsOpen() && _menu.IsDirty())
        {
            _menu.Draw(_bottom.Menu());
            _bottom.SwapMenu(); // drawn out of sight, shown whole
        }
    }
    else if (_menuAnim > 0 && !_menu.IsOpen())
        _menuAnim = 0;

    if (_slideFrame >= 0)
    {
        _slideFrame++;
        if (_slideFrame > kSlideFrames)
            FinishSlide();
    }
    return true;
}

void TextReader::Apply()
{
    int frontShift = 0, backShift = 0;
    bool back = false;
    if (_slideFrame >= 0)
    {
        int t = _slideFrame * 256 / kSlideFrames;
        int inv = 256 - t;
        int e = 256 - (inv * inv / 256) * inv / 256; // ease out cubic
        int w = _top.Width();
        int moved = w * e / 256;
        frontShift = _slideDir * moved;
        backShift = -_slideDir * (w - moved);
        back = true;
    }
    bool menu = _menuKind != MenuKind::None;
    int menuShift = 0;
    int darken = 0;
    if (menu)
    {
        int sheet = _menu.SheetHeight(_bottom.Height());
        int t = _menuAnim * 256 / 10;
        int inv = 256 - t;
        int e = 256 - (inv * inv / 256) * inv / 256;
        menuShift = -sheet * (256 - e) / 256;
        darken = 9 * e / 256;
    }
    bool toast = !menu && _toastFrames > 0;
    // smooth scrolling keeps the margins and footers on the other layer
    if (_smooth && _slideFrame < 0)
        back = true;
    _top.Apply(frontShift, backShift, back, 0, false, 0);
    _bottom.Apply(frontShift, backShift, back && !menu && !toast, menuShift, menu || toast, darken);
}
