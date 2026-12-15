#pragma once
#include "core/math/Rectangle.h"

class GraphicsContext;

/// @brief Draws the selection of a recycler view as one shape that slides from
///        item to item, instead of each item lighting up on its own.
class ISelectionHighlight
{
public:
    virtual ~ISelectionHighlight() { }

    /// @brief Draws the highlight.
    /// @param graphicsContext The graphics context.
    /// @param bounds Where the highlight is right now, in screen pixels; it
    ///        has the size of one item.
    /// @param visibility 0 (gone) to 256 (fully shown); the highlight fades
    ///        in and out with the focus of the list.
    virtual void Draw(GraphicsContext& graphicsContext, const Rectangle& bounds, int visibility) = 0;
};
