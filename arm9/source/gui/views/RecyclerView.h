#pragma once
#include <memory>
#include "View.h"
#include "RecyclerAdapter.h"
#include "gui/FocusManager.h"
#include "animation/Spring.h"
#include "SelectionHighlight.h"
#include "RecyclerViewBase.h"

class RecyclerView : public RecyclerViewBase
{
    SHARED_ONLY(RecyclerView)

public:
    enum class Mode
    {
        /// @brief A single row that grows horizontally.
        HorizontalList,
        /// @brief A multi-row grid that grows horizontally.
        HorizontalGrid,
        /// @brief A single column that grows vertically.
        VerticalList,
        /// @brief A multi-column grid that grows vertically.
        VerticalGrid
    };

    ~RecyclerView();

    void SetAdapter(SharedPtr<const RecyclerAdapter> adapter, int initialSelectedIndex = 0) override;
    void InitVram(const VramContext& vramContext) override;
    void Update() override;
    void Draw(GraphicsContext& graphicsContext) override;
    void VBlank() override;

    Rectangle GetBounds() const override
    {
        return Rectangle(_position, _width, _height);
    }

    SharedPtr<View> MoveFocus(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source) override;

    bool HandleInput(const InputProvider& inputProvider, FocusManager& focusManager) override;
    void HandlePenDown(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenMove(const Point& touchPoint, FocusManager& focusManager) override;
    void HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager) override;

    void Focus(FocusManager& focusManager) override
    {
        if (_selectedItem)
        {
            focusManager.Focus(_selectedItem->view);
        }
        else
        {
            focusManager.Focus(SharedFromThis());
        }
    }

    int GetSelectedItem() const override
    {
        return _selectedItem ? _selectedItem->itemIdx : -1;
    }

    constexpr Mode GetMode() const { return _mode; }

    void SetPadding(int x, int y)
    {
        _xPadding = x;
        _yPadding = y;
    }

    /// @brief Makes up from the first item wrap to the last and down from the
    ///        last wrap to the first (vertical modes). The wrap only happens
    ///        when no surrounding view claims the focus first, so a view above
    ///        the list (like the cheats sheet's up button) keeps winning.
    ///        Off by default: the rom browser keeps its edge behavior.
    ///        Meant for single-column lists: a vertical grid would wrap from
    ///        every edge-row cell straight to the absolute first or last item,
    ///        dropping the column.
    void SetWrapAround(bool wrapAround)
    {
        _wrapAround = wrapAround;
    }

    void SetItemSpacing(int x, int y)
    {
        _xSpacing = x;
        _ySpacing = y;
    }

private:
    struct ViewPoolEntry
    {
        SharedPtr<View> view;
        int itemIdx;
    };

    int _width;
    int _height;
    Mode _mode;
    int _rows;
    int _columns;
    std::unique_ptr<ViewPoolEntry[]> _viewPool;
    u32 _viewPoolFreeCount;
    u32 _viewPoolTotalCount;
    int _xOffset;
    int _yOffset;
    int _xPadding;
    int _yPadding;
    int _xSpacing;
    int _ySpacing;
    int _itemWidth;
    int _itemHeight;
    u32 _itemCount;
    ViewPoolEntry* _selectedItem;
    int _curRangeStart;
    int _curRangeLength;
    /// @brief The scroll position, a spring so a held d-pad glides on.
    Spring _scroll;
    /// @brief The selection highlight's place in content pixels.
    Spring _highlightX;
    Spring _highlightY;
    bool _highlightValid = false;
    /// @brief 0 to 256: the highlight fades with the focus of the list.
    int _highlightVisibility = 0;
    /// @brief 0 to 256: in the grids the frame does not slide across the cells
    ///        (they would cover most of it on the way); it lands on the new cell
    ///        at once and settles in from a little larger as this grows.
    int _highlightPop = 256;
    /// @brief Off while the list is dragged by touch, so the selection may scroll away.
    bool _keepSelectionVisible = true;
    ISelectionHighlight* _selectionHighlight = nullptr;
    bool _penDown = false;
    Point _penDownPosition = Point(0, 0);
    bool _hasScrollStarted = false;
    int _penDownScrollOffset = 0;
    bool _wrapAround = false;

    RecyclerView(int x, int y, int width, int height, Mode mode);

    void UpdatePosition(ViewPoolEntry& viewPoolEntry);
    ViewPoolEntry* GetViewPoolEntryByItemIndex(int itemIdx);
    void BindRange(int start, int end);
    ViewPoolEntry* BindViewPoolEntry(int itemIdx);
    void ReleaseRange(int start, int end);
    void ReleaseViewPoolEntry(int itemIdx);
    void SetSelectedItem(int itemIdx);
    /// @brief Scrolls a page and returns the item a page away from the
    ///        selected one, in the same column; direction 1 is up, -1 down.
    int GetVerticalPageTarget(int direction);
    /// @brief Turns a page of a vertical list, for left and right.
    void PageVertical(int direction);
    int GetMaxScrollOffset();
    void SetScrollOffset(int offset, bool animate);
    void EnsureVisible(int itemIdx, bool animate);
    Point GetItemPosition(int itemIdx);
    void MoveHighlightTo(int itemIdx);
    void UpdateFocusAmounts();
    bool IsGrid() const { return _mode == Mode::VerticalGrid || _mode == Mode::HorizontalGrid; }
    /// @brief How far the selection is kept from the edges along the scroll axis.
    int GetEdgeMargin() const
    {
        return (_mode == Mode::HorizontalList || _mode == Mode::HorizontalGrid) ? _xPadding : _yPadding;
    }

    SharedPtr<View> MoveFocusHorizontal(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source);
    SharedPtr<View> MoveFocusVertical(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source);
};
