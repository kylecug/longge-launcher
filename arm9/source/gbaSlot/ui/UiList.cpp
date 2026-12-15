#include "common.h"
#include "UiList.h"

using namespace ui;

void UiList::SetView(int x, int y, int w, int h, int rowH)
{
    _x = x;
    _y = y;
    _w = w;
    _h = h;
    _rowH = rowH;
}

int UiList::MaxScroll() const
{
    int total = _count * _rowH;
    return total > _h ? total - _h : 0;
}

void UiList::ClampScroll()
{
    int max = MaxScroll() << 4;
    if (_scrollTarget16 > max) _scrollTarget16 = max;
    if (_scrollTarget16 < 0) _scrollTarget16 = 0;
}

void UiList::KeepInView()
{
    // keep a whole row around the cursor in view when there is one (long
    // lists only), and stop on whole rows like a game menu does
    int top = _cursor * _rowH;
    int bottom = top + _rowH;
    int margin = _count * _rowH > _h && VisibleRows() >= 5 ? _rowH : 0;
    int view = _scrollTarget16 >> 4;
    if (top - margin < view)
        view = top - margin;
    else if (bottom + margin > view + _h)
        view = bottom + margin - _h;
    _scrollTarget16 = SnapRow(view) << 4;
    ClampScroll();
}

int UiList::SnapRow(int px) const
{
    return (px + _rowH / 2) / _rowH * _rowH;
}

void UiList::Reset(int count, int cursor)
{
    _count = count;
    _cursor = cursor < 0 ? 0 : cursor >= count ? (count > 0 ? count - 1 : 0) : cursor;
    _scrollTarget16 = 0;
    KeepInView();
    // centre the cursor when jumping into a long list
    if (count * _rowH > _h && _cursor * _rowH > _h / 2)
    {
        _scrollTarget16 = SnapRow(_cursor * _rowH + _rowH / 2 - _h / 2) << 4;
        ClampScroll();
    }
    _scroll16 = _scrollTarget16;
    _cursor16 = (_cursor * _rowH) << 4;
    _dragging = false;
}

void UiList::SetCount(int count)
{
    _count = count;
    if (_cursor >= count)
        _cursor = count > 0 ? count - 1 : 0;
    ClampScroll();
    KeepInView();
}

void UiList::SetCursor(int index, bool animate)
{
    if (_count <= 0)
        return;
    if (index < 0) index = 0;
    if (index >= _count) index = _count - 1;
    _cursor = index;
    KeepInView();
    if (!animate)
    {
        _scroll16 = _scrollTarget16;
        _cursor16 = (_cursor * _rowH) << 4;
    }
}

UiList::Action UiList::HandleInput(bool pageKeys)
{
    const Input& in = In();
    if (_count <= 0)
        return NONE;
    int before = _cursor;
    int page = VisibleRows() > 1 ? VisibleRows() - 1 : 1;
    if (Repeat(key::Up))
        SetCursor(_cursor == 0 && In().pressed & key::Up ? _count - 1 : _cursor - 1);
    else if (Repeat(key::Down))
        SetCursor(_cursor == _count - 1 && In().pressed & key::Down ? 0 : _cursor + 1);
    else if (pageKeys && Repeat(key::Left))
        SetCursor(_cursor - page);
    else if (pageKeys && Repeat(key::Right))
        SetCursor(_cursor + page);
    if (_cursor != before)
    {
        Play(Sfx::Move);
        return MOVED;
    }
    if (Pressed(key::A))
        return OPEN;

    // the pen: a tap picks a row, a tap on the picked row opens it; a drag scrolls
    if (in.penDown)
    {
        _penInside = HitTest(in.x, in.y, _x, _y, _w, _h);
        _dragging = false;
        _dragStartY = in.y;
        _dragStartScroll = _scrollTarget16;
    }
    if (_penInside && in.touching)
    {
        int moved = in.y - _dragStartY;
        if (!_dragging && (moved > 6 || moved < -6) && MaxScroll() > 0)
            _dragging = true;
        if (_dragging)
        {
            _scrollTarget16 = _dragStartScroll - (moved << 4);
            ClampScroll();
            _scroll16 = _scrollTarget16;
            // (Animate sees the new scroll against _scrollDrawn)
        }
    }
    if (_penInside && in.penUp)
    {
        _penInside = false;
        if (_dragging)
        {
            // the list glides on to the nearest whole row
            _dragging = false;
            _scrollTarget16 = SnapRow(_scrollTarget16 >> 4) << 4;
            ClampScroll();
            return NONE;
        }
        // a tap (the pen came up where it went down)
        int row = (in.downY - _y + ScrollPx()) / _rowH;
        if (in.downY >= _y && row >= 0 && row < _count)
        {
            if (row == _cursor)
                return OPEN;
            _cursor = row;
            KeepInView();
            Play(Sfx::Move);
            return MOVED;
        }
    }
    return NONE;
}

int UiList::Animate()
{
    int scroll = ScrollPx(), cursor = _cursor16;
    _scroll16 = Ease(_scroll16, _scrollTarget16, 4);
    _cursor16 = Ease(_cursor16, (_cursor * _rowH) << 4, 4);
    int moved = 0;
    // the rows move only when the scroll moves a whole pixel
    if (scroll != ScrollPx() || _scrollDrawn != ScrollPx())
        moved |= ANIM_SCROLL;
    _scrollDrawn = ScrollPx();
    if (cursor != _cursor16)
        moved |= ANIM_CURSOR;
    return moved;
}

int UiList::FirstRow() const
{
    int row = ScrollPx() / _rowH;
    return row < 0 ? 0 : row;
}

int UiList::RowY(int index) const
{
    return _y + index * _rowH - ScrollPx();
}

int UiList::CursorY() const
{
    return _y + Px(_cursor16) - ScrollPx();
}

void UiList::DrawScrollBar(UiCanvas& c) const
{
    ScrollBar(c, _x + _w - 4, _y + 2, _h - 4, _count * _rowH, _h, ScrollPx());
}
