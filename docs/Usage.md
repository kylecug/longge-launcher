# Using Pico Launcher
This document will outline the different settings and functionalities of Pico Launcher.

## Pico Launcher interface
When Pico Launcher is started, this is how your screen will look like.

![Example screen](./images/Horizontal.png)

From here you can browse your SD card to launch homebrew and games.

- DPAD: Move the selector.
- A: Open a folder, or to launch a homebrew or game.
- B: Go to the parent folder or close a menu.
- L and R: Switch the page of the main screen: Favorites, NDS SD, GBA SD and GBA NOR (the GBA pages only on a console with a GBA slot). The page names are along the top of the screen.
- Left and Right (list layouts): Move a page up or down.
- Y: Open the menu of the highlighted item. For a DS game it starts with Cheats (see [Cheats](Cheats.md)).
- SELECT: The file menu of the folder shown: Multi-select (A marks and unmarks, nothing opens), Select all, Copy, Cut, Paste, Rename, New folder, Delete, Info and Clear marks. What needs a keyboard, a question or a progress bar runs on the GBA slot pages' own dialogs and then comes back to the same page and folder. SELECT + A starts a random game. The layout (Banner list, Small icon list, Compact list, Icon grid, Icon row, Cover flow) is picked in START, Display.
- The four icon buttons at the edge of the list (up a folder, menu, display settings, GBA slot) are gone: B goes up a folder, Y opens the menu, START has Display and GBA slot.

Pages:
- **Favorites**: the games marked as favorites from every folder; A opens the game's folder and lands on it.
- **NDS SD**: the DS card, folder by folder.
- **GBA SD**: the SD card of the Supercard in the GBA slot; A on a `.gba` opens the GBA slot page with that game picked.
- **GBA NOR**: not listed yet.
- START: Open the settings sheet (Theme, Display, Refresh, Auto start, Sounds, Hidden, GBA cart, GBA on, Screen off, Intro). Hold START to save a screenshot of both screens.

The back arrow on the top left of the bottom screen can also be used to go up to the parent folder.

Touch input is also supported.

## Settings menu
The settings menu can be accessed by using the DPAD to move the selector to the cogwheel icon and pressing A. When in the settings menu, press the B button will to return to the file browser.

![Settings menu](./images/SettingsPage.png)

Currently, the only settings available are the display mode, and the sorting mode (More settings are available [in the settings file](#settings)). Here is how each layout looks like.

<table>
    <tr>
        <th>Horizontal Grid</th>
        <th>Vertical Grid</th>
        <th>Banner List</th>
        <th>Coverflow</th>
    </tr>
    <tr>
        <td><img src="./images/Horizontal.png"/></td>
        <td><img src="./images/Vertical.png"/></td>
        <td><img src="./images/List.png"/></td>
        <td><img src="./images/Coverflow.png"/></td>
    </tr>
</table>

## Settings
Settings are stored on your SD card in `/_pico/settings.json`. They can be edited with any text editor.

If you go back to the official Pico Launcher for a while, it rewrites `settings.json` with only the settings it knows, so `romBrowserHideEmptyFolders`, `saveLocation`, `launchTracking` and `backlightLevel` are back to their defaults when you return. Favorites, completed marks and play stats in `gamedata.json` are kept. If you use `"saveLocation": "saves"`, set it again before launching a game, or the game won't find its save in the `saves` folder. The official launcher doesn't know that folder either, so games started from it use the save next to the game.

The following settings are available:
- `language` - Display language for Pico Launcher. Currently, only `english` is supported. Other languages may be supported later.
- `romBrowserLayout` - Specified how folder contents are displayed. This setting can be changed in Pico Launcher directly.
- `romBrowserSortMode` - Specified if folder contents should be sorted from A to Z (`NameAscending`), or from Z to A (`NameDescending`). This setting can be changed from within Pico Launcher.
- `romBrowserHideEmptyFolders` - When `true`, folders with no visible content of their own are hidden from the browser. This setting can be changed in Pico Launcher directly.
- `saveLocation` - Where the save file of a DS game is kept: `rom` (the default) puts it next to the game as `<game name>.sav`; `saves` puts it in a `saves` folder inside the game's folder, the layout TWiLight Menu++ uses, so both launchers can share one card. It applies to DS games only: homebrew and DSiWare keep their saves where they are, and games launched through an emulator keep the emulator's own save location. The first time a game is launched with `saves`, a save still next to it is moved into the folder (moved, not copied; nothing is deleted). If the folder already has a save for that game, that one is used and the one next to the game is left alone. Switching back to `rom` does not move saves back: a game whose save is in the folder starts fresh until you move `saves/<game name>.sav` next to it again. While `saves` is on, folders named `saves` are hidden from the browser.
- `launchTracking` - When `false`, the launcher stops keeping track of launches: no launch count, no play time and no last played date are written from then on. What was recorded before stays as it is, and the recently played list, the statistics panel and the star of the most launched game show that. Favorites and completed marks keep working. `true` by default.
- `refreshLevel` - How fast the screens refresh: `0` 60 Hz (the default), `1` 62 Hz, `2` 66 Hz, `3` 70 Hz, `4` 75 Hz. It is an experiment: the launcher shortens the blank lines at the bottom of each frame, which Nintendo doesn't support. Any frame drawn with the 3D engine is held at 62 Hz, so the faster steps only apply with `romBrowserList2D`. Switch it in the START sheet (Refresh); hold SELECT while the launcher starts to run at 60 Hz. The older `refresh75Hz: true` is read as `4`.
- `romBrowserList2D` - When `true`, the list and grid layouts of the built-in themes are drawn with the 2D engine instead of the 3D one (Draw 2D in the display settings). They look the same; 2D lets Refresh go above 62 Hz. `false` by default.
- `autoStart` - When `true`, the last game starts right after power on. Hold B while the launcher starts to stay in it. `false` by default.
- `keySounds` - Soft clicks when you move and press buttons. `true` by default.
- `showHiddenGames` - Shows games hidden from the Y menu, so you can unhide them. `false` by default.
- `gbaBottomScreen` - Which screen shows a game started from the GBA slot: `true` the bottom one (the default), `false` the top one.
- `screenSaverMinutes` - Minutes without a key before both screens fade out: `0` (off, the default), `1`, `3` or `5`. Any key wakes them.
- `bootIntro` - The animated start-up page and its chime. `true` by default; `false` goes straight to the list.
- `backlightLevel` - The DS Lite backlight level, 0 (low) to 3 (max), set in the display settings; not set leaves the console's own level.
- `theme`: Specifies the folder name of the theme to use. If the theme cannot be found, a default fallback theme will be used.
- `lastUsedFilePath` - Specifies the path of the most recently launched homebrew or game, such that it can be selected the next time Pico Launcher is started. It is automatically updated by Pico Launcher.
- `fileAssociations` - See [FileAssociations.md](/docs/FileAssociations.md) for information about how to use this setting.