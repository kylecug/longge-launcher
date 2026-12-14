#pragma once
#include "common.h"
#include "gui/font/nitroFont2.h"
#include "GbaFiles.h"

/// @brief The lists of the GBA slot page, all on the bottom screen (the top
///        screen only adds details, some consoles have none):
///        the game picker on the Supercard's SD card ("gba:"), and the file
///        manager between the DS card ("fat:") and the Supercard's SD card.
class GbaBrowser : public IGbaFileProgress
{
public:
    enum PickResult { PICK_CANCEL, PICK_CHOSEN, PICK_LAUNCH };

    /// @param gbaMounted Whether "gba:" is mounted (a Supercard answered).
    GbaBrowser(const nft2_header_t* font, const nft2_header_t* titleFont, u16 accent,
        bool chinese, bool gbaMounted);
    ~GbaBrowser();

    /// @brief The game picker. path: the game chosen before ("gba:/..."), or
    ///        empty; on PICK_CHOSEN and PICK_LAUNCH the game.
    PickResult Pick(char* path, int pathSize);

    /// @brief The file manager.
    void Manage();

    /// @brief Whether the Chinese texts can be drawn (all their glyphs exist).
    bool Chinese() const { return _zh; }

    // IGbaFileProgress
    bool Progress(const char* name, u32 done, u32 total, int item, int items) override;
    GbaConflict Conflict(const char* targetPath, bool isDir) override;

    /// @brief A yes/no question on the bottom screen.
    bool Confirm(const char* question, const char* detail, const char* yes, const char* no);
    /// @brief One of up to 8 choices; -1 for B.
    int Choose(const char* title, const char* const* options, int count, int selected = 0);
    /// @brief A message until A or B.
    void Alert(const char* title, const char* detail);
    /// @brief The on-screen keyboard; false when cancelled.
    bool EditText(const char* title, char* text, int textSize);
    /// @brief What the progress panel's first line says, and whether B can stop it.
    void SetOperation(const char* operation, bool cancellable) { _operation = operation; _cancellable = cancellable; }
    /// @brief Draws a busy panel (without waiting).
    void Busy(const char* title, const char* detail);

    const char* T(const char* en, const char* zh) const { return _zh ? zh : en; }
    const char* ResultText(GbaFileResult result) const;

private:
    struct Pane
    {
        char path[GBA_PATH_MAX];
        GbaDirList* list;
        int cursor;
        int scroll;
        bool loaded;
        bool available;
    };

    struct Input
    {
        u16 pressed;
        u16 repeat; // pressed, plus held directions repeating
        bool penDown;
        int x, y;
    };

    const nft2_header_t* _font;
    const nft2_header_t* _titleFont;
    u16 _accent;
    bool _zh;
    bool _gbaMounted;

    u16 _prevKeys = 0;
    int _heldFrames = 0;
    bool _prevTouch = false;
    int _touchOffFrames = 0;
    int _frame = 0;

    // file manager: 0 the DS card, 1 the GBA card
    Pane _panes[2];
    int _active = 0;

    // picker: 0 all games, 1 recent, 2 favourites
    int _tab = 0;
    GbaDirList* _lines = nullptr; // recent or favourites, full paths
    int _lineCursor = 0;
    int _lineScroll = 0;
    int _topShot = -1; // the screenshot shown on the top screen, -1 the details

    // copies and deletes
    const char* _operation = "";
    bool _cancellable = true;
    int _conflictAll = 0; // 0 ask, 1 overwrite all, 2 skip all
    int _lastProgressFrame = -100;

    Input ReadInput();
    void LoadPane(Pane& pane, const char* const* extensions);
    void EnterSelected(Pane& pane, const char* const* extensions);
    bool GoUp(Pane& pane, const char* const* extensions);
    void MoveCursor(int& cursor, int& scroll, int count, int delta);
    bool HandleListInput(const Input& in, int& cursor, int& scroll, int count, bool& open);

    void DrawList(vu16* fb, int y, int rows, int count, int cursor, int scroll,
        const char* (*name)(void* ctx, int i, u32& size, bool& dir, bool& marked), void* ctx,
        const char* empty);
    void DrawFooter(vu16* fb, const char* left, const char* hint, const char* right);
    void DrawManage();
    void DrawManageTop();
    void DrawPick();
    void DrawPickTop(const char* path);
    void DrawPathLine(vu16* fb, int y, const char* path);

    void ManageActions();
    void CopyMarked();
    void DeleteMarked();
    void RenameSelected();
    void NewFolder();

    bool LoadLines(int tab);
    bool ToggleFavorite(const char* path);
    const char* PickSelectedPath(char* buffer, int size);
    int ScreenshotCount(const char* romPath, char* nth, int nthSize, int index);
};

/// @brief Draws text cut at the front with "…" when it is too wide.
void gbaText_drawTail(vu16* fb, int x, int y, int maxWidth, const char* utf8, u16 color,
    const nft2_header_t* font);
/// @brief "512 B", "3.2 K", "16.0 M".
void gbaFormatSize(char* dst, int size, u32 bytes);
