#pragma once
#include "ui/Ui.h"
#include "ui/UiList.h"

/// @brief How the pages of Longge DS look. Only drawing here, from small
///        models the pages fill in: what the pages do lives in GbaSlotProcess
///        and GbaBrowser. Everything needed is on the bottom screen; the top
///        screen adds details and help (some consoles have no top screen).
namespace pages
{
    // ---------------------------------------------------------------- home

    enum HomeFocus { HOME_PLAY, HOME_GAMES, HOME_FILES, HOME_SETTINGS, HOME_TOOLS, HOME_COUNT };

    struct HomeModel
    {
        const char* game;       // the game's file name, or null: the firmware's menu
        const char* cart;       // "Longge SC v0.66", "No cart in the GBA slot", ...
        bool cartWarn;          // the cart line is a problem
        const char* note;       // a second line under the cart, or null
        bool noteWarn;
        bool canLaunch;
        bool gbaCard;           // a Supercard answered: the game list and its files
        bool powerOff;          // B powers off (the stand-alone app) or goes back
        const char* quick;      // "下屏 · 亮度 3 · 边框" under the tiles
        int focus;
    };

    void HomeFocusRect(int focus, int& x, int& y, int& w, int& h);
    /// @brief The focus the pen went down on, -1 none.
    int HomeHit(int x, int y);
    /// @brief The whole page but the cursor (hardware) and the toast.
    void DrawHome(UiCanvas& c, const HomeModel& m);
    /// @brief Only the hint bar (it changes with the focus).
    void DrawHomeHints(UiCanvas& c, const HomeModel& m);
    /// @brief The corner radius of the cursor on a focus.
    int HomeCursorRadius(int focus);
    int HomeHints(const HomeModel& m, ui::Hint* hints);
    enum HomeHint { HINT_BACK = 1, HINT_MENU, HINT_LAUNCH, HINT_OPEN };

    struct HomeTopModel
    {
        const char* date;       // "2026年12月14日 周一"
        const char* name;       // the DS user's name, or null
        const char* birthday;   // "生日 6月3日", or null
        bool birthdayToday;
        const char* model;      // "DS Lite"
        const char* cart;
        bool cartWarn;
        const char* screen;     // "下屏"
        const char* brightness; // "3 / 4", or "只能开关"
        bool border;
        int focus;
        bool gbaCard;
        const char* version;    // "Longge DS 0.13"
    };
    /// @brief Parts of the top screen, so that a focus change or a new
    ///        minute redraws only its band.
    enum { TOP_CLOCK = 1, TOP_INFO = 2, TOP_FOCUS = 4, TOP_ALL = 7 };
    void DrawHomeTop(UiCanvas& c, const HomeTopModel& m, int parts = TOP_ALL);
    /// @brief The rows of the top screen a part takes.
    void HomeTopBand(int parts, int& y, int& h);

    // ------------------------------------------------------------ settings

    enum SettingRow { SET_SCREEN, SET_BRIGHTNESS, SET_BORDER, SET_BORDER_INFO, SET_SAVE_BACKUP, SET_SOUNDS, SET_COUNT };

    struct SettingsModel
    {
        bool bottom;
        int level;              // 0..3
        bool hasLevels;
        bool border, borderInfo, saveBackup, sounds;
        bool gbaCard;           // the save backup needs a Supercard
        int focus;
        int hy16;               // the cursor's y, gliding
        int toggle16[SET_COUNT];// the toggles' knobs, 0..16
        int seg16[2];           // the segmented controls' pills (x, 1/16 px)
    };

    void SettingRect(int row, int& x, int& y, int& w, int& h);
    int SettingHit(int x, int y);
    /// @brief The pill's x for a value of a segmented row.
    int SettingSegX(int row, int value);
    /// @brief The value tapped in a segmented row, -1 none.
    int SettingSegHit(int row, int x, int y);
    /// @brief The page, or only one row of it (row >= 0: its band).
    void DrawSettings(UiCanvas& c, const SettingsModel& m, int row = -1);
    /// @brief The band of a row: what DrawSettings(row) redraws.
    void SettingBand(int row, int& y, int& h);
    /// @brief Puts the hardware cursor on the gliding row.
    void SettingsCursor(const SettingsModel& m);
    void DrawSettingsTop(UiCanvas& c, const SettingsModel& m);

    // --------------------------------------------------------------- tools

    struct ToolItem
    {
        UiIcon icon;
        const char* title;
        const char* detail;
        const char* help;       // the top screen's text
        bool disabled;
        bool danger;
    };

    void ToolsList(UiList& list);
    /// @brief The page, or only the list's band (listOnly: after a scroll).
    void DrawTools(UiCanvas& c, const UiList& list, const ToolItem* items, int count, bool listOnly = false);
    void ToolsCursor(const UiList& list);
    void DrawToolsTop(UiCanvas& c, const ToolItem& item, const char* firmware, const char* flash);

    // ----------------------------------------------- the picker and files

    struct Row
    {
        const char* name;
        UiIcon icon;
        const char* badge;      // "GBA", a size, or null
        bool marked;            // the file manager's mark
        bool star;              // a favourite
        bool dim;
    };

    /// @brief Gives the rows from first to last (a page fills them in).
    typedef void (*RowSource)(void* ctx, int index, Row& row);

    struct ListModel
    {
        UiList* list;
        RowSource rows;
        void* ctx;
        const char* empty;      // what an empty list says
        const char* emptyHelp;
        bool checkboxes;        // the file manager: a mark box on every row
    };

    void ListView(UiList& list);
    /// @brief The rows of the list's view (and its background): all a list
    ///        redraws when it scrolls. The cursor isn't drawn: see ListCursor.
    void DrawRows(UiCanvas& c, const ListModel& m);
    /// @brief Puts the hardware cursor on the list's cursor row (or hides it
    ///        when the list is empty).
    void ListCursor(const UiList& list);

    /// @brief The status bar with tabs in place of the title.
    void TabBar(UiCanvas& c, const char* const* tabs, int count, int selected, int pos16, const bool* disabled = nullptr);
    int TabX(int count, int index);
    int TabHit(int count, int x, int y);
    void PathLine(UiCanvas& c, const char* path, const char* right, bool rightAccent);

    struct GameInfo
    {
        const char* name;       // the file name
        const char* folder;
        const char* title;      // the ROM header's, or null
        const char* code;
        const char* size;
        int shots;
        bool missing;
        bool favorite;
        const u16* cover;       // 15 bit pixels, or null
        int coverW, coverH;
        const char* system;     // "GBA", "GB", "NES"...
    };
    void DrawGameTop(UiCanvas& c, const GameInfo& g);
    void DrawShotTop(UiCanvas& c, const u16* image, int w, int h, int index, int count);
    void DrawFolderTop(UiCanvas& c, const char* folder, int items, const char* help);

    struct FileInfo
    {
        const char* name;       // null: nothing selected
        bool dir;
        const char* size;
        const char* card;       // "DS 卡"
        const char* path;
        const char* target;     // where copies go, or null: no card there
        int marked;
    };
    void DrawFilesTop(UiCanvas& c, const FileInfo& f);

    // ----------------------------------------------------------------- USB

    struct UsbModel
    {
        bool started, mounted, monitor;
        int commands;
        const char* lines[4];   // the counts
        bool lineWarn[4];
    };
    void DrawUsb(UiCanvas& c, const UsbModel& m);
    void DrawUsbTop(UiCanvas& c, const UsbModel& m);

    /// @brief "gba:/roms/x" as the user reads it: "GBA 卡 / roms / x".
    void DisplayPath(char* dst, int size, const char* path);
}
