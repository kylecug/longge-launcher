#include "common.h"
#include <string.h>
#include "core/StringUtil.h"
#include "ViewerMenu.h"

using namespace vgfx;

void ViewerMenu::Open(const char* title, const char* hint, int rowCount, RowFunc rowFunc, void* context, int selected)
{
    StringUtil::Copy(_title, title, sizeof(_title));
    StringUtil::Copy(_hint, hint ? hint : "", sizeof(_hint));
    _rowCount = rowCount;
    _rowFunc = rowFunc;
    _context = context;
    _open = true;
    _dirty = true;
    _selected = selected < 0 ? 0 : (selected >= rowCount ? (rowCount > 0 ? rowCount - 1 : 0) : selected);
    int visible = VisibleRows(_lastCanvasHeight);
    _scrollRow = _selected - visible / 2;
    ClampScroll(_lastCanvasHeight);
    _scrollY = _scrollRow * kRowHeight * 16;
    _highlightY = _selected * kRowHeight * 16;
}

void ViewerMenu::SetRowCount(int rowCount)
{
    _rowCount = rowCount;
    if (_selected >= rowCount)
        _selected = rowCount > 0 ? rowCount - 1 : 0;
    ClampScroll(_lastCanvasHeight);
    _dirty = true;
}

int ViewerMenu::SheetHeight(int canvasHeight) const
{
    int want = kHeaderHeight + (_rowCount < 1 ? 1 : _rowCount) * kRowHeight + 8;
    int max = canvasHeight - 14;
    return want < max ? want : max;
}

int ViewerMenu::VisibleRows(int canvasHeight) const
{
    return (SheetHeight(canvasHeight) - kHeaderHeight - 8) / kRowHeight;
}

void ViewerMenu::ClampScroll(int canvasHeight)
{
    int visible = VisibleRows(canvasHeight);
    if (_selected < _scrollRow)
        _scrollRow = _selected;
    if (_selected >= _scrollRow + visible)
        _scrollRow = _selected - visible + 1;
    int maxScroll = _rowCount - visible;
    if (maxScroll < 0)
        maxScroll = 0;
    if (_scrollRow > maxScroll)
        _scrollRow = maxScroll;
    if (_scrollRow < 0)
        _scrollRow = 0;
}

void ViewerMenu::SetSelected(int index)
{
    if (_rowCount <= 0)
        return;
    if (index < 0)
        index = 0;
    if (index >= _rowCount)
        index = _rowCount - 1;
    _selected = index;
    ClampScroll(_lastCanvasHeight);
    _dirty = true;
}

ViewerMenu::Action ViewerMenu::Update(const ViewerInput& input, bool touchDown, Point touch, int canvasHeight)
{
    _lastCanvasHeight = canvasHeight;
    u32 rep = input.Repeat();
    u32 down = input.Pressed();
    if (rep & ViewerInput::Up)
    {
        SetSelected(_selected > 0 ? _selected - 1 : _rowCount - 1);
        return Action::None;
    }
    if (rep & ViewerInput::Down)
    {
        SetSelected(_selected < _rowCount - 1 ? _selected + 1 : 0);
        return Action::None;
    }
    int visible = VisibleRows(canvasHeight);
    if (rep & ViewerInput::L)
    {
        SetSelected(_selected - visible);
        return Action::None;
    }
    if (rep & ViewerInput::R)
    {
        SetSelected(_selected + visible);
        return Action::None;
    }
    if (rep & ViewerInput::Left)
        return Action::Left;
    if (rep & ViewerInput::Right)
        return Action::Right;
    if (down & ViewerInput::A)
        return Action::Activate;
    if (down & ViewerInput::B)
        return Action::Back;
    if (down & ViewerInput::X)
        return Action::Delete;
    if (touchDown)
    {
        int sheetTop = canvasHeight - SheetHeight(canvasHeight);
        if (touch.y < sheetTop)
            return Action::Back;
        int rowY = touch.y - sheetTop - kHeaderHeight + _scrollRow * kRowHeight;
        if (rowY >= 0)
        {
            int row = rowY / kRowHeight;
            if (row < _rowCount)
            {
                bool same = row == _selected;
                SetSelected(row);
                if (same)
                    return Action::Activate;
            }
        }
    }
    return Action::None;
}

bool ViewerMenu::IsMoving() const
{
    return _highlightY != _selected * kRowHeight * 16 || _scrollY != _scrollRow * kRowHeight * 16;
}

static int approach(int value, int target)
{
    int diff = target - value;
    if (diff == 0)
        return value;
    int step = diff * 3 / 8;
    if (step == 0)
        step = diff > 0 ? 1 : -1;
    if (diff > 0 && step < 8 && diff >= 8)
        step = 8;
    if (diff < 0 && step > -8 && diff <= -8)
        step = -8;
    return value + step;
}

void ViewerMenu::Draw(const Canvas8& canvas)
{
    _lastCanvasHeight = canvas.height;
    _highlightY = approach(_highlightY, _selected * kRowHeight * 16);
    _scrollY = approach(_scrollY, _scrollRow * kRowHeight * 16);
    _dirty = false;

    int w = canvas.width;
    int sheetH = SheetHeight(canvas.height);
    int top = canvas.height - sheetH;
    // everything above the sheet lets the page show through
    canvas.FillRect(0, 0, w, top, kClear);
    // sheet with rounded top corners
    u8 panel = kRampPanelText;
    canvas.FillRect(0, top + 10, w, sheetH - 10, panel);
    for (int y = 0; y < 10; y++)
    {
        static const u8 kInset[10] = { 7, 5, 3, 2, 2, 1, 1, 0, 0, 0 };
        int inset = kInset[y];
        canvas.FillRect(0, top + y, inset, 1, kClear);
        canvas.FillRect(inset, top + y, w - 2 * inset, 1, panel);
        canvas.FillRect(w - inset, top + y, inset, 1, kClear);
    }
    // grab handle, title and hint
    canvas.FillRect(w / 2 - 14, top + 4, 28, 3, kRampTrack + 10);
    TextFont::DrawUtf8(canvas, 12, top + 8, _title, kRampPanelText, w - 24 - TextFont::MeasureUtf8(_hint) - 8);
    if (_hint[0])
    {
        int hw = TextFont::MeasureUtf8(_hint);
        TextFont::DrawUtf8(canvas, w - 12 - hw, top + 8, _hint, kRampPanelText);
    }
    canvas.FillRect(10, top + kHeaderHeight - 2, w - 20, 1, kRampTrack + 8);

    // rows, clipped to the list area
    int listTop = top + kHeaderHeight;
    int listH = sheetH - kHeaderHeight - 4;
    Canvas8 list = { canvas.pixels + listTop * 256, w, listH };
    int scroll = _scrollY / 16;
    int hy = _highlightY / 16 - scroll;
    if (_rowCount > 0)
        list.RoundRect(6, hy, w - 12, kRowHeight, 8, kRampPanelAccent);
    int first = scroll / kRowHeight;
    char label[96];
    char value[48];
    for (int i = first; i < _rowCount; i++)
    {
        int y = i * kRowHeight - scroll;
        if (y >= listH)
            break;
        label[0] = 0;
        value[0] = 0;
        if (_rowFunc)
            _rowFunc(_context, i, label, sizeof(label), value, sizeof(value));
        bool onHighlight = y + kRowHeight / 2 > hy && y + kRowHeight / 2 < hy + kRowHeight;
        u8 textRamp = onHighlight ? kRampOnAccent : kRampPanelText;
        // the values are in the text colour: the secondary colour of a theme is made for its page, and
        // on the panel it is as dark as the panel (night) or as light (day)
        u8 dimRamp = onHighlight ? kRampOnAccent : kRampPanelText;
        int valueW = value[0] ? TextFont::MeasureUtf8(value) : 0;
        if (value[0])
            TextFont::DrawUtf8(list, w - 16 - valueW, y + 4, value, dimRamp);
        TextFont::DrawUtf8(list, 16, y + 4, label, textRamp, w - 32 - (valueW ? valueW + 8 : 0));
    }
    // scroll bar
    int visible = VisibleRows(canvas.height);
    if (_rowCount > visible)
    {
        int trackH = listH - 4;
        int barH = trackH * visible / _rowCount;
        if (barH < 8)
            barH = 8;
        int maxScroll = (_rowCount - visible) * kRowHeight;
        int barY = maxScroll > 0 ? (trackH - barH) * scroll / maxScroll : 0;
        list.FillRect(w - 4, 2, 2, trackH, kRampTrack + 6);
        list.FillRect(w - 4, 2 + barY, 2, barH, kRampPanelAccent + 12);
    }
}
