#include "common.h"
#include <algorithm>
#include "gui/materialDesign.h"
#include "gui/input/InputProvider.h"
#include "gui/FrameRate.h"
#include "RecyclerView.h"

RecyclerView::RecyclerView(int x, int y, int width, int height, Mode mode)
    : _width(width), _height(height), _mode(mode), _rows(0), _columns(0)
    , _viewPoolFreeCount(0), _viewPoolTotalCount(0)
    , _xOffset(0), _yOffset(0), _xPadding(0), _yPadding(0)
    , _xSpacing(0), _ySpacing(0), _itemWidth(0), _itemHeight(0)
    , _itemCount(0), _selectedItem(nullptr)
    , _curRangeStart(0), _curRangeLength(0)
{
    _position.x = x;
    _position.y = y;
}

RecyclerView::~RecyclerView()
{
    if (_adapter)
    {
        for (u32 i = _viewPoolFreeCount; i < _viewPoolTotalCount; i++)
        {
            _adapter->ReleaseView(_viewPool[i].view, _viewPool[i].itemIdx);
        }
        _adapter->ViewsReleased();
    }
}

void RecyclerView::SetAdapter(SharedPtr<const RecyclerAdapter> adapter, int initialSelectedIndex)
{
    if (_adapter)
    {
        _selectedItem = nullptr;
        for (u32 i = _viewPoolFreeCount; i < _viewPoolTotalCount; i++)
        {
            _adapter->ReleaseView(_viewPool[i].view, _viewPool[i].itemIdx);
        }
        _viewPool.reset();
        _viewPoolFreeCount = 0;
        _viewPoolTotalCount = 0;
        _xOffset = 0;
        _yOffset = 0;
        _scroll.Set(0);
        _highlightValid = false;
        _curRangeStart = 0;
        _curRangeLength = 0;
    }
    _adapter = std::move(adapter);
    _adapter->GetViewSize(_itemWidth, _itemHeight);
    _itemCount = _adapter->GetItemCount();
    _selectionHighlight = _adapter->GetSelectionHighlight();
    if (_mode == Mode::HorizontalList || _mode == Mode::HorizontalGrid)
    {
        if (_mode == Mode::HorizontalList)
        {
            _rows = 1;
        }
        else
        {
            _rows = std::max(1, _height / _itemHeight);
        }
        _columns = (_width + _xSpacing + _itemWidth - 1) / (_xSpacing + _itemWidth) + 1;
        _viewPoolTotalCount = _rows * (_columns + 1) + 1;
    }
    else
    {
        if (_mode == Mode::VerticalList)
        {
            _columns = 1;
        }
        else
        {
            _columns = std::max(1, _width / _itemWidth);
        }
        _rows = (_height + _ySpacing + _itemHeight - 1) / (_ySpacing + _itemHeight) + 1;
        _viewPoolTotalCount = (_rows + 1) * _columns + 1;
    }
    LOG_DEBUG("_rows: %d\n", _rows);
    LOG_DEBUG("_columns: %d\n", _columns);
    LOG_DEBUG("_viewPoolTotalCount: %d\n", _viewPoolTotalCount);
    _viewPool = std::unique_ptr<ViewPoolEntry[]>(new ViewPoolEntry[_viewPoolTotalCount]);
    for (u32 i = 0; i < _viewPoolTotalCount; i++)
    {
        _viewPool[i].view = _adapter->CreateView();
        _viewPool[i].view->SetParent(this);
        _viewPool[i].itemIdx = -1;
    }
    _viewPoolFreeCount = _viewPoolTotalCount;

    if (initialSelectedIndex < 0 || initialSelectedIndex >= (int)_itemCount)
    {
        initialSelectedIndex = 0;
    }
    EnsureVisible(initialSelectedIndex, false);

    if (_itemCount > 0)
    {
        SetSelectedItem(initialSelectedIndex);
    }
}

void RecyclerView::InitVram(const VramContext& vramContext)
{
    if (_selectionHighlight)
        _selectionHighlight->InitVram(vramContext);
    for (u32 i = 0; i < _viewPoolTotalCount; i++)
    {
        _viewPool[i].view->InitVram(vramContext);
    }
}

void RecyclerView::Update()
{
    if (_itemCount == 0)
    {
        return;
    }
    _scroll.Update(Spring::Speed::Glide);
    if (_highlightValid)
    {
        _highlightX.Update(Spring::Speed::Fast);
        _highlightY.Update(Spring::Speed::Fast);
    }

    // The scroll trails the selection a little; it must never trail so far
    // that the selected item leaves the screen, held d-pad or not.
    if (_keepSelectionVisible && _selectedItem && !_penDown)
    {
        auto itemPosition = GetItemPosition(_selectedItem->itemIdx);
        int maxScroll = GetMaxScrollOffset();
        // with the padding as a margin, so a frame or glow drawn around the
        // item stays on screen too
        int margin = GetEdgeMargin();
        if (_mode == Mode::HorizontalList || _mode == Mode::HorizontalGrid)
        {
            _scroll.Clamp(std::clamp(-itemPosition.x + margin, maxScroll, 0),
                std::clamp(-itemPosition.x + _width - _itemWidth - margin, maxScroll, 0));
        }
        else
        {
            _scroll.Clamp(std::clamp(-itemPosition.y + margin, maxScroll, 0),
                std::clamp(-itemPosition.y + _height - _itemHeight - margin, maxScroll, 0));
        }
    }

    // fade the highlight with the focus: about 130 ms either way
    {
        bool focused = _selectedItem && _selectedItem->view->IsFocused();
        int step = FrameRate::PerFrame(32);
        _highlightVisibility = focused
            ? std::min(256, _highlightVisibility + step)
            : std::max(0, _highlightVisibility - step);
        // the grid frame's landing: about 100 ms
        _highlightPop = std::min(256, _highlightPop + FrameRate::PerFrame(43));
    }

    int rangeStartIndex = 0;
    int rangeEndIndex = 0;
    if (_mode == Mode::HorizontalList || _mode == Mode::HorizontalGrid)
    {
        _xOffset = _scroll.GetValue();
        rangeStartIndex = ((-_xOffset - _xPadding) / (_xSpacing + _itemWidth) - 1) * _rows;
        rangeEndIndex = rangeStartIndex + (_columns + 1) * _rows;
    }
    else
    {
        _yOffset = _scroll.GetValue();
        rangeStartIndex = ((-_yOffset - _yPadding) / (_ySpacing + _itemHeight) - 1) * _columns;
        rangeEndIndex = rangeStartIndex + (_rows + 1) * _columns;
    }

    rangeStartIndex = std::clamp(rangeStartIndex, 0, (int)_itemCount - 1);
    rangeEndIndex = std::clamp(rangeEndIndex, 0, (int)_itemCount);

    if (_curRangeStart != rangeStartIndex || _curRangeLength != rangeEndIndex - rangeStartIndex)
    {
        LOG_DEBUG("range: %d - %d\n", rangeStartIndex, rangeEndIndex - 1);
        if (_curRangeLength != 0)
        {
            if (_curRangeStart < rangeStartIndex)
            {
                ReleaseRange(_curRangeStart, rangeStartIndex);
            }
            if (rangeEndIndex < _curRangeStart + _curRangeLength)
            {
                ReleaseRange(rangeEndIndex, _curRangeStart + _curRangeLength);
            }
        }

        BindRange(rangeStartIndex, rangeEndIndex);

        _curRangeStart = rangeStartIndex;
        _curRangeLength = rangeEndIndex - rangeStartIndex;
    }

    UpdateFocusAmounts();

    for (u32 i = _viewPoolFreeCount; i < _viewPoolTotalCount; i++)
    {
        UpdatePosition(_viewPool[i]);
        _viewPool[i].view->Update();
    }
}

void RecyclerView::UpdateFocusAmounts()
{
    if (!_highlightValid)
        return;
    const int stepX = std::max(1, _itemWidth + _xSpacing);
    const int stepY = std::max(1, _itemHeight + _ySpacing);
    const int hx = _highlightX.GetValue();
    const int hy = _highlightY.GetValue();
    for (u32 i = _viewPoolFreeCount; i < _viewPoolTotalCount; i++)
    {
        auto itemPosition = GetItemPosition(_viewPool[i].itemIdx);
        int ax = std::max(0, 256 - std::abs(itemPosition.x - hx) * 256 / stepX);
        int ay = std::max(0, 256 - std::abs(itemPosition.y - hy) * 256 / stepY);
        int amount = (((ax * ay) >> 8) * _highlightVisibility) >> 8;
        _viewPool[i].view->SetFocusAmount(amount);
    }
}

void RecyclerView::Draw(GraphicsContext& graphicsContext)
{
    if (_selectionHighlight && _highlightValid && _highlightVisibility > 0 && _itemCount != 0)
    {
        int x, y;
        int visibility = _highlightVisibility;
        int grow = 0;
        if (IsGrid() && _selectedItem)
        {
            // the frame sits on the selected cell itself, so it is always
            // square on it; it lands from a little larger and fades in
            auto target = GetItemPosition(_selectedItem->itemIdx);
            x = _position.x + _xOffset + target.x;
            y = _position.y + _yOffset + target.y;
            int pop = _highlightPop;
            int eased = 256 - ((256 - pop) * (256 - pop) >> 8);
            grow = ((256 - eased) * 4 + 128) >> 8;
            visibility = (visibility * std::max(64, eased)) >> 8;
        }
        else
        {
            x = _position.x + _xOffset + _highlightX.GetValue();
            y = _position.y + _yOffset + _highlightY.GetValue();
        }
        if (_keepSelectionVisible)
        {
            // the scroll may run ahead of the sliding highlight; keep it on screen
            if (_mode == Mode::HorizontalList || _mode == Mode::HorizontalGrid)
                x = std::clamp(x, _position.x, _position.x + _width - _itemWidth);
            else
                y = std::clamp(y, _position.y, _position.y + _height - _itemHeight);
        }
        _selectionHighlight->Draw(graphicsContext,
            Rectangle(x - grow, y - grow, _itemWidth + 2 * grow, _itemHeight + 2 * grow), visibility);
    }

    for (u32 i = _viewPoolFreeCount; i < _viewPoolTotalCount; i++)
    {
        _viewPool[i].view->Draw(graphicsContext);
    }
}

void RecyclerView::VBlank()
{
    if (_selectionHighlight)
        _selectionHighlight->VBlank();
    for (u32 i = _viewPoolFreeCount; i < _viewPoolTotalCount; i++)
    {
        _viewPool[i].view->VBlank();
    }
}

SharedPtr<View> RecyclerView::MoveFocus(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source)
{
    if (_itemCount == 0)
    {
        return View::MoveFocus(currentFocus, direction, this);
    }

    if (_mode == Mode::HorizontalList || _mode == Mode::HorizontalGrid)
    {
        return MoveFocusHorizontal(currentFocus, direction, source);
    }
    else
    {
        return MoveFocusVertical(currentFocus, direction, source);
    }
}

SharedPtr<View> RecyclerView::MoveFocusHorizontal(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source)
{
    if (!_selectedItem || currentFocus.GetPointer() != _selectedItem->view.GetPointer())
    {
        // incoming focus
        if (direction != FocusMoveDirection::Down)
        {
            return nullptr;
        }

        int idx = (-_xOffset + currentFocus->GetPosition().x - _xPadding + ((_xSpacing + _itemWidth) >> 1)) / (_xSpacing + _itemWidth) * _rows;
        SetSelectedItem(std::clamp(idx, 0, ((int)_itemCount - 1) / _rows * _rows));
        return _selectedItem != nullptr ? _selectedItem->view : SharedFromThis();
    }

    int row = _selectedItem->itemIdx % _rows;

    if ((row == 0 && direction == FocusMoveDirection::Up) ||
        (row == _rows - 1 && direction == FocusMoveDirection::Down) ||
        (_selectedItem->itemIdx < _rows && direction == FocusMoveDirection::Left) ||
        (_selectedItem->itemIdx / _rows >= (int)(_itemCount - 1) / _rows && direction == FocusMoveDirection::Right))
    {
        return View::MoveFocus(currentFocus, direction, this);
    }

    if (direction == FocusMoveDirection::Left)
    {
        int idx = _selectedItem->itemIdx;
        if (idx - _rows >= 0)
        {
            idx -= _rows;
        }

        SetSelectedItem(idx);
    }
    else if (direction == FocusMoveDirection::Right)
    {
        int idx = _selectedItem->itemIdx + _rows;
        idx = std::min(idx, (int)_itemCount - 1);

        SetSelectedItem(idx);
    }
    else if (direction == FocusMoveDirection::Up)
    {
        int idx = (_selectedItem->itemIdx / _rows * _rows) + std::clamp((_selectedItem->itemIdx % _rows) - 1, 0, _rows - 1);
        SetSelectedItem(std::clamp(idx, 0, (int)_itemCount - 1));
    }
    else if (direction == FocusMoveDirection::Down)
    {
        int idx = (_selectedItem->itemIdx / _rows * _rows) + std::clamp((_selectedItem->itemIdx % _rows) + 1, 0, _rows - 1);
        SetSelectedItem(std::clamp(idx, 0, (int)_itemCount - 1));
    }

    return _selectedItem != nullptr ? _selectedItem->view : SharedFromThis();
}

SharedPtr<View> RecyclerView::MoveFocusVertical(const SharedPtr<View>& currentFocus, FocusMoveDirection direction, View* source)
{
    if (!_selectedItem || currentFocus.GetPointer() != _selectedItem->view.GetPointer())
    {
        // incoming focus
        if (direction == FocusMoveDirection::Right)
        {
            int idx = (-_yOffset + currentFocus->GetPosition().y - _yPadding + ((_ySpacing + _itemHeight) >> 1)) / (_ySpacing + _itemHeight) * _columns;
            SetSelectedItem(std::clamp(idx, 0, ((int)_itemCount - 1) / _columns * _columns));
            return _selectedItem != nullptr ? _selectedItem->view : SharedFromThis();
        }
        else if (direction == FocusMoveDirection::Down)
        {
            int idx = (-_xOffset + currentFocus->GetPosition().x - _xPadding + ((_xSpacing + _itemWidth) >> 1)) / (_xSpacing + _itemWidth);
            SetSelectedItem(std::clamp(idx, 0, _columns - 1));
            return _selectedItem != nullptr ? _selectedItem->view : SharedFromThis();
        }

        return nullptr;
    }

    // A one column list has nothing to the left or right of a row, so there
    // left and right turn a page, as in akMenu. Left on the first row still
    // leaves the list, so the app bar beside it stays reachable from the pad.
    if (_columns == 1 && _itemCount != 0 &&
        (direction == FocusMoveDirection::Right ||
         (direction == FocusMoveDirection::Left && _selectedItem->itemIdx > 0)))
    {
        PageVertical(direction == FocusMoveDirection::Left ? 1 : -1);
        return _selectedItem != nullptr ? _selectedItem->view : SharedFromThis();
    }

    int column = _selectedItem->itemIdx % _columns;

    if ((column == 0 && direction == FocusMoveDirection::Left) ||
        (column == _columns - 1 && direction == FocusMoveDirection::Right) ||
        (_selectedItem->itemIdx < _columns && direction == FocusMoveDirection::Up) ||
        (_selectedItem->itemIdx / _columns >= (int)(_itemCount - 1) / _columns && direction == FocusMoveDirection::Down))
    {
        auto outside = View::MoveFocus(currentFocus, direction, this);
        if (outside || !_wrapAround || _itemCount < 2 ||
            (direction != FocusMoveDirection::Up && direction != FocusMoveDirection::Down))
        {
            return outside;
        }

        // Nothing around the list wanted the focus: wrap to the other end.
        // EnsureVisible without animation, like the initial jump does - the
        // other end is usually a whole screen away.
        int idx = direction == FocusMoveDirection::Up ? (int)_itemCount - 1 : 0;
        EnsureVisible(idx, false);
        SetSelectedItem(idx);
        return _selectedItem != nullptr ? _selectedItem->view : SharedFromThis();
    }

    if (direction == FocusMoveDirection::Up)
    {
        int idx = _selectedItem->itemIdx;
        if (idx - _columns >= 0)
        {
            idx -= _columns;
        }

        SetSelectedItem(idx);
    }
    else if (direction == FocusMoveDirection::Down)
    {
        int idx = _selectedItem->itemIdx + _columns;
        idx = std::min(idx, (int)_itemCount - 1);

        SetSelectedItem(idx);
    }
    else if (direction == FocusMoveDirection::Left)
    {
        int idx = (_selectedItem->itemIdx / _columns * _columns) + std::clamp((_selectedItem->itemIdx % _columns) - 1, 0, _columns - 1);
        SetSelectedItem(std::clamp(idx, 0, (int)_itemCount - 1));
    }
    else if (direction == FocusMoveDirection::Right)
    {
        int idx = (_selectedItem->itemIdx / _columns * _columns) + std::clamp((_selectedItem->itemIdx % _columns) + 1, 0, _columns - 1);
        SetSelectedItem(std::clamp(idx, 0, (int)_itemCount - 1));
    }

    return _selectedItem != nullptr ? _selectedItem->view : SharedFromThis();
}

int RecyclerView::GetVerticalPageTarget(int direction)
{
    int selected = _selectedItem->itemIdx;
    int visibleRows = _height / (_itemHeight + _ySpacing);
    SetScrollOffset(_scroll.GetTargetValue() + direction * visibleRows * (_itemHeight + _ySpacing), true);
    int column = selected % _columns;
    selected = std::clamp(selected - direction * visibleRows * _columns, 0, (int)_itemCount - 1);
    selected = selected / _columns * _columns + column; // try to stay in the same column
    return std::clamp(selected, 0, (int)_itemCount - 1); // but clamp to the last item
}

void RecyclerView::PageVertical(int direction)
{
    SetSelectedItem(GetVerticalPageTarget(direction));
}

bool RecyclerView::HandleInput(const InputProvider& inputProvider, FocusManager& focusManager)
{
    if (_itemCount != 0 && inputProvider.Triggered(InputKey::L | InputKey::R))
    {
        int direction = inputProvider.Triggered(InputKey::L) ? 1 : -1;
        int selected = _selectedItem->itemIdx;

        // Let the adapter offer something better than a page, such as the next
        // initial in a folder sorted by name.
        int bigStep = _adapter->GetBigStepTarget(selected, -direction);
        if (bigStep >= 0)
        {
            _adapter->OnBigStepJump();
            EnsureVisible(bigStep, false);
            focusManager.Unfocus();
            SetSelectedItem(bigStep);
            focusManager.Focus(_selectedItem->view);
            return true;
        }

        if (_mode == Mode::HorizontalList || _mode == Mode::HorizontalGrid)
        {
            int visibleColumns = _width / (_itemWidth + _xSpacing);
            SetScrollOffset(_scroll.GetTargetValue() + direction * visibleColumns * (_itemWidth + _xSpacing), true);
            int row = selected % _rows;
            selected = std::clamp(selected - direction * visibleColumns * _rows, 0, (int)_itemCount - 1);
            selected = selected / _rows * _rows + row; // try to stay in the same row
            selected = std::clamp(selected, 0, (int)_itemCount - 1); // but clamp to the last item
        }
        else
        {
            selected = GetVerticalPageTarget(direction);
        }

        focusManager.Unfocus();
        SetSelectedItem(selected);
        focusManager.Focus(_selectedItem->view);
        return true;
    }

    return View::HandleInput(inputProvider, focusManager);
}

void RecyclerView::HandlePenDown(const Point& touchPoint, FocusManager& focusManager)
{
    if (GetBounds().Contains(touchPoint))
    {
        _penDown = true;
        _penDownPosition = touchPoint;
        _hasScrollStarted = false;
        _penDownScrollOffset = _scroll.GetValue();

        for (u32 i = _viewPoolFreeCount; i < _viewPoolTotalCount; i++)
        {
            _viewPool[i].view->HandlePenDown(touchPoint, focusManager);
        }
    }
}

void RecyclerView::HandlePenMove(const Point& touchPoint, FocusManager& focusManager)
{
    if (!_penDown)
    {
        return;
    }

    if (!_hasScrollStarted)
    {
        for (u32 i = _viewPoolFreeCount; i < _viewPoolTotalCount; i++)
        {
            _viewPool[i].view->HandlePenMove(touchPoint, focusManager);
            if (focusManager.GetCurrentFocus().GetPointer() == _viewPool[i].view.GetPointer())
            {
                SetSelectedItem(_viewPool[i].itemIdx);
            }
        }

        int dx = touchPoint.x - _penDownPosition.x;
        int dy = touchPoint.y - _penDownPosition.y;
        if (dx * dx + dy * dy > 7 * 7)
        {
            bool shouldScrollStart = (_mode == Mode::HorizontalGrid || _mode == Mode::HorizontalList)
                ? (std::abs(touchPoint.x - _penDownPosition.x) > std::abs(touchPoint.y - _penDownPosition.y))
                : (std::abs(touchPoint.x - _penDownPosition.x) < std::abs(touchPoint.y - _penDownPosition.y));

            if (shouldScrollStart)
            {
                _hasScrollStarted = true;
                _keepSelectionVisible = false;
            }
            else
            {
                _penDown = false; //wrong direction drag, so cancel it
            }

            for (u32 i = _viewPoolFreeCount; i < _viewPoolTotalCount; i++)
            {
                _viewPool[i].view->HandlePenUp(Point(-1, -1), focusManager);
            }
        }
    }
    else
    {
        int newScrollOffset;
        if (_mode == Mode::HorizontalGrid || _mode == Mode::HorizontalList)
        {
            newScrollOffset = _penDownScrollOffset + touchPoint.x - _penDownPosition.x;
            if (-newScrollOffset < 0)
            {
                newScrollOffset = 0;
                _penDownScrollOffset = 0;
                _penDownPosition.x = touchPoint.x;
            }
            else if (newScrollOffset < GetMaxScrollOffset())
            {
                newScrollOffset = GetMaxScrollOffset();
                _penDownScrollOffset = newScrollOffset;
                _penDownPosition.x = touchPoint.x;
            }
        }
        else
        {
            newScrollOffset = _penDownScrollOffset + touchPoint.y - _penDownPosition.y;
            if (-newScrollOffset < 0)
            {
                newScrollOffset = 0;
                _penDownScrollOffset = 0;
                _penDownPosition.y = touchPoint.y;
            }
            else if (newScrollOffset < GetMaxScrollOffset())
            {
                newScrollOffset = GetMaxScrollOffset();
                _penDownScrollOffset = newScrollOffset;
                _penDownPosition.y = touchPoint.y;
            }
        }

        SetScrollOffset(newScrollOffset, false);
    }
}

void RecyclerView::HandlePenUp(const Point& lastTouchPoint, FocusManager& focusManager)
{
    for (u32 i = _viewPoolFreeCount; i < _viewPoolTotalCount; i++)
    {
        _viewPool[i].view->HandlePenUp(lastTouchPoint, focusManager);
        if (focusManager.GetCurrentFocus().GetPointer() == _viewPool[i].view.GetPointer())
        {
            SetSelectedItem(_viewPool[i].itemIdx);
        }
    }

    _penDown = false;
}

Point RecyclerView::GetItemPosition(int itemIdx)
{
    int x = 0;
    int y = 0;
    switch (_mode)
    {
        case Mode::HorizontalList:
        {
            x = _xPadding + itemIdx * (_xSpacing + _itemWidth);
            y = _yPadding;
            break;
        }
        case Mode::HorizontalGrid:
        {
            x = _xPadding + (itemIdx / _rows) * (_xSpacing + _itemWidth);
            y = _yPadding + (itemIdx % _rows) * (_ySpacing + _itemHeight);
            break;
        }
        case Mode::VerticalList:
        {
            x = _xPadding;
            y = _yPadding + itemIdx * (_ySpacing + _itemHeight);
            break;
        }
        case Mode::VerticalGrid:
        {
            x = _xPadding + (itemIdx % _columns) * (_xSpacing + _itemWidth);
            y = _yPadding + (itemIdx / _columns) * (_ySpacing + _itemHeight);
            break;
        }
    }
    return Point(x, y);
}

void RecyclerView::UpdatePosition(ViewPoolEntry& viewPoolEntry)
{
    auto itemPosition = GetItemPosition(viewPoolEntry.itemIdx);
    viewPoolEntry.view->SetPosition(
        _position.x + _xOffset + itemPosition.x,
        _position.y + _yOffset + itemPosition.y);
}

RecyclerView::ViewPoolEntry* RecyclerView::GetViewPoolEntryByItemIndex(int itemIdx)
{
    for (u32 i = _viewPoolFreeCount; i < _viewPoolTotalCount; i++)
    {
        if (_viewPool[i].itemIdx == (int)itemIdx)
        {
            return &_viewPool[i];
        }
    }

    return nullptr;
}

RecyclerView::ViewPoolEntry* RecyclerView::BindViewPoolEntry(int itemIdx)
{
    if (_viewPoolFreeCount == 0)
    {
        LOG_FATAL("No free view pool entries left\n");
        while (true);
        return nullptr;
    }

    auto& entry = _viewPool[_viewPoolFreeCount - 1];
    _viewPoolFreeCount--;
    entry.itemIdx = itemIdx;
    _adapter->BindView(entry.view, itemIdx);
    return &entry;
}

void RecyclerView::BindRange(int start, int end)
{
    for (int i = start; i < end; i++)
    {
        if ((_selectedItem && _selectedItem->itemIdx == i) ||
            (_curRangeLength != 0 && _curRangeStart <= i && i < _curRangeStart + _curRangeLength))
        {
            continue;
        }
        BindViewPoolEntry(i);
    }
}

void RecyclerView::ReleaseViewPoolEntry(int itemIdx)
{
    for (u32 i = _viewPoolFreeCount; i < _viewPoolTotalCount; i++)
    {
        if (_viewPool[i].itemIdx == (int)itemIdx)
        {
            _adapter->ReleaseView(_viewPool[i].view, _viewPool[i].itemIdx);
            _viewPool[i].itemIdx = -1;
            std::swap(_viewPool[i], _viewPool[_viewPoolFreeCount]);
            if (_selectedItem == &_viewPool[_viewPoolFreeCount])
            {
                _selectedItem = &_viewPool[i];
            }
            _viewPoolFreeCount++;
            return;
        }
    }
}

void RecyclerView::ReleaseRange(int start, int end)
{
    for (int i = start; i < end; i++)
    {
        if (_selectedItem && _selectedItem->itemIdx == i)
        {
            continue;
        }
        ReleaseViewPoolEntry(i);
    }
}

void RecyclerView::SetSelectedItem(int itemIdx)
{
    if (_selectedItem)
    {
        if (_selectedItem->itemIdx == itemIdx)
        {
            return;
        }

        if (_selectedItem->itemIdx < _curRangeStart ||
            _selectedItem->itemIdx >= _curRangeStart + _curRangeLength)
        {
            ReleaseViewPoolEntry(_selectedItem->itemIdx);
        }
        _selectedItem = nullptr;
    }

    if (itemIdx < 0 || itemIdx >= (int)_itemCount)
    {
        return;
    }

    if (itemIdx >= _curRangeStart &&
        itemIdx < _curRangeStart + _curRangeLength)
    {
        _selectedItem = GetViewPoolEntryByItemIndex(itemIdx);
    }
    else
    {
        _selectedItem = BindViewPoolEntry(itemIdx);
    }

    _keepSelectionVisible = true;
    MoveHighlightTo(itemIdx);
    EnsureVisible(itemIdx, true);
}

void RecyclerView::MoveHighlightTo(int itemIdx)
{
    auto target = GetItemPosition(itemIdx);
    if (IsGrid() && _highlightValid &&
        (target.x != _highlightX.GetTargetValue() || target.y != _highlightY.GetTargetValue()))
    {
        _highlightPop = 0;
    }
    if (!_highlightValid)
    {
        _highlightX.Set(target.x);
        _highlightY.Set(target.y);
        _highlightValid = true;
        return;
    }

    // A long jump (a page, a letter, a wrap) would streak across the list:
    // start it one item short instead, so it still glides into place.
    const int stepX = _itemWidth + _xSpacing;
    const int stepY = _itemHeight + _ySpacing;
    int dx = target.x - _highlightX.GetValue();
    int dy = target.y - _highlightY.GetValue();
    if (std::abs(dx) > 3 * stepX || std::abs(dy) > 3 * stepY)
    {
        int fromX = std::abs(dx) > stepX ? target.x - (dx > 0 ? stepX : -stepX) : _highlightX.GetValue();
        int fromY = std::abs(dy) > stepY ? target.y - (dy > 0 ? stepY : -stepY) : _highlightY.GetValue();
        _highlightX.Set(fromX);
        _highlightY.Set(fromY);
    }
    _highlightX.SetTarget(target.x);
    _highlightY.SetTarget(target.y);
}

int RecyclerView::GetMaxScrollOffset()
{
    if (_mode == Mode::HorizontalGrid || _mode == Mode::HorizontalList)
    {
        int totalColumns = (_itemCount + _rows - 1) / _rows;
        int contentWidth = totalColumns * _itemWidth + (totalColumns - 1) * _xSpacing + _xPadding * 2;
        return std::min(0, _width - contentWidth);
    }
    else
    {
        int totalRows = ((_itemCount + _columns - 1) / _columns);
        int contentHeight = totalRows * _itemHeight + (totalRows - 1) * _ySpacing + _yPadding * 2;
        return std::min(0, _height - contentHeight);
    }
}

void RecyclerView::SetScrollOffset(int offset, bool animate)
{
    offset = std::clamp(offset, GetMaxScrollOffset(), 0);
    if (animate)
        _scroll.SetTarget(offset);
    else
        _scroll.Set(offset);
}

void RecyclerView::EnsureVisible(int itemIdx, bool animate)
{
    const auto itemPosition = GetItemPosition(itemIdx);
    int minItemScrollOffset;
    int maxItemScollOffset;
    if (_mode == Mode::HorizontalGrid || _mode == Mode::HorizontalList)
    {
        minItemScrollOffset = -itemPosition.x + _xPadding;
        maxItemScollOffset = -itemPosition.x + _width - _itemWidth - _xPadding;
        const int stepX = _itemWidth + _xSpacing;
        if (_width >= 4 * stepX)
        {
            minItemScrollOffset += stepX;
            maxItemScollOffset -= stepX;
        }
    }
    else
    {
        minItemScrollOffset = -itemPosition.y + _yPadding;
        maxItemScollOffset = -itemPosition.y + _height - _itemHeight - _yPadding;
        // keep a row of what comes next in view while there is room for it,
        // so the list shows where the selection is heading
        const int stepY = _itemHeight + _ySpacing;
        if (_height >= 4 * stepY)
        {
            minItemScrollOffset += stepY;
            maxItemScollOffset -= stepY;
        }
    }
    int targetScrollOffset = std::clamp(_scroll.GetTargetValue(), minItemScrollOffset, maxItemScollOffset);
    if (targetScrollOffset != _scroll.GetTargetValue())
    {
        SetScrollOffset(targetScrollOffset, animate);
    }
}