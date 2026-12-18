# Changelog

## Enhanced fork

### [Unreleased]

### [enhanced-v0.2.30]

#### Changed
- Everything of the old Longge DS screens is gone. The SELECT file actions (copy, move, delete, rename, new folder, properties) and the tools of START > GBA (check the firmware, copy the flash, update, force-write, USB) now ask and show their progress in the main screen's own windows, in the launcher's colours, with its slide and dimming: a question with two buttons, a list of answers, a message, a bar with a stop key, and a keyboard for names (A types, B deletes, X case, Y cancels, START is OK; the touch screen works). They run on a thread of their own, so the screen goes on moving. There is no screen change and no fade between the list and the dialogs any more; the settings window is back on its GBA tab when a tool is done. Starting the GBA mode asks in the same windows (no cart, firmware too old, save backup failed); the process that does the switch has no screen but the border.
- Removed: the FileOpsProcess, the stand-alone Longge DS app ("make longge-ds", LONGGE_DS.nds), its dialog toolkit and its pages (gbaSlot/ui, GbaPages, GbaBrowser) and the tools that made their assets. The handoff to the firmware names the launcher "Pico <version>" now.
- Every launch adds one line to /_pico/launches.txt: the game's name and the frames each step took (check, game data, last path, loader parameters, cheats, in all) and the lines a frame has. It replaces the single line that launcher.log held and that the next launch overwrote, so two games can be compared. The file is kept under 4 KiB (the oldest lines go, trimmed once in about twenty launches), costs one small write on the io thread after the launch is decided, and nothing is read but when it is trimmed.
- All text the user reads is in written style: the Chinese prompts, dialogs and menus, and the English toasts and messages (no colloquial wording, no contractions). "Rescue" is called "recovery" in the Chinese text.
- The reader's menu is readable in every colour scheme: the values on its right were drawn in the scheme's secondary text colour, which is made for the page and is as dark as the menu's panel at night and as light by day. They are in the text colour now, and the text on the highlight is black on a light highlight.
- The reader's menu stays open: changing the orientation, the line spacing, the encoding or the full screen no longer closes it, and neither do going to a place, a chapter or a bookmark, adding a bookmark or saving as UTF-8. Only B or START closes it (START closes it from the chapter and bookmark lists too).
- The reader's automatic scrolling: A runs and stops it (the menu says "paused"); it starts stopped each time a book is opened, and runs when it is picked in the menu. Without it set, A turns the page as before.
- New in the reader's menu: Screens, both / top only / bottom only. The other screen is switched off (its backlight) to save power, the text flows on the one that is lit, and the menu comes up on it too. Everything is back on when the reader is left.
- The reader turns the text as SuperFW does: SELECT and the menu's orientation go 0, 90, 180, 270 degrees (it went 0, 90, 270, 180).
- The reader runs at 75 Hz (the screens draw in 2D only, so no 3D limit), with a "Refresh rate 60/75 Hz" row in its menu (on by default, kept in reader.ini). Its glide, automatic scroll, menu and toast times and its key repeat follow the rate, so they last as long as at 60 Hz. It goes back to 60 Hz before the launcher or a game starts.
- A file of a kind the launcher does not know (shown with START > Interface > Unknown) has its own grey page with a question mark. It borrowed the text file's icon, so an unknown file looked like a book.

### [enhanced-v0.2.29]

#### Changed
- The text reader is built as SuperFW's is. It no longer lays the whole book out in pages (which a change of rotation, spacing, full screen or encoding threw away, to lay it out again behind the page): the text is a flow of lines around the reading place, made as it scrolls, and a setting that changes the lines makes only that flow again, from the line the text is at, at once. Left/Right/A/R and L move the text a page (two screens' worth of lines, glided to); Up/Down a line; the footer tells a percentage and the chapter, not a page number; the chapters are looked for in the background while you read; going to a percentage, a chapter or a bookmark is at once, with no "laying out the book" card. The reading place, bookmarks and settings are kept as before.
- The running name (marquee) is SuperFW's: it waits 128 animation units (0.36 s at the default speed) and then runs a pixel for every 16, at the speed of its animation speed setting (22 pixels a second by default). It waited a second before and ran at 30.
- New settings in START > Interface: Animations (on/off) and Animation speed (5 steps, SuperFW's 8 to 48 pixels a second). The speed sets the marquee, the push between pages and how fast the windows come and go; with the animations off the pages, windows, selection bar and list go straight to where they are going.
- The information panel is the icon and SuperFW's three lines: size and play time, game code and region, kind of save (from the loader's /_pico/savelist.bin: none, EEPROM, FLASH, NAND with its size). The title and the launch counts are gone from it (the name is the selected row).
- The screens fade to black for 16 frames before a game starts (SuperFW does), not to white; the loader starts from black too.
- Key repeat is SuperFW's everywhere the launcher repeats the directions (the browser and its windows, the reader and the picture viewer, the dialogs of the GBA slot jobs): 384 ms before the first repeat, then 160 ms for the next six, then 96 ms. It was 417 ms then 133 ms in the browser, 367 ms then 83 ms in the reader and 267 ms then 67 ms in the GBA dialogs. One shared timer (gui/input/KeyRepeat.h), counted in real time so it is the same at 75 Hz.

#### Added
- A "Starting" window as soon as a game is being prepared (the card is read for the save copy, the game data, the cheats), so the screen no longer looks frozen for the second or two that takes.
- The time that preparation takes is written to _pico/launcher.log, once, right before the loader starts (frames: the check, game data, last path, loader parameters, cheats, in all), to find what is slow.

- Key repeat is SuperFW's everywhere the launcher repeats the directions (the browser and its windows, the reader and the picture viewer, the dialogs of the GBA slot jobs): 384 ms before the first repeat, then 160 ms for the next six, then 96 ms. It was 417 ms then 133 ms in the browser, 367 ms then 83 ms in the reader and 267 ms then 67 ms in the GBA dialogs. One shared timer (gui/input/KeyRepeat.h), counted in real time so it is the same at 75 Hz.

### [enhanced-v0.2.28]

#### Fixed
- The firmware update question put both versions in its one-line title ("Update X to Y?"), so the title was cut and the new version could not be read. The title is only the question now, and the versions are in the lines under it, which wrap.

### [enhanced-v0.2.27]

#### Fixed
- A game started with the refresh rate at 75 Hz (or any level above 60) showed a white screen on the console, and was fine at 60 Hz. The launcher left with the shortened frames and a vcount match still armed for the line jumps. It now goes back to 60 Hz for a few frames and turns the match off before it hands over to the loader, the GBA slot or a viewer.

### [enhanced-v0.2.26]

#### Fixed
- The debug probe stayed empty: nothing in the program reads it, so link time optimisation dropped the stores. They are kept now.

### [enhanced-v0.2.25]

#### Added
- A debug probe: a block in the launcher's RAM (probe/DebugProbe.h) with the running process, the browser state, the page, the folder, the selected file, how many files were launched and the last one (path and name), updated once a frame. The test tools find it by its magic in the emulator's memory (tools/ds-debug/probe.py), so a test no longer has to read screenshots.
### [enhanced-v0.2.24]

#### Changed
- New folder, file and DS-card icons (tools/gen_classic_icons.py): a yellow folder with a light top edge, a document with a folded corner, a game card with two screens. Each has its own 15 colour palette, drawn at 8x and shrunk with the alpha weighted, the same on every theme. The old ones were a ramp from black to one colour and left dark pixels in the corners and inside the big icon of the information panel.
- The dialogs of the GBA slot jobs (the question before a game starts, the firmware tools, their messages and progress) wear the launcher's theme (the six colours of the classic theme) instead of a fixed dark page with the DS favourite colour, so they no longer look like another program.
### [enhanced-v0.2.23]

#### Changed
- The page and folder push works as SuperFW's does: the new list comes in 64 px from its side in 14 frames (cubic ease out) while it fades in (eva = 16 - min(|dx| * 16 / 64, 12)); nothing of the old list is kept or pushed out any more (it moved a whole screen width before, which showed the most and left the old page behind at times).
### [enhanced-v0.2.22]

#### Fixed
- Switching pages (L/R) could leave what was on the old page on screen when a message (toast) was still up: the old list is copied into the memory the message box uses (its map and half of its tiles), and the box showed it when the push ended. A message still up at a push is drawn again when the push is over.
- Folder icons follow the theme and vanished on the light themes: a folder is the classic yellow one on every theme now; the grey file icon is drawn in the theme's grey with the page colour for its letters.
### [enhanced-v0.2.21]

#### Changed
- A on any file of the GBA SD or NOR page asks "run in the GBA card?" and then starts it in the Supercard firmware itself (a game, a text, a picture), with the NDS clock, name and settings handed over. The Longge DS pages (home, game list, files, settings, tools) are gone from the launcher: the GBA slot process does only the one job it is given, in dialogs.
- START > GBA: start the Supercard, screen, brightness, border, border info, save backup, and the firmware tools (check, back up the flash, update, rescue, USB drive) are in the settings window itself.
- GBA screen: one setting for the settings window and the slot job.
### [enhanced-v0.2.20]

#### Fixed
- The start stuck at "Refresh rate and sounds": the four key sounds were made with a float sine and exponential per sample, which the ARM9 (no FPU) runs in software for seconds. They use a sine table and a per-sample decay in fixed point now, as the start chime does.

### [enhanced-v0.2.19]

#### Changed
- The start shows seven steps (font, 3D, graphics, refresh rate and sounds, theme, interface, finishing) so a slow one can be told apart.

### [enhanced-v0.2.18]

#### Fixed
- The start status line turned the bottom screen black after the animation: it used BG1, which the dialog layer takes over when the graphics start. It is on BG3 now.

### [enhanced-v0.2.17]

#### Changed
- The start: the font (the largest read, some 800 KB from the card) is read a little at a time behind the Longge animation instead of before it, in slices that leave each frame its time. What is going on shows on the bottom screen in English: the step (1/5 Loading font, 2 Starting graphics, 3 Loading theme, 4 Building interface, 5 Finishing, then Ready), the numbers it is at (KB read of KB), a percentage with a bar, the time so far, and what the step before took. With the animation off or cut short by a key, the rest of the font is read in larger slices with the same display.

### [enhanced-v0.2.16]

#### Fixed
- GBA firmware update and rescue: "too big or not enough memory": the 2 MiB image was held whole in the DS's memory. The file on the DS card is now read piece by piece (checked, written and read back that way); a file on the GBA card, which has to be unmounted first, still has to fit in memory and says to copy it to the DS card when it doesn't.
- The push of a page or folder: the new list was drawn wrapped round on the wrong side of the screen, and its icons and scroll thumb showed before they should and stayed behind. Each list is now cut to where its own content is, the old list is pushed out with its selection bar, and a folder read again (after a delete or paste) just takes its place with no push.
- B in a root folder no longer reads the root again.
- START or SELECT pressed again to close its window no longer opens it again when let go.
- The windows (settings, files, game, ...) drew every box a pixel at a time, so a held direction key crawled; boxes are now filled a byte at a time.
- The reader's menu no longer flickers: it is drawn on a second layer out of sight and shown whole.
- Every file shows its own file name in the list and the panel (a game's title is on the top screen).

#### Changed
- Reader: SELECT turns the text a step, as in the firmware. A half turn only turns the drawing over (no new layout); a quarter turn shows the page at once and lays the book out behind it, with the page numbers following.
- The top screen has its clock and week back, in a new look: the hours in the text colour and the minutes in the accent, a hairline with an accent mark under the date, and today as a rounded chip in the week.

### [enhanced-v0.2.15]

#### Fixed
- An old theme folder still named in settings.json (from before the classic screen, e.g. raspberry) loaded its graphics over the classic screen's layers: only the icons and the bar were left. The built-in theme is always used now.

### [enhanced-v0.2.14]

#### Fixed
- Hang right after the boot animation (since v0.2.11): the browser counted as shown while the first folder was read, so the app used the list before there was one. Now only once a list exists; no keys are taken while a folder loads.

### [enhanced-v0.2.13]

#### Added
- GBA slot, Tools, 强制写入（救砖）: rescues a Supercard nothing recognises any more (no Nintendo logo; "no GBA card"), as GBxCart RW + FlashGBX can: the flash is found by its own ID and CFI after the CPLD unlock, no header needed, and the whole .fw (rescue loader and header too) is written from the start of the flash, the header last, then read back. Never past the 2 MiB firmware area, so the NOR games stay. Refused on a low battery; asks twice.

### [enhanced-v0.2.12]

#### Changed
- Messages are a box that slides up over the list, stays and slides back down (the firmware's toast), instead of taking the footer over. The page names are no longer announced: the tabs show them.
- One window to the next (Y menu to recently played, ...): the first slides down, then the next comes up.
- START's tabs (L/R): the rows slide in from the side (the firmware's pane slide).
- A new font or theme: both screens fade to white before the launcher starts again, and fade in from it.

#### Fixed
- With a window up (START, SELECT, Y, ...) the page behind went black: the old sheets' scrim layer was still on and turned opaque with the darkening. It is off now; the page darkens as in the firmware.

### [enhanced-v0.2.11]

#### Changed
- Pages (L/R) and folders (A/B) change with a push, as in the firmware: the old list stays while the next one is read, then the new list pushes it out to the side, both moving together (16 frames, easing out). Into a folder or a later page from the right, back from the left.

### [enhanced-v0.2.10]

#### Fixed
- Above 62 Hz the list's text was gone: the refresh rate code hid BG0 on frames without 3D, where the old interface had its 3D layer; the classic screen's list is a tiled BG0, which stays now.

### [enhanced-v0.2.9]

#### Fixed
- The information panel showed ".4s" instead of the game code.

### [enhanced-v0.2.8]

The classic interface's versions are numbered 0.2.x (they were 2.0.0-a1 to -a7).

#### Changed
- Every panel is a classic window now: recently played, favorites, statistics, about (with the keys), the save picker and the save backups, the delete question (取消 first) and the cheats (A on and off, into a category and back with B, X every cheat off). The old bottom sheets are removed.
- Text reader: a fourth orientation, upside down (阅读方向: 正常, 向左转, 向右转, 倒置); the keys and the touch screen follow it.

### [enhanced-v0.2.7]

#### Added
- Information panel right of the list (START, 界面, 信息面板, on by default), as the firmware's cover panel: the selected item's icon at full size, its title over up to three lines, the game code, play time, launches and the favorite and completed marks. Everything a player needs is on the bottom screen; the top screen only repeats it.

#### Changed
- Text reader, as the firmware's: its eight page colours (日间, 夜间, 羊皮纸, 书页, 护眼, 无背光屏, 终端, 樱花) and one that follows the interface's theme; four line spacings (the firmware's -1, 0, +2, +4 on the font); full screen (全屏阅读, no footer); auto scroll at 5, 10, 20 or 30 seconds a page.
- The START and SELECT bottom sheets and the old list view are removed (the classic windows replaced them).

### [enhanced-v0.2.6]

#### Changed
- The top screen and the sheets still drawn the old way take the classic theme's colours. A new theme picked in START shows on the main screen at once and everywhere once the settings close (the launcher starts again).
- The Longge intro plays only when the console starts, not when the launcher comes back from a file operation or starts again for a new font or theme.

### [enhanced-v0.2.5]

#### Added
- START, 界面, 字体大小: the font's pixel size. The fonts are `/_pico/fonts/<N>px.nft2` (10px and 12px come with the launcher; any other size put there can be picked) and the screens are laid out from the font's measured height: a list row is the font's height and 4, as many rows as fit. Picking a size starts the launcher again with it.

### [enhanced-v0.2.4]

#### Changed
- Every text is Fusion Pixel 12px now: the four built-in Noto Sans JP fonts are gone, a small Latin Fusion Pixel (8 KB) is built in instead, and `_pico/fonts/cjk.nft2` (Fusion Pixel 2026.11.10) is used for all text when it is there. It has GB2312 in the simplified forms and the JIS X 0208 characters GB2312 lacks in the Japanese forms (11268 characters, 835 KB of memory).

### [enhanced-v0.2.2]

#### Changed
- START, SELECT and Y open windows in the firmware's style instead of the bottom sheets: a strip with tabs (START: 界面 / 系统 / GBA, L/R) or a title, rows with a gliding highlight, a strip with the keys; the page behind darkens. START has the firmware's 20 colour themes (主题颜色), sort, hidden and unknown files, key sounds, refresh rate, auto start, screen saver, the intro, backlight, the GBA slot and its screen.
- The font is Fusion Pixel 12px, the firmware's font (`_pico/fonts/cjk.nft2`, also the CJK fallback of the rest of the launcher; it replaces WenQuanYi).

### [enhanced-v0.2.1]

#### Changed
- New main screen in the style of the Longge SC firmware's classic menu: a glossy top bar with folder tabs for the pages (the open one is a tab in the page colour) and the path, the list with 16x16 icons and a glossy selection bar that glides, and a glossy footer with the keys and the clock; messages show in the footer. A new folder or page slides in and fades over the page. Drawn with two tiled backgrounds and a few sprites (no 3D), so it moves at any refresh rate. Colours: the firmware's Midnight theme for now. The bottom sheets (START, SELECT, Y) are still the old ones; they come next.

### [enhanced-v1.12.3]

#### Added
- Theme `superfw`: the look of the Longge SC firmware menu (near-black page fading into deep blue, a solid blue block for the selected row), a sample for restyling the rest.

### [enhanced-v1.12.2]

#### Fixed
- The GBA SD page listed the DS card: the Supercard's card is not the default drive, so its folders are now listed and entered by their full `gba:/` names.

### [enhanced-v1.12.1]

#### Fixed
- A on a game of the GBA NOR page or a `.gba` of the GBA SD page did nothing: the browser did not let the GBA slot page open from the list, only from the START sheet.

### [enhanced-v1.12.0]

#### Added
- START, Unknown: lists the files with an extension the launcher does not know, to copy, move, rename or delete them with SELECT (A does nothing on them).
- The text reader scrolls smoothly: Up and Down glide a line at a time (hold to keep going, the two screens stay one flow), and Auto scroll (was Auto turn) moves the text slowly upward at the chosen seconds per page. Left and Right still turn pages.

#### Fixed
- The theme selector froze when moving up and down: its file thread had a 4 KB stack, as the main one had before.
- The Supercard firmware update finds a `.fw` in the DS card root too, not only in `/_pico/longge`.

#### Changed
- The main screen has pages, switched with L and R and named along the top: Favorites (every favorite game; A opens its folder), NDS SD, GBA SD (the Supercard's SD card; A on a `.gba` opens the GBA slot page with it) and GBA NOR (a placeholder). L and R no longer jump through a long list.
- SELECT opens the file menu: Multi-select, Select all, Copy, Cut, Paste, Rename, New folder, Delete, Info, Clear marks. Copies are read back and compared, a cut across the two cards copies first and deletes the original only once the copy is whole, and a name that exists already asks. The layout is picked in START, Display.
- The four icon buttons at the edge of the list are gone (B up a folder, Y menu, START has Display and the GBA slot page), so the lists use the whole screen below the page names.
- The small list rows keep visible round corners in every theme (0 percent still means square), and the backgrounds alternate the rounding of their colors every frame, so smooth gradients no longer band, with a faint glass sheen at the top and bottom edge.
- The Longge DS GBA slot pages are part of the launcher (START, GBA slot): the game picker, the file manager between the two cards, the Supercard firmware tools and the DSpico USB mode.
- Longge theme (`longge`): the near-black blue gradient look of the Longge DS pages, with the accent taken from the DS user's favourite colour (`accentFromUserColor` in `theme.json`, see [Themes.md](docs/Themes.md#modern-type)).
- Longge DS 0.15: the frame meter is off (UI_FRAME_METER=1 turns it back on), and
  the GBA border's bottom left no longer shows the handoff debug codes ("DS x W ok C ok"): it
  says "battery low" when it is, or that the clock didn't reach the cart. 0.14 was checked on
  hardware (2026-12-15): smooth, and delete works.
- Longge DS 0.14: the cursor is drawn by the DS's sprite hardware (a soft see-through fill and an
  antialiased edge, double-buffered in VRAM E), so moving it redraws nothing. Pages are drawn once
  and kept; a focus change only redraws the hint bar, the top screen waits 3 frames and then
  redraws only its description band, settings redraw only the row that changed, lists redraw only
  the list band when they scroll. A frame meter sits at the bottom centre: the longest work time
  of the last 60 frames in ms (16.7 = a whole frame) and the number of missed frames, red when
  either is too much. The GBA border shows the date and weekday only (its clock stood still in GBA
  mode). Delete checks with f_stat that each item is really gone and shows the failing step, the
  FatFs code and the attributes if not. The delete confirmation fills only the focused button
  (it used to fill the red Delete button while No was focused, so A quietly cancelled); a
  cancel says so. Lists stop on whole rows. tools/ui-preview runs the page's UI code on a PC with
  scripted keys and records a video with the key sounds.
- Longge DS 0.13: the GBA slot page is rebuilt to look and move like a DS game. Every screen is
  drawn in RAM and only the rows that changed are copied to the screen in the vertical blank, so
  nothing flickers; text is cached; the cursor, tabs, toggles and highlights glide; pages slide
  in; dialogs, menus and the keyboard slide up over a dimmed page; there are key sounds (can be
  turned off). New layout: a home screen with the game that starts (A or START) and four tiles
  (Games, Files, Settings, Tools); Settings with toggles and segmented controls; Tools as a list
  with a help text on the top screen; the game picker with All / Recent / Favourites tabs; the
  file manager with DS card / GBA card tabs. Everything works on the bottom screen alone, with
  the keys or the pen; the top screen only shows the clock, details, covers and screenshots.
  The top screen waits until the cursor rests before it reads covers and screenshots from the
  SD card. Stand-alone app: B asks before powering off. Compile-only: not run on hardware yet.

#### Added
- Three modern themes, `modern-night`, `modern-mist` and `modern-handheld` (in `/_pico/themes/`):
  smaller, tighter rows, a card for the highlighted game on the top screen, and an accent colour
  taken from the highlighted game's icon that blends over when the selection moves. Pick them in
  the theme screen; theme type `modern`, see [Themes.md](docs/Themes.md#modern-type).
- Two denser list layouts: Small icon list (an 18 px row with a small icon and the title) and
  Compact list (only the file name, a row just taller than the text).
- SELECT, pressed and let go on its own, switches to the next layout and names it at the bottom
  of the screen; the highlighted game stays highlighted. SELECT + A is still the random game.
- START opens a settings sheet: Theme (the theme screen), Display (layout and sort) and 75 Hz.
  Holding START still saves a screenshot of both screens.
- 75 Hz, an experimental switch in the START sheet: the screens refresh about 75 times a second
  instead of 60, by shortening the blank lines at the bottom of each frame, the way the
  WonderSwan emulators for the DS do it. Animations and key repeat keep their timing, so
  everything just moves more smoothly. It is off by default and saved as `refresh75Hz` in
  `settings.json`; holding SELECT while the launcher starts turns it off. Only tried in an
  emulator so far.
- Y opens the menu of the highlighted item (it used to open cheats), and the menu has a Cheats
  entry first for DS games, next to New save.
- In list layouts, Left and Right move a page up and down.

- Twenty modern themes in all, each with its own colours, background pattern, focus style and
  corner size, and a preview in the theme picker. The selection slides and springs into place
  in every layout instead of jumping, and the icon grids keep the selection frame on its cell
  at the screen edges.
- A clock, the date and this week's days on the top screen in the modern themes.
- The 75 Hz switch became Refresh, which steps through 60, 62, 66, 70 and 75 Hz. At 75 Hz a DS
  Lite's 3D engine gets too few lines to draw ahead of the screen, so the steps in between are
  there to find the fastest clean one on a given console.
- Built-in icons for GB/GBC, NES, Master System/Game Gear, WonderSwan, Neo Geo Pocket, PC Engine,
  SNES and Mega Drive ROMs, for text files and for pictures, and default associations that open
  those ROMs with the matching emulator in `/_pico/emulators/` (GameYob, nesDS, S8DS, NitroSwan,
  NGPDS, NitroGrafx, SNEmulDS, PicoDriveTWL) when no association says otherwise.
- Auto start (launch the last game; hold B while starting to stay in the launcher), hidden
  games, and key sounds, all in the START sheet.
- A text reader for `.txt`: GBK, UTF-8 and UTF-16 detected, chapters, bookmarks, jump to a
  point, automatic page turns, reading with the console held like a book, four colour themes,
  line spacing. Place, encoding and bookmarks are kept per book in `/_pico/reader/`.
- A picture viewer for BMP, PNG and JPEG: zoom, pan with the D-pad or by dragging with inertia,
  double tap to zoom, turn for portrait pictures, L and R or a swipe for the previous and next
  picture, with a thumbnail and the file's details on the top screen.
- Manual in the Y menu opens the pictures in `/_pico/manuals/<game name or game code>/` in the
  picture viewer, L and R turning pages.
- Every launch keeps a copy of the game's save in `/_pico/backups/` (three per save, none when
  it matches the newest), and Save backups in the Y menu lists them and puts one back, keeping
  the save it replaces as a copy too.
- GBA cart in the START sheet starts the game in the GBA slot (DS and DS Lite), on the bottom
  screen or the top one (GBA on), with a frame around the picture on the other part of that
  screen: `/_pico/gbaborder.bmp` (a 256x192 BMP) if it exists, otherwise a gradient in the
  theme's accent with the date and the game's title.
- Screen off in the START sheet: after 1, 3 or 5 minutes without a key the screens fade out and
  the backlights go off; the first key wakes them without doing anything else.
- Intro in the START sheet: the start-up page with a short chime, or straight to the list.
- On a DSi (the same file runs on both): a battery with its level on the top screen clock, and
  a bolt while it charges (a DS shows the battery only when it is low); brightness through the
  DSi's own levels; and the ARM9 at 133MHz while the launcher runs, put back before a game
  starts. Not tried on a DSi yet.

- Draw, a choice of 3D or 2D on the sorting row of the display settings (`romBrowserList2D`).
  3D is the old way: the background, the rows' text and the sliding selection are drawn by the
  3D engine. 2D draws the same layouts with the 2D engine: the background gradient and moving
  pattern on background 3 with a colour per screen line, the text as sprites and the selection
  as sprite shapes rasterised from the same rounded outline, glow and colours as the 3D one. The
  two look the same; 2D exists so the faster screen rates can be used (see Refresh below).
- Refresh now holds any frame that draws with the 3D engine at 62 Hz, the fastest rate where the
  3D picture stays in step with the 2D one on a DS Lite. 66, 70 and 75 Hz apply only while
  nothing on screen needs 3D, which in practice means the list and grid layouts with Draw set to
  2D; the menus, cover flow, the short messages and custom themes still draw in 3D and run at
  62 Hz while they show.

- GBA slot page (Longge DS): the GBA button in the app bar opens a page for the cart in the GBA
  slot. It picks the screen the GBA game shows on, the backlight level (NDS Lite; the original
  DS only has on and off) and a 256x192 border around the 1:1 picture. The border shows the
  date, the NDS user name, the time the game started, a low battery warning, and a wish with
  confetti on the user's birthday; `/_pico/longge/gbaborder.bmp` (256x192, 24 bit) replaces the
  gradient. With a Longge SC cart, the NDS clock, model, name, birthday and language go to the
  firmware through a block in the cart's SDRAM, so the game clock starts at the right time.
  DS mode only; untested on hardware so far.
- Longge DS as an app of its own: `make longge-ds` builds `LONGGE_DS.nds`, which opens straight
  on the GBA slot page. Start it from any launcher (DSpico or a DLDI flashcart) to try the GBA
  slot without replacing `_picoboot.nds`. It keeps its settings in `/_pico/longge/settings.json`,
  away from the launcher's, and its Back button powers the console off.
- Longge DS 0.11: firmware tools in the GBA slot page's Tools menu. "Check the firmware" reads
  the flash's CFI data, the firmware headers at 0 and 0x20000 and the main firmware's checksum
  (read only). "Copy the flash to the DS card" saves the first 2 MiB to
  `/_pico/longge/flash/` (the newest 3 are kept, every copy is read back). "Update the firmware"
  takes a Longge SC `.fw` from `/_pico/longge/` or the GBA card's SD root, checks the file (magic,
  SuperChis build, whole-file and main checksums, rescue loader), needs the rescue loader already
  in the cart and a flash with 128 KiB-aligned sectors, asks twice, copies the flash first, then
  erases and writes only the main firmware at 0x20000 (its header last) and reads it all back.
  The first 128 KiB (the rescue loader) are never written. Message boxes now wrap long text.
  Compile-only: not run on hardware yet.
- Longge DS 0.10: the NDS works on the Supercard's SD card itself (a port of SuperFW's SD driver
  in `arm9/source/gbaSlot/scsd`, GPLv3, see `licenses/SuperFW-GPLv3.txt`; every write is read
  back and compared). New on the GBA page:
  - **Game**: pick a game on the cart's SD card with the bottom screen (tabs All / Recent /
    Favorites, shared with the firmware's own lists; X stars a game, Y shows its screenshots on
    the top screen with its cover). Longge SC v0.65 and newer open that game's load window at
    boot (A starts it); older firmware ignores it. X on the row, or a tap on its left third,
    goes back to the firmware's menu.
  - **Save backup** (on by default): before the GBA starts, the game's .sav goes to
    `/_pico/longge/saves/<game>/<date time>.sav` on the DS card, and a save still waiting in the
    cart's SRAM (the firmware writes it to the SD card at the next boot) goes there as
    `<date time> sram.sav`. The newest 10 of each are kept.
  - **Tools > Files**: a file manager for the DS card and the GBA card side by side (L/R or the
    tabs). SELECT marks, X copies to the other card, Y opens copy / delete / rename / new
    folder / mark all. Copies keep the file dates, ask before overwriting, and are checked after
    writing (read back on the GBA card, a checksum on the DS card); deleting asks twice.
  - Files written by the NDS get the NDS clock as their date (FatFs `get_fattime`).
  Only built so far, not run on hardware.
- Longge DS 0.9: the NDS reads the Supercard SDRAM right. The GBA slot's first access is now
  10 cycles: with 6 or 8 the NDS read the address left on the bus, with 18 it read ffff (all
  three measured over USB on a DS Lite; PHI makes no difference). USB mode starts with the same
  timing. The border's read check should now show 474c.
- Longge DS 0.8: the USB page shows counts instead of yes/no marks: card interrupts, event
  reads, events, commands sent, the last raw event, the SD card size, and a once-a-second read
  of the SD card's first sector (its end should read AA55). 0.7's event, reset and request marks
  never changed: that part of the code was missing from the commit.
- Longge DS 0.7: on a real DS Lite 0.6 opened USB but the PC never saw a device, and the stand-alone
  app drew its page on the top screen (the loader leaves engine A on top). The page now puts
  engine A on the bottom screen itself. The USB screen shows what the DSpico said (card interrupt,
  any event, bus reset, a request from the PC, or no answer at all, which points to DSpico firmware
  without the USB commands), and the ARM7 now also asks for USB events once a frame instead of
  only on the card interrupt.
- Longge DS 0.6: USB mode on a DSpico. A USB button on the GBA slot page (shown only when the
  DLDI driver is the DSpico's) turns the DSpico's USB-C port into a USB drive for its microSD card
  and a serial port with a small debug monitor: `r8/r16/r32`, `w8/w16/w32`, `sc` (Supercard mode),
  `ex` (slot timing and PHI), `dump` and `crc`, limited to the GBA slot. `tools/longge_usb.py`
  talks to it from a PC (`probe` runs the SDRAM read test). The USB stack is TinyUSB
  (`libs/tinyusb`, MIT) with the DSpico device driver from LNH-team/dspico-usb-examples (zlib),
  running on the ARM7. The only way out of USB mode is powering off. Compile-tested only.
- Longge DS 0.5: usable without a top screen. GBA games go to the bottom screen by default (the
  setting moved to a new key, so installs that saved the old top default get the new one), and
  the bottom screen's header shows the cart (Longge SC version, no cart, plain cart) and a low
  battery. The 0.4 probe found 0xFFFF with every PHI setting; the border keeps showing it.
- Longge DS 0.4 (probe): the handoff works on a real SuperChis, but the NDS reads the cart's SDRAM
  as 0xFFFF. The border's bottom left now shows the block's first halfword read with the slot's
  PHI clock off, 4, 8 and 16 MHz (474c is right), to find out whether the NDS can read the cart
  at all, which the dual-screen picker needs.
- Longge DS 0.3: the handoff reaches the firmware. On a real SuperChis the NDS reads the cart's
  SDRAM back wrong although the writes land (the firmware found every halfword as written), and
  0.2 cleared the block on that bad read back, wiping the handoff itself. The read back is now
  only shown on the border (matched halfwords, then the first halfword read), never acted on, and
  the "A to start anyway" stop is gone; the firmware's checksum decides. The cart's version on
  the border no longer gets cut off.
- Longge DS 0.2: the border shows how the handoff went, for debugging. Bottom left: the app
  version, then "W ok C ok" when the block and three test blocks in the cart's SDRAM read back
  right after writing (W) and again just before the switch (C), or the halfword counts (H of 646,
  A B C of 256) when something is missing. When writing fails the page waits for A. The start
  time moved next to the date. The cart's Longge SC version is read from the main firmware's
  header when the rescue loader is in front.
- Chinese file names and game titles. The built-in fonts have no Chinese glyphs, so the launcher
  loads `/_pico/fonts/cjk.nft2` from the SD card when it exists and uses it for every character
  the built-in font lacks; with it, a DS game shows its Chinese banner title when it has one. Without
  the file nothing changes. See [Chinese.md](docs/Chinese.md).
- A DS game can start in a language other than the console's. Language in the menu, next to New
  save, moves the highlighted DS game to the next language of its region and names it; Console
  is the default. The choice is `gameLanguage` in `gamedata.json`. It needs a Pico Loader
  Enhanced newer than v1.0.1, where tasken wrote the part that sets the language: with v1.0.1 and
  earlier, or the official Pico Loader v1.7.1 and earlier, Language is faded. Some games keep the
  console's language whatever it says. Going back to v1.11.0 or earlier deletes `gameLanguage`
  from `gamedata.json` the first time it saves. Cobalt246 asked for it (#45).
- The save picker shows the day and month each save was last played, and a save named in PicoDex
  shows that name in place of Main save or Save N. Both are `saves` in `gamedata.json`, and the
  dates stay as they were while launch tracking is off. Going back to v1.11.0 or earlier deletes
  `saves` from `gamedata.json` the first time it saves.

#### Changed
- Play time is measured now, with Pico Loader Enhanced: the loader counts the frames a DS game
  runs and hands them to the launcher when you leave the game with the in-game exit. Time asleep
  is not counted, and a session that ends with the console switched off adds nothing, and neither
  do games without the in-game exit or the official Pico Loader. It shows per game and in total in
  the statistics panel, and per game in the favorites panel. The play time earlier versions
  counted, the clock until the next launcher boot, stays in `gamedata.json` as `playMinutes` and
  is no longer shown. Going back to v1.11.0 or earlier deletes `playSeconds` from `gamedata.json`
  the first time it saves.

#### Fixed
- A red "Data abort" screen at power on, with nothing else on it, on real hardware (an emulator
  started fine). A part of the C++ runtime asked for memory from its static constructor, before
  the launcher had made its heap; the heap is made before any static constructor runs now.
- At 66, 70 and 75 Hz the selection bar moved about 1.2 rows per row and slid off the screen, and
  the selection frames sat beside their items in every layout. Those rates restart the line count
  once more after the 3D engine has begun drawing the next frame, which puts the 3D picture out of
  step with the sprites. Frames that use 3D are now held at 62 Hz (see Refresh above).
- The Chinese font is read through a file kept in main memory: the main stack is in DTCM, which
  the ARM7 card driver cannot reach.
- Longge DS 0.12: copying a file to the DS card failed with "read back does not match" when the
  file's last sector was partly filled. FatFs keeps a file's sector buffer in its FIL, a FIL on
  the stack sits in DTCM (0x02FF0000), and the ARM7 that runs DLDI and the DSi SD card can't see
  DTCM. Buffers there now go through the aligned bounce buffer like unaligned ones. Saves and
  flash backups are whole sectors and were not hit; settings files may have been.
- Longge DS 0.12: one press or tap no longer counts twice. A key still held from the press that
  opened a dialog or the file manager was read as a new press by the next screen, and the touch
  screen can read "up" for one frame in the middle of a tap. Each screen now starts from the keys
  as they are, and the pen counts as lifted after 4 frames up.
- Titles in the file list could come out blank, repeated, mixed up or from the folder just left
  after scrolling fast with L and R or going to the parent folder. From the same cause, holding L
  and Down while pressing B over and over made the folders disappear one by one until the
  launcher stopped taking input (#56). cgimenes found both causes (#42).
- Scrolling fast through a big folder could garble a title or an icon: an item that scrolled away
  had its file info freed while it was still loading. Changing the view, the sort or a filter
  during a load had the same problem. cgimenes found it (#40).
- The display settings sheet opens with the focus on the layout in use. It opened on the first
  one, whichever layout was in use. cgimenes found it (#43).
- Games with a file name longer than 96 bytes keep their favorite and completed marks, launch
  count, last played date, play time and last save used. Nothing was stored for them, and X gave
  no sign of why. Names of up to 255 bytes are stored, the longest the launcher reads from the
  card. Going back to v1.11.0 or earlier loses what was stored for those games the first time
  it saves. OneSidedPrism reported it (#46).
- Marking a favorite or a completed game, or anything else that saves `gamedata.json`, no longer
  turns some colors of the bottom screen wrong for a moment, such as a black bar in the menu or
  the first row of the menu in other colors.
- Taking a screenshot no longer shows a frame of wrong colors on the bottom screen before and
  after the black flash, and with a custom theme the background no longer goes missing for a
  frame just before it. The flash lasts a frame longer.
- The "Screenshot saved" message and the other short messages at the bottom no longer show the
  theme's background through their box while they appear and go away, which on a dark theme
  looked like a smudge.

### [enhanced-v1.11.0]

#### Added
- Save slots: a DS game can keep up to nine extra saves, `<game name>.sav1` to `.sav9`, the names
  TWiLight Menu++ gives them, next to the game or in the saves folder. A on a game that has any
  opens a sheet to pick the save, on the one the game was started on last time, with + New save
  while a name is free; a game without extra saves starts right away, as before. To give a game
  its first extra save, highlight it and pick New save in the menu. When `<game name>.sav3` would
  not fit in the path the loader gets, picking Save 3 shows `Name too long for Save 3` and the
  game doesn't start. Deleting a game deletes its extra saves too. The save each game was started
  on last time is `saveSlot` in `gamedata.json`. Based on BigBrainAFK's pull request (#32).

#### Changed
- The menu's two filters share a row and no longer say on or off; a filter that is on still has
  its name and icon in red or green. While a DS game is highlighted, New save has a row of its
  own above them.
- The favorite heart is red on every theme. On the top screen, in the statistics panel and in the
  recently played list it took the theme's main color, while the menu's Only favorites filter was
  red.

#### Fixed
- The delete confirmation gives the save's name a line of its own. With a long name the line was
  cut before it said whether the save is deleted or kept.
- A DS game whose folder can't be read when it is launched, because the folder's path is too long
  or the card fails to read, stays in the browser with `Folder path too long` or `Couldn't read
  the game`. It used to start with the folder missing from its path.

### [enhanced-v1.10.0]

#### Added
- Delete a theme from the theme selector. The trash button at the bottom of its app bar deletes
  the highlighted theme's folder after a confirmation that names the theme and its folder (X
  confirms, A or B cancel), and the selector starts again without it. The theme in use, `material`
  and `raspberry` can't be deleted, and nothing is deleted when a file inside is read-only or the
  folder is deeper or larger than a theme should be. Tracked in #5.

#### Changed
- ROMs opened through a file association, such as GB or SNES ROMs run by an emulator, count as
  games: X marks them favorite, holding X marks them completed, Delete game deletes them,
  SELECT + A can pick them, and the statistics panel counts them in the folder. Deleting one
  keeps its save, since an emulator may name its save its own way and a `.sav` with the same
  name may belong to a DS game; when there is a save, the confirmation says it is kept. `.gba`
  and `.nds` games work as before. Text, pictures, video and music (`txt`, `bmp`, `png`, `jpg`,
  `jpeg`, `gif`, `dpg`, `avi`, `mp3`, `ogg`, `wav`, `mod`, `xm`, `mid`, `nsf`) are still not
  games. Requested in #29. The idea and the file type change come from djaysan's
  pico-launcher-dsbios.

#### Fixed
- Homebrew whose header says it is for the DSi only, like Pokémon Chest, launches on a DS again. The
  check added in v1.9.0 turned it away with `Needs a DSi or 3DS`, but many homebrew apps say that
  and still run on a DS; the check now only looks at games. Reported in #30.
- In the theme selector, a folder whose `theme.json` can't be read shows its own name, and A does
  nothing on it. The list reuses its rows as it scrolls, and such a row used to keep the theme it
  showed before, so A could apply that other theme.
- The cover tools no longer end in an error when their output is piped or redirected on Windows
  (fixes #13), and a cover whose write is cut short no longer stays on the card under its real
  name, so the next run fetches it again (fixes #14).
- `.agb` files show up and open with an `agb` file association in `settings.json`. The
  association was looked up as `gba`, so they stayed hidden. An `agb` association now opens only
  `.agb` files, and `.gba` files go by their own `gba` one.

### [enhanced-v1.9.0]

#### Added
- A saves folder. With `"saveLocation": "saves"` in `settings.json`, a DS game's save lives in a
  `saves` folder inside the game's folder, the layout TWiLight Menu++ uses, so both launchers can
  share one card. A save still next to the game is moved into the folder the first time the game
  is launched, deleting the game removes the save from the folder, and `saves` folders stay out of
  the browser. Off by default. Homebrew, DSiWare and games launched through an emulator keep
  their saves where they were. Asked for in LNH-team/pico-launcher#63.
- Closing the lid puts the console to sleep, and opening it wakes it where it was. From
  marlooonxdd (#23).
- A switch for launch tracking. With `"launchTracking": false` in `settings.json` the launcher
  keeps no record of launches: no launch count, no play time, no last played date. What was
  recorded before stays, and favorites and completed keep working. On by default. Asked for
  in #9.

#### Changed
- Focus and selection look the same way on every button. The chosen option keeps its colored
  circle, as before, and the button you are on now has its icon in the theme's accent color and
  a light tint of that color behind it. Focusing an option that was not chosen used to paint it
  like a chosen one. The menu's rows follow the same rule, with the accent icon on top of their
  highlight bar.
- The theme selector is always drawn as a Material theme, in the colors of the theme you use
  (its primary color and its dark setting). A custom theme's own cells and backgrounds could
  make the list you change it from hard to read. The top screen still previews the highlighted
  theme.
- The theme selector no longer shows the version in the corner of the preview, where it covered
  the picture. The about sheet shows the version and the commit, and the boot screen shows them
  while the launcher loads.
- The icon buttons' selector VRAM offset starts at zero instead of whatever was in memory. Nothing
  drew before it was set, so nothing changes on screen; it is an uninitialised member less. From
  marlooonxdd (#24).

#### Fixed
- The brightness row in display settings only shows on a DS Lite. On an original DS, a DSi, or a 3DS
  running from a DSpico, its four levels did nothing (#27).
- The four brightness levels have icons that tell them apart: the second and third used to look
  the same.
- On a DS or DS Lite, a game made for the DSi only is no longer launched into a white screen:
  the launcher says `Needs a DSi or 3DS` and stays in the browser. Nothing changes on
  a DSi or 3DS. Promised in #22.
- The short message at the bottom of the screen no longer cuts off the tail of letters like g
  and y.
- Custom covers with fewer than 256 colors, or saved with a newer BMP header as GIMP does, are
  drawn as they are instead of as colored noise, and covers saved top to bottom are no longer
  upside down. A cover or icon the launcher can't read gives way to the next one in line, so it
  no longer draws garbage or blanks out the game's own icon. Reported by shin on Discord.
- In the cover flow layout, pressing Down from the app bar in an empty folder leaves the highlight
  where it is. It used to vanish, and A did nothing until Up or B.

### [enhanced-v1.8.0]

#### Added
- An about sheet, behind the small button in the menu's title row: Pico Launcher by the LNH
  team on one side and Enhanced by rasalopa on the other, the version with its commit and the
  repository the build came from, and a cheat sheet of the controls that have no button of
  their own. A build from another repository names that repository, so a build always says
  where it came from.
- The launcher says which build it is: the version at the top-right of the statistics panel,
  and the version with the commit it was built from on the bottom screen while it boots and
  at the bottom-right of the theme selector's top screen, so a report can name the build.
- A gold star above the game's icon marks the most launched game, the one that heads the
  statistics panel's list.

#### Changed
- The app bar is down to three buttons: back, a three-dot menu and display settings, from the
  six the fork had grown to (upstream has two). Recently
  played, favorites, statistics, delete game and the favorites and completed filters moved into
  the sheet the menu opens, each with its name, and the two filters say `on` or `off` there.
  The long presses on the clock and the heart went with their buttons, so no app bar button
  hides a second action behind a hold any more. Picking a panel from the menu opens it in the
  menu's place.
- The theme selector opens on the theme you are using instead of the first one in the list,
  so a long list no longer has to be scrolled to find it (fixes #17).
- The letter an L/R jump lands on now appears for a moment at the bottom of the touch
  screen, the same way the screenshot message does, instead of replacing the game count on
  the top screen. It shows on every theme, including the ones that hide the count.
- The game count left the top-left of the top screen and heads the statistics panel instead,
  as the count of the folder you are in. Themes that position or hide `topGameCount` keep
  loading; the key is ignored now (#18).
- The launch count and play time at the top-right of the top screen are switched off. The time
  counted the clock while a game was open, not play (#9), so it overstated. The code is kept
  behind a switch for when the counting is fixed.
- The favorite and completed markers left the top-right of the top screen and now sit above
  the game's icon, astride the card's top edge, without the pill, drawn as crisp pixel shapes
  with an outline so they read on any theme. A custom theme that does not place them itself
  gets them above its icon the same way; one that sets `topLaunchInfo` keeps its pill where
  it put it.
- The statistics panel drops its total launches and play time line for the same reason, kept
  behind a switch the same way. The three most launched games keep their launch counts.
- The statistics panel was redrawn: a row of four figures with an icon each (games in the
  folder, played, favorites, completed), the three most launched games in a list with the
  counts against the right edge, and the last game played next to the clock icon. Names
  show without their file extension there.

### [enhanced-v1.7.0]

#### Added
- Hold START for about half a second to save a screenshot of both screens to
  `/_pico/screenshots`, as two BMP files that share a number. A short message on the lower
  screen confirms the write, or tells you it could not save. Sent upstream as PR #85.
- Folders can have their own cover: a `cover.bmp` placed inside a folder is used as that
  folder's cover. Merged from upstream, where tasken built it.

#### Changed
- Launching a random game is now SELECT + A instead of SELECT on its own. On the DSi,
  SELECT + volume adjusts the brightness, so a bare SELECT kept launching games by
  accident while browsing (fixes #11).
- The statistics panel moved from START to the clock button: hold it for about half a
  second, the same way holding the heart opens the favorites panel. A short tap still opens
  the recently played list.

#### Fixed
- Leaving an empty folder no longer strands the highlight on the app bar's back arrow; the
  focus lands on the folder you just left, as it does everywhere else (fixes #10).
- A stale sprite no longer flashes at the top left of the top screen during the boot splash
  and on slow theme loads.
- The cover tools work off a Mac: `--sd` is parsed properly in both fetchers (the documented
  flag used to print the usage and exit), a card that never had covers no longer ends in a
  traceback, a mistyped option is refused instead of installing for real, and flat box art
  with few colours converts. On Windows, downloading a cover no longer fails with a
  permission error (fixes #12).

### [enhanced-v1.6.0]

#### Added
- L and R jump to the previous or next initial in the game list, so a folder with hundreds
  of games can be crossed in a few presses. They keep paging in the cheats, favorites and
  recently played lists.
- While jumping by initial, the top-screen game count briefly shows the letter you land on,
  so it stays easy to see where you are, then settles back to the count.
- The cheat list wraps around at both ends, so the bottom of a long cheat database is one
  press up from the top. A sub-category's back button still comes first.
- The cheats sheet shows `X: all off` next to the cheat description while cheats are
  listed. Disabling every cheat with X was already supported, it was just invisible.
- The cartridge banner reads `Enhanced` under the title, so companion tools can tell the
  fork from stock Pico Launcher by reading the ROM's banner.

#### Fixed
- Picking a game from the recently played, favorites or delete panel now lands the focus on
  the game, so the next press acts on the list instead of reopening the panel.

### [enhanced-v1.5.0]

#### Fixed
- Favorites and completed marks now belong to the ROM file, so the browser filter and the top screen always agree. Filtering by favorites could come up empty, and on a renamed ROM pressing X unmarked the game instead of marking it
- ROM hacks no longer inherit their base game's favorite, completed mark and play time, and two copies of a game are tracked separately (fixes #1 as well as #7)
- Empty folders no longer reappear while browsing: probing a folder with a filter active read every ROM in it and ran out of its budget, so every folder checked afterwards was shown again
- Saving game data is now atomic and refuses to overwrite a file it could not read, so an interrupted save or a corrupt file can no longer wipe every favorite and play stat
- The focus highlight on app bar buttons is genuinely visible now; the v1.3.0 attempt was too subtle to see on hardware
- Going up a folder lands on the folder you just left instead of jumping back to the first entry
- The delete button is dimmed while a folder is highlighted, since only games can be deleted
- Favorites and recents entries whose file is gone no longer drop you at the card root when activated
- ROM file names longer than 96 bytes are refused instead of being silently truncated, which used to merge two files with a long shared prefix into one entry

### [enhanced-v1.4.0]

#### Fixed
- The game count and launch info on the top screen are readable on any theme: they sit on launcher-drawn chips instead of relying on the theme's artwork for contrast, and custom themes can position or hide them (issue #4)

### [enhanced-v1.3.0]

#### Added
- Favorites panel: hold the heart button to see all favorites from every folder and jump to any of them
- Marking a favorite or completed game now stores its path, so the favorites panel works for games never launched

#### Fixed
- The focus highlight on app bar buttons is now clearly visible while moving with the dpad
- Homebrew ROMs carrying the `####` placeholder game code no longer share one gamedata entry (favorites, completed marks and play time no longer bleed between them)

### [enhanced-v1.2.0]

#### Added
- Screen brightness control for the DS Lite: a Light row in the display settings sheet with the four backlight levels, remembered across boots and active in-game

### [enhanced-v1.1.0]

#### Added
- Completed games: hold X on a game to mark it as completed, shown as a green check on the top screen
- Completed filter with a check button in the app bar (green while active)
- Completed count in the statistics panel

### [enhanced-v1.0.0]

#### Added
- Game count of the current folder on the top screen
- Random game launch with the SELECT button
- Favorites toggled with the X button, shown as a heart on the top screen
- Favorites filter with a heart button in the app bar (red while active)
- Recently played panel (clock button in the app bar); tapping an entry navigates to the game
- Statistics panel (START button)
- Per-game launch tracking (launch count and last-played date on the top screen)
- Approximate play time per game, with totals in the statistics panel
- Game deletion (trash button with confirmation); removes the ROM and its save file
- Per-folder background music with a `bgm.bcstm` file inside a folder
- Optional time-of-day theme backgrounds (`topbg_night.bin`/`bottombg_night.bin`, shown 20:00–6:59)
- Persistent per-game data in `/_pico/gamedata.json`, keyed by gamecode with filename fallback and self-healing renames
- Desktop helper tools for covers, banners, icons and night backgrounds (see `tools/`)

## [Unreleased]

### Added
- Support for custom BMP icons for games and folders - by @tasken
- Support for custom NDS banners (custom titles, subtitles and animated icons) for games and folders - by @tasken
- Theme selector
- Support for custom folder covers via a cover.bmp file placed inside the folder - by @tasken

### Fixed
- Top screen cover is now displayed/hidden correctly when placed partially or fully off-screen
- DSi banners with missing DSi part now fall back to the DS icon
- Game-code cover lookup no longer searches on a stale buffer when a file has no game code

## [v1.3.0] - 18 Apr 2026

### Added
- Ability to set the position of the top screen cover image in custom themes
- Support for fast scrolling with the L and R buttons in coverflow display mode
- Support for touch input

### Fixed
- Use after free bug with the texture load request in Label3DView. This occurred for example when spamming B in banner list mode.

## [v1.2.0] - 29 Mar 2026

### Added
- Support for cheats with Pico Loader API v3
- Hide files/dirs with hidden attribute, or with a name starting with a period
- New customization options for custom themes
    - Position of elements on the top screen
    - Text colors
    - Blend colors

### Changed
- File name on the top screen now uses marquee when too long

### Fixed
- Improve error handling for banners to better detect if a rom has a valid banner

## [v1.1.0] - 11 Jan 2026

### Added
- Support for Pico Loader API v2. This makes it possible to return to Pico Launcher from supported homebrew applications.

## [v1.0.0] - 25 Nov 2025
- Initial release
