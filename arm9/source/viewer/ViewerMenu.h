#pragma once
#include "common.h"
#include "ViewerGfx.h"
#include "ViewerInput.h"

/// A sheet of rows that slides up over the bottom screen: the reader's and the picture
/// viewer's menus, the chapter list and the bookmarks. Rows come from a callback, so a
/// list of thousands of chapters costs nothing until a row is shown.
class ViewerMenu
{
public:
    enum class Action
    {
        None,
        Activate,   // A or a tap on a row
        Left,       // left on the selected row
        Right,
        Back,       // B or a tap above the sheet
        Delete      // X
    };

    using RowFunc = void (*)(void* context, int index, char* label, u32 labelSize, char* value, u32 valueSize);

    void Open(const char* title, const char* hint, int rowCount, RowFunc rowFunc, void* context, int selected = 0);
    void SetRowCount(int rowCount);
    void Close() { _open = false; }
    bool IsOpen() const { return _open; }
    int GetSelected() const { return _selected; }
    void SetSelected(int index);

    /// Handles a frame of input. touch is in page coordinates of the bottom screen.
    Action Update(const ViewerInput& input, bool touchDown, Point touch, int canvasHeight);

    /// Redraws the sheet; the slide (0 = in place, 1 = gone) is done with the layer.
    void Draw(const vgfx::Canvas8& canvas);
    /// Whether the highlight or the list is still moving, so the sheet needs drawing.
    bool IsMoving() const;
    void Invalidate() { _dirty = true; }
    bool IsDirty() const { return _dirty || IsMoving(); }

    int SheetHeight(int canvasHeight) const;

    static constexpr int kRowHeight = 22;
    static constexpr int kHeaderHeight = 26;

private:
    int VisibleRows(int canvasHeight) const;
    void ClampScroll(int canvasHeight);

    bool _open = false;
    bool _dirty = true;
    char _title[64] = {};
    char _hint[48] = {};
    int _rowCount = 0;
    int _selected = 0;
    int _scrollRow = 0;          // first row shown
    int _highlightY = 0;         // 1/16 pixel, relative to the first row shown
    int _scrollY = 0;            // 1/16 pixel
    RowFunc _rowFunc = nullptr;
    void* _context = nullptr;
    int _lastCanvasHeight = 192;
};
