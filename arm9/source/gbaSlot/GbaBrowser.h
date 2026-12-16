#pragma once
#include "common.h"
#include "GbaFiles.h"
#include "ui/Ui.h"
#include "ui/UiList.h"
#include "ui/UiDialogs.h"

/// @brief The lists of the GBA slot page, all usable on the bottom screen (the
///        top screen only adds details, some consoles have none): the game
///        picker on the Supercard's SD card ("gba:"), and the file manager
///        between the DS card ("fat:") and the Supercard's SD card.
class GbaBrowser : public IGbaFileProgress
{
public:
    enum PickResult { PICK_CANCEL, PICK_CHOSEN, PICK_LAUNCH };

    /// @param gbaMounted Whether "gba:" is mounted (a Supercard answered).
    explicit GbaBrowser(bool gbaMounted);
    ~GbaBrowser();

    /// @brief The game picker. path: the game chosen before ("gba:/..."), or
    ///        empty; on PICK_CHOSEN and PICK_LAUNCH the game.
    PickResult Pick(char* path, int pathSize);

    /// @brief The file manager.
    void Manage();

    // IGbaFileProgress
    bool Progress(const char* name, u32 done, u32 total, int item, int items) override;
    GbaConflict Conflict(const char* targetPath, bool isDir) override;

    /// @brief What the progress panel's first line says, and whether B can stop it.
    void SetOperation(const char* operation, bool cancellable) { _operation = operation; _cancellable = cancellable; }

    static const char* ResultText(GbaFileResult result);

    struct Pane
    {
        char path[GBA_PATH_MAX];
        GbaDirList* list;
        int cursor;
        bool loaded;
        bool available;
    };

private:
    bool _gbaMounted;

    // file manager: 0 the DS card, 1 the GBA card
    Pane _panes[2];
    int _active = 0;

    // picker: 0 all games, 1 recent, 2 favourites
    int _tab = 0;
    GbaDirList* _lines = nullptr;     // recent or favourites, full paths
    GbaDirList* _favorites = nullptr; // for the stars
    int _topShot = -1;                // the screenshot shown on the top screen, -1 the details

    UiList _list;
    int _tab16 = -1;                  // the tab pill, gliding
    bool _redraw = true;
    int _topWait = 0;                 // frames until the top screen is drawn (after the cursor rests)

    // copies and deletes
    const char* _operation = "";
    bool _cancellable = true;
    int _conflictAll = 0; // 0 ask, 1 overwrite all, 2 skip all

    void LoadPane(Pane& pane, const char* const* extensions);
    void EnterSelected(Pane& pane, const char* const* extensions);
    bool GoUp(Pane& pane, const char* const* extensions);
    void ResetList(int count, int cursor);

    /// @brief The page, or one band of it (a scroll, the tabs' glide, the hints).
    enum { PART_ALL, PART_LIST, PART_TABS, PART_HINTS };
    void DrawManage(int part = PART_ALL);
    void DrawManageTop();
    void DrawPick(int part = PART_ALL);
    void DrawPart(int part, int listY, int listH);
    int _hintsDrawn = -1; // the picker's hints as drawn (they follow the row)
    void DrawPickTop();
    void TopChanged(int wait = 8);
    bool AnimateTabs(int tabCount, int tab);

    void ManageActions();
    void CopyMarked();
    void DeleteMarked();
    void RenameSelected();
    void NewFolder();

    bool LoadLines(int tab);
    void LoadFavorites();
    bool IsFavorite(const char* path) const;
    bool ToggleFavorite(const char* path);
    const char* PickSelectedPath(char* buffer, int size);
    bool PickSelectedIsDir();
    int ScreenshotCount(const char* romPath, char* nth, int nthSize, int index);
};

/// @brief "512 B", "3.2 K", "16.0 M".
void gbaFormatSize(char* dst, int size, u32 bytes);
