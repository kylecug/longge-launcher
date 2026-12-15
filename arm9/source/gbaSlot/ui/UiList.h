#pragma once
#include "Ui.h"

/// @brief A scrolling list on the bottom screen: the cursor highlight glides
///        between rows, the list scrolls smoothly, the pen can tap a row (a
///        second tap opens it) or drag the list. Pages draw the rows.
class UiList
{
public:
    enum Action { NONE, MOVED, OPEN };

    void SetView(int x, int y, int w, int h, int rowH);
    /// @brief A new list: cursor on index, shown at once (no glide).
    void Reset(int count, int cursor = 0);
    void SetCount(int count);
    /// @brief Moves the cursor, keeping it in view.
    void SetCursor(int index, bool animate = true);

    /// @brief Up/down a row, left/right a page; the pen. Call once a frame.
    Action HandleInput(bool pageKeys = true);
    enum { ANIM_CURSOR = 1, ANIM_SCROLL = 2 };
    /// @brief Moves the glide and the scroll on: what moved (ANIM_ bits).
    ///        Only a scroll needs the rows drawn again; the cursor is the
    ///        hardware's.
    int Animate();

    int Count() const { return _count; }
    int Cursor() const { return _cursor; }
    int RowH() const { return _rowH; }
    int X() const { return _x; }
    int Y() const { return _y; }
    int W() const { return _w; }
    int H() const { return _h; }
    int VisibleRows() const { return _h / _rowH; }

    /// @brief The first row to draw and its y on the screen.
    int FirstRow() const;
    int RowY(int index) const;
    /// @brief The highlight's y on the screen.
    int CursorY() const;
    int ScrollPx() const { return ui::Px(_scroll16); }
    int MaxScroll() const;
    /// @brief Draws the scroll bar at the right edge of the view.
    void DrawScrollBar(UiCanvas& c) const;

private:
    int _x = 0, _y = 0, _w = 256, _h = 100, _rowH = 18;
    int _count = 0;
    int _cursor = 0;
    int _scroll16 = 0, _scrollTarget16 = 0;
    int _cursor16 = 0; // the highlight's y in the list, 1/16 px
    int _scrollDrawn = -1; // the scroll the rows were last given at
    bool _dragging = false;
    int _dragStartY = 0, _dragStartScroll = 0;
    bool _penInside = false;

    void KeepInView();
    int SnapRow(int px) const;
    void ClampScroll();
};
