#pragma once
#include "Ui.h"

/// @brief The dialogs, all on the bottom screen over the darkened page. A key
///        or the pen answers each; nothing is decided by a stray press:
///        a question starts on its "no".
namespace ui
{
    enum class AlertKind { Info, Done, Warning, Error };

    struct SheetItem
    {
        const char* label;
        UiIcon icon;
        bool danger;
        bool disabled;
    };

    /// @brief A yes/no question; false for no and for B.
    bool Confirm(const char* title, const char* detail, const char* yes, const char* no, bool danger = false);
    /// @brief A sheet of choices from the bottom; the index, or -1 for B.
    int Choose(const char* title, const SheetItem* items, int count, int selected = 0);
    /// @brief A message until A, B or a touch.
    void Alert(const char* title, const char* detail, AlertKind kind = AlertKind::Info);
    /// @brief A "working on it" panel, shown at once; the caller goes on.
    void Busy(const char* title, const char* detail = nullptr);
    /// @brief Takes the busy or progress panel away again (the page redraws next).
    void EndPanel();

    /// @brief The progress panel of a long operation, drawn and shown on each call.
    void Progress(const char* operation, const char* name, u32 done, u32 total, int item, int items,
        bool cancellable);
    /// @brief Whether B was pressed since the last call (inside a long operation).
    bool CancelPressed();

    /// @brief The keyboard page; false when cancelled.
    bool EditText(const char* title, char* text, int textSize);

    // for the host build: one frame of each, drawn into the bottom picture
    void DrawConfirmFrame(const char* title, const char* detail, const char* yes, const char* no, bool danger, int focus);
    void DrawSheetFrame(const char* title, const SheetItem* items, int count, int selected);
    void DrawAlertFrame(const char* title, const char* detail, AlertKind kind);
    void DrawKeyboardFrame(const char* title, const char* text, int row, int col, bool shift);
}
