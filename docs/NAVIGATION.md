# Navigation

How the cursor and the visible window move in Open MainUI. Where this differs from stock MainUI, it is on purpose: the aim is a UI that behaves predictably, not a copy of every stock quirk.

## Button mapping

At start, as stock does, MainUI hands the `keymap` in `system.json` (default `L2,L,R2,R,X,A,B,Y`) to the device's button driver, which remaps the physical buttons for MainUI and every other program. A remapped button, such as X set to act as B, then does on every screen what the button it is mapped to does.
A missing `keymap`, or one that is not eight comma-separated names from the default (`L2`, `L`, `R2`, `R`, `X`, `A`, `B`, `Y`, repeats allowed), hands over the default. Stock hands over any string, which could leave the buttons unusable everywhere until MainUI starts again.
The tables below name the buttons after mapping.

### A and B swapped

An empty file named `.swapab` in `.tmp_update/config`, which RedOnion's Tweaks writes, swaps A and B in MainUI: B opens, launches, selects and answers OK, and A goes back, closes and cancels, on every screen, in its menus, dialogs and keyboards. The button hints show the B picture beside what confirms and the A picture beside what cancels, keeping their places, texts and the theme's pictures.
MainUI reads it once at start and never writes it. It swaps the A and B the button driver sends, after the `keymap` above, so a button mapped to act as A then cancels. Everything else stays: X, Y, Select, Start, Menu and their shortcuts, Menu with A or B for keymon, and the buttons in games, emulators and other apps. Without the file, A and B are as before.

## When buttons act

A, B and X act when pressed; stock acts on their release. Acting at once makes moving through the menus faster, and a held A cannot answer a question twice (see [Confirmations and messages](#confirmations-and-messages)). Y, Select, Start and Menu act when released, as in stock: Onion's keymon uses them for shortcuts and combos, which must not also act in MainUI.
B, and X where it acts as B, act once per press: held down, they do nothing more until released, so a held B goes back one level, not several.
A that opens something, a main menu section, a console, a folder, a Favorites folder, the language list or a Settings page, or that picks a context menu row other than Start, also acts once per press: held down, it does nothing more there until released, so it never launches the first game or app of what it opened, also once Apps or a console has been read.
A new press does. With [`.swapab`](#a-and-b-swapped) the same holds for B.

## On-screen keyboard

Every text input (Search, folder names, Wi-Fi's SSID and password) uses the same QWERTY keyboard, with three layers of characters and every printable ASCII character. Below four rows of ten keys are SHIFT, ?#, < and >, SPACE and OK.

The D-pad moves between keys, Up and Down keeping the column; A types the selected key or does what it says, B cancels, and Start or the OK key submits. X types a space, and Y or the DEL key erases the character before the cursor.

L and R move the cursor, a whole UTF-8 character at a time. Select alone, on its release, selects all the text. Text already there when the keyboard opens is not selected: the cursor is at its end, as in stock, so typing adds to it. Typing over a selection replaces it, and moving the cursor deselects it.

L2 (SHIFT) shifts the next character typed, other than a space; two presses within 300 ms lock it as Caps Lock, and another press turns it off. R2 (?#) switches to the symbols and back. Held down, SHIFT and ?# switch once.

The text scrolls to keep the cursor in sight, passwords stay hidden, and the limits on what can be typed are unchanged. Select with L2 or R2, keymon's brightness, does nothing in the keyboard.

## X

X acts as B (back, close, cancel) on every screen, as stock does; in the on-screen keyboard it types a space. Search in a ROM list is in the context menu (Select or Menu). A shortcut set for X in Tweaks (Button shortcuts > MainUI: X button) is run by Onion's keymon instead.

A main-menu tab Onion leaves in `/tmp/state.json` opens when MainUI starts, as with stock: at boot the startup tab set in Tweaks (Recents, Favorites, Games, Expert or Apps), and Expert for Onion's Expert app (Expert in Apps, or Expert set as the X or Y shortcut in Tweaks), also after a return from Apps, where MainUI would otherwise reopen Apps.
A tab opens also when it is hidden on the main menu, and B goes back to the main menu with that tab selected. As stock does, MainUI removes `state.json` once it has read it, so a later start without a new one, such as after keymon's GameSwitcher, opens the screen last shown (below); stock opens the main menu there.

Games and Expert each open on the console last selected in them, also after MainUI was started again, such as after keymon's GameSwitcher.
MainUI keeps both in `/tmp/console-position.json`, by the console's config file (its folder without one), written as soon as the selection changes, so it is lost only when the device is turned off.
A return after a launch or from Search opens what it names instead, and a console that is gone gives the first one.

Started again with neither its own return nor a `state.json` from Onion, such as after keymon's GameSwitcher or a game started from it, MainUI opens the screen last shown, which it keeps in the same file: the main menu, Settings, Apps, Recents or Favorites at their top, or Games or Expert on the remembered console.
When that was a console's ROM list, or a folder or Search's results in it, the console's ROM list opens again at its first entry. A console that is gone leaves its section's console grid, and a section no longer on the main menu leaves the main menu.
A launch's return and a startup tab or shortcut from Onion come first.

Stopped by SIGTERM or SIGINT instead of keymon's SIGKILL, MainUI saves the screen it is on as a launch does, in its own `mainui-screen.json`, and its next start opens that screen exactly as a return from a game: the folder, the row, Favorites, Recents, Apps, Settings or the Search results.
It is used only where the screen last shown would be, so a launch's return and a `state.json` from Onion (Search's results after X, say) still come first, and it is taken at every start, so it is never one from an earlier stop.
Without it (keymon's SIGKILL, a stop while a list or section was still opening, or one it cannot restore) the screen last shown opens, as above. Onion's keymon would send SIGTERM and wait for MainUI to exit before its SIGKILL for the GameSwitcher and its shortcuts to keep the place too; MainUI saves its screen first and then exits as quickly as for a launch.

On a launch, MainUI writes `state.json` with the main menu and the open tab only, which is what Onion's scripts read from it (Game List Options and Random Game take the tab). Stock writes every open screen, down to the ROM folder. MainUI comes back to that folder, with each parent folder's selection, from its own return file (`mainui-return.json`), written at the same moment.

A game is launched with `LD_PRELOAD=/mnt/SDCARD/miyoo/app/../lib/libpadsp.so "<launch script>" "<ROM>"`, the command Onion's own launchers write too (GameSwitcher, Random Game, the start after boot and runtime.sh's own rewrite).
Stock MainUI leaves the preload out for a console with `noaudiofix` (Onion's NDS has it) or with `audiofix` off in `system.json`, adds `PADSP_EN_FLIP=1` for an app with `autoflip`, and offers to create a swap file for a console with `useswap`.
Onion's launchers do none of that and Onion turns swap on at every start, so MainUI launches as they do and the same game starts the same way from either.
Neither file is written when keymon kills MainUI (for GameSwitcher, say), and stock's isn't either; stopped by SIGTERM, MainUI saves its screen in `mainui-screen.json` (above).
Onion's `reset_list.sh` (Game List Options' list reset, also run by the ScummVM and Ports importers) sets the last screen's position in `state.json` to the top: in stock that is the ROM list, which reopens at its first game.
Here that screen is the tab, and the return file is followed instead, so the rebuilt list reopens on the game launched, or at the same row, kept within the list, when that game is gone.

## Console grids

The Games grid shows 4 columns by 2 rows per page, the Expert grid 3 by 3.

| Button | Moves to |
| --- | --- |
| Right / Left | The next / previous console in reading order: along the row, then on to the start of the next row, then on to the next page. At the end of the list it wraps to the first console, and Left on the first console wraps to the last. |
| Down / Up | The console below / above in the same column, also onto the next or previous page. Down into a short last row that does not reach the column takes that row's last console. In the first row Up, and in the last row Down, stay: they never wrap. With the stock navigation, below, it goes round the column within the page, or with `"wrap": false` stops at its ends. |
| R / L, R2 / L2 | The same position one page forward / back, stopping at the first and last console. Stock pages with R2 and L2 only. |

**Differs from stock:** in stock MainUI, Right on the last console of the top row opens the next page at its top-left console. Here Right always takes the next console in order, which is the first console of the row below on the same page. Every console is then reached by pressing Right repeatedly, and the cursor never skips the rest of a page.

With `"grid": {"navigation": "stock"}` in [`console-view.json`](#carousel-and-list), Right at the end of a row goes to the first console of the same row on the next page, and Left at its start to the same row's last console on the page before, as stock does from the top row; on a short page it lands on the last console.
Up and Down then stay on the page, going round its column: Up from the first row goes to the column's last console on that page, and Down from there back to the first; a column with one console on a short page stays.
Past the last page Right goes round to the first, unless `"wrap": false`, which also stops Right and Left at the first and last console in the default navigation. Only the top row's move is known from stock; the lower rows follow the same rule.

### Carousel and list

`.tmp_update/config/console-view.json` can show the consoles of Games, Expert or both as a carousel or a list instead of the grid. The grid stays the default. As in `main-menu.json` and `game-menu.json`, comments (`//`, `/* */` and `#`) and trailing commas are allowed. Every key is optional:

```json
{
  "games": "carousel",
  "expert": "list",
  "apps": "grid",
  "thumbs": "/mnt/SDCARD/Thumbs",
  "count": true,
  "menu": ["refresh_all", "refresh"],
  "carousel": {
    "labels": true,
    "selection": "#FFFFFF38",
    "selection_padding": 12,
    "scale": 1,
    "scale_unselected": 0.7,
    "opacity_unselected": 0.5,
    "gap": 40,
    "offset_y": 0,
    "animation": "slide",
    "duration_ms": 180,
    "wrap": true
  },
  "grid": { "navigation": "linear", "wrap": true },
  "list": { "row_icon": "folder", "thumbs": true }
}
```

| Key | For | Values | Without it |
| --- | --- | --- | --- |
| `games`, `expert` | that section's console page | `grid`, `carousel` or `list`, in lowercase | `grid` |
| `apps` | Apps | `grid` for the [Apps grid](#apps-grid), in lowercase | the list |
| `thumbs` | carousel and list | a folder of console pictures, below, with `_default.png` for consoles without their own | the theme's icons |
| `count` | carousel and list | `false` hides the number of games | shown |
| `menu` | every view, also the grid | the context menu's rows, below | the default menu |
| `carousel.labels` | carousel | `false` hides the console names | shown |
| `carousel.selection` | carousel | `false` or `""` for no background, or `"#RRGGBB"` (opaque) or `"#RRGGBBAA"` for a thumbnail's | the theme's, or the plain default, about 12% of the selected names' colour |
| `carousel.selection_padding` | carousel | pixels of plain background round the selected thumbnail, 0 to 40 | 12 |
| `carousel.scale` | carousel | the selected picture's size, 0.5 to 1 of its usual one, a theme icon's cell and tile with it; the neighbours keep `scale_unselected` of it | 1 |
| `carousel.scale_unselected` | carousel | the neighbours' size, thumbnails and theme icons' cells alike, 0.6 to 1 of the selected one's | 0.7 |
| `carousel.opacity_unselected` | carousel | the neighbours' pictures' opacity, 0 (not drawn) to 1 (as the selected one) | 0.5 |
| `carousel.gap` | carousel | pixels between a thumbnail and the next console, 0 to 100 | 40 |
| `carousel.offset_y` | carousel | pixels to move the pictures, names and counts down, or up when negative, -60 to 60 | 0 |
| `carousel.animation` | carousel | `"none"`: a new selection shows at once | `"slide"`: it slides into place |
| `carousel.easing` | carousel | `"smooth"`: ease in and out during a slide, instead of the faster-starting default | default ease-out |
| `carousel.duration_ms` | carousel | how long a slide takes, 80 to 500 ms | 180 |
| `carousel.repeat_ms` | carousel | least ms between moves with Right and Left, 0 to 400; while slides are on, a move also waits for the slide | 0: one move per slide, or with slides off no limit |
| `carousel.vsync` | carousel | `false`: draw each frame without waiting for the screen's refresh. On the device only; the wait stops by itself where the screen refuses it or it takes over 50 ms | `true`: wait for the refresh before each frame is copied |
| `carousel.wrap` | carousel | `false`: nothing left of the first console or right of the last, and Right, Left, R2 and L2 stop there | `true`: the row goes round, the last consoles left of the first, and the reverse |
| `grid.navigation` | grid, the Apps grid too | `"stock"`: Right and Left page at a row's ends, and Up and Down go round the page's column, below | `"linear"` |
| `grid.wrap` | grid, the Apps grid too | `false`: Right and Left stop at the first and last console, and with stock navigation Up and Down at the column's ends | `true` |
| `list.row_icon` | list | before each name: `"folder"` the theme's folder icon, `"console"` the console's small picture from the theme's `consoles/small` or `<thumbs>/small` folder, `"none"` nothing | `"folder"`, or `"none"` with `folder_icon` set to `false` |
| `list.folder_icon` | list | `false` hides the folder icon; the older way of `"row_icon": "none"`, which `row_icon` overrides | shown |
| `list.thumbs` | list | `false`: no console covers in the list, though the carousel still shows its pictures | shown with `thumbs` |

Any other value is taken as missing; numbers outside their range are kept to it.
`thumbs` is written as paths in `config.json` are, from `/mnt/SDCARD/` or from the SD card's root, and holds one PNG per console named by its folder in `Emu` in lowercase: `sfc.png` for `Emu/SFC`, `fc.png` for `Emu/FC`. A console without one shows `_default.png` from the same folder, or, without that either, its theme icon, which the list also shows as its cover then.
A theme can put its own pictures before these, in a `consoles` folder ([THEMES.md](THEMES.md#optional-assets)).
`menu` orders and hides the console page's context menu as [`game-menu.json`](#game-list-context-menus) does game lists': `refresh_all` is Refresh all roms, `refresh` Refresh roms (never for the Search console), and `[]` means no menu.

The carousel shows the selected console in the middle and two neighbours either side, the next ones cut by the screen's edges, in the grid's order, and by default round the ends, each console once however few there are.
A console with a thumbnail shows it on a plain, faint background in the colour of the selected names, or in the `selection` colour, with its name beneath and, once the console has a ROM list cache, its number of games beneath that, such as `(4562)`, not in bold.
Thumbnails are at most 560 by 260 pixels, or 560 by 300 with the name or the count hidden: a larger one is scaled down to fit, keeping its proportions, and a smaller one is never enlarged. With nothing beneath, the picture is centred.
The room for the name and the count comes from the theme's grid font (Expert's in Expert): where the tallest picture and its lines would not fit between the header and the footer, the row moves up or the picture gets smaller, so the lines never overlap the picture or the footer.
A console without one is drawn as a cell of the grid: the theme's tile (`skin/bg-game-item-f.png` for the selected console and `-n.png` for the others in Games, `skin/bg-ra-list-item.png` for the selected one in Expert), its icon and name placed as the grid places them, and the number of games beneath. Its name and the count use the grid's colours.
`"selection": false` drops the tiles and the plain background alike.
The neighbours show at `scale_unselected` of their size, thumbnails and theme icons' cells alike, a cell's tile and icon together, and their pictures at `opacity_unselected`, on the same middle line as the selected one.
With `scale` below 1 the selected picture is that part of the size it would have, so smaller pictures stay smaller; the name and the number of games keep their size, and a theme icon's name goes beneath its smaller cell, as a thumbnail's does.
Names and numbers of games are never scaled: only the selected console shows them, at full size.
The pictures are read and scaled in the background, nearest first, and up to 16 consoles' are kept while MainUI runs, also through the main menu and the grid: moving never waits for a picture.
On the device the carousel first shows once the selected console and its two nearest neighbours are ready, and it is drawn at most 25 times a second. A menu or message opened before then shows at once, over the carousel without its pictures.
With `"animation": "slide"`, moving slides the row from where it was into its new place over `duration_ms`, slowing at the end (or easing both in and out with `"easing": "smooth"`); the console moved to takes the selected size and opacity halfway. A press during a slide carries on from where the row is, and round the ends a console comes in from the side the row moves from.
The name and number of games stay centred beneath the selected console while the pictures slide, and change to the new selection halfway through the slide, as it takes the selected size, or at once without a slide.
The count is read from the cache only when a console is selected. The counter at the bottom right gives the console's position instead of the page.
Right and Left move to the next and previous console, wrapping round at the ends as in the grid, or stopping there with `"wrap": false`.
Right and Left move once per slide while slides are on, or every `repeat_ms` when that is longer, and every `repeat_ms` with slides off. The first press moves at once; a press made during a slide waits for it to end instead of being lost, and a held button's repeats leave nothing to catch up on once it is released.
R2 and L2 move three consoles, wrapping round too or stopping at the ends, and R and L as far as a grid page, both jumping there without a slide. Up and Down do nothing.

The list shows the consoles as a game list does its games, with the theme's rows, row count (`.romListRows`), selection and font, and the theme's folder icon for each console. Names are shown without leading and trailing spaces, keeping the place those spaces sort them to.
A selected name too long for its row scrolls as titles do in game lists (`.romListTitleScroll`). With `thumbs`, the selected console's thumbnail shows where a game's cover does, read and kept as covers are, unless `list.thumbs` is `false`.
Up and Down move to the next and previous console, wrapping round at the ends; Left and Right, R2 and L2 move a page. R and L jump to the next and previous first letter, and L2 with Up held and R2 with Down held to the first and last console, as in game lists.
The counter at the bottom right gives the selected console's number of games, such as `(762)`, as for a folder, once the console has a ROM list cache, and nothing without one. Like a folder's, it is on the hints' line and always ends at the right margin, or starts at x 20 with the alternative footer.
With `"row_icon": "console"`, each console shows its own small picture before its name, in place of the folder icon, from the first of these that opens, as the carousel orders its pictures: the theme's `consoles/small/<name>.png`, `<thumbs>/small/<name>.png`, the theme's `consoles/small/_default.png`, `<thumbs>/small/_default.png`; else the folder icon.
`<name>` is the console's folder in lower case (`sfc.png` for `Emu/SFC`), and `<thumbs>` the `thumbs` folder: without one, only the theme's are read. Nothing else is read for a row: not the large pictures or the console's icon.
A picture is drawn as it is, never scaled, like the folder icon: centred in a slot as wide as the theme's folder icon (48 px without one) and in its row, the part past either cut off. Every row keeps that slot, so the names line up with folder rows and each other. The pictures are made at the right size from masters, not by MainUI: see [THEMES.md](THEMES.md).
They are read in the background, the selected console's first, then the rows outward from it, then those below and above the page in turn, round the ends as Up and Down wrap (on the last page, the first consoles); until a row's is in, it shows the folder icon. Pictures read in the background are shown together: the page is drawn again once all its visible ones are in, or 150 ms after they were asked for, whichever comes first, even if a read is still under way then.
Up to 64 are kept, by console, so renaming or reordering one keeps its picture. Entering the console list, as after B from a game list, MainUI keeps the previous screen until the visible pictures are read, for at most 150 ms, as the carousel does on entry, so the list never shows folder icons first; not while scrolling it, or with a menu or message open over it.

Onion's own entries in a list, whose names start with `~` (`~Filter`, `~Refresh roms`, `~Import games`), are not counted as games, here or in the carousel and the list.

In both, A opens the console, B goes back, and every other button acts as in the grid.
A file that is not a JSON object shows the grid, which the log notes once. The file is read when MainUI starts and never written.

#### Console thumbnails

A transparent PNG of 500 by 720 pixels suits both views:

| View | Shown at |
| --- | --- |
| List (250 by 360 cover area) | 250 by 360 |
| Carousel, name and count shown | 181 by 260 |
| Carousel, name or count hidden | 208 by 300 |
| Carousel neighbour, at the default 0.7 | 127 by 182 |

Pictures are only ever scaled down, keeping their proportions, never cropped. Both views scale by picking pixels, so fine lines and small text can look rough.
Transparent padding counts as part of the picture, so keep it to a few percent: unused space makes the console look smaller.
A layout that works: the console's name or logo in the top fifth, the console large below it, a little room at the bottom. Wide consoles come out shorter than handhelds; a steeper angle, or a controller beneath, evens out the row.

## Lists

This applies to ROM lists, Favorites, Recents, Apps and Search results.

| Button | Moves to |
| --- | --- |
| Down / Up | The next / previous row. From the last row it wraps to the first, and from the first to the last. |
| R / L | The next / previous first letter in game lists: the next row whose name starts with another letter, or back to the start of the letters before, wrapping round at the ends. The rows need not be in name order: in an unsorted list such as Favorites it skips each run of rows starting with the same letter. |
| R2 / L2 | One page (a screen of rows) down / up, stopping at the first and last row. With Up held, L2 goes to the first row, and with Down held, R2 to the last, in game lists. |
| Right | Opens the details of the selected game in game lists. |
| Left | Opens the selected game's [Saved Games](#saved-games) in game lists, when it has any and `left_shortcut` in `game-menu.json` is `true`; else, as before, starts its title scrolling again. A title already scrolling is started again by the first Left, and the next Left on that game opens them. |
| Y | Launches the selected game as A does, in ROM lists, Favorites, Recents and Search results, as stock does. With Onion's default keymap (`mainui_button_y` set to `glo` in `.tmp_update/config/keymap.json`), Onion then opens Game List Options for that game instead of starting it. Keymon sets the flag for that (`/tmp/launch_alt`) on Y, but not while its cached state does not say MainUI is running (after boot, or just after a game), so MainUI sets it too. With no Y shortcut (Tweaks shows "A button"), Y launches as A does. With `fav` as the Y shortcut, Y adds the game to Favorites, or removes it when it is one, instead of launching it. With an app or tool as the Y shortcut, keymon runs it; should keymon miss the press, Y does nothing. If `keymap.json` exists but cannot be read, Y does nothing either, without a message; the log says why (`[launch] Y ignored`). Y on a folder or `..` does nothing. Game List Options removes the first line of `recentlist.json`, taken to be this launch, so Y puts the game's line first and leaves the other lines as they are: backing out leaves Recents unchanged. That line is written before the launch: if it cannot be, nothing is launched (A still is). When a Y launch fails, keymon's Y flag is cleared, and every other launch clears it too: keymon sets it on any Y press, also one MainUI ignores (on a folder, say), and only B or X clear it, so A starts the game instead of opening Game List Options. Y acts when it is released, as stock does: with an app or tool set as the Y shortcut in Tweaks, keymon runs it as Y goes down, and MainUI, killed by then, neither launches the game nor puts it in Recents. In Apps, with `fav` as the Y shortcut, Y adds the selected app to Favorites, or removes it when it is one. Elsewhere (main menu, console grids, Apps with another shortcut, Settings) Y does nothing; stock opens the selection there as A does. That is left out for now: with Onion's default Y shortcut, keymon arms Game List Options on any Y press, so what Y opened there could start with it. |
| X | Acts as B, as stock does. With a MainUI shortcut as the X shortcut (`mainui_button_x` in `keymap.json`), X on a game in ROM lists, Favorites, Recents and Search results does that instead, when X is released: `fav` adds the game to Favorites or removes it, as Y can, and `glo` opens Game List Options for it, as Y does by default. Keymon sets its Game List Options flag only for Y, and clears it as X goes down, so MainUI sets it after the release. In Game Info, `fav` on X or Y adds or removes the game shown, and Game Info closes when that removes it from the Favorites list it was opened from. With `fav` as the X shortcut, X in Apps adds the selected app to Favorites or removes it, as Y can. With `fav` or `glo` as the X shortcut, X does nothing anywhere else (folders, `..`, console grids, menus, dialogs, Apps for `glo`, and Game Info for `glo`), as Y with a shortcut does only that. With no X shortcut, or an app or tool (keymon's), X is B. On the on-screen keyboard X types a space and Y erases, whatever their shortcuts. |
| Select | Opens the context menu when Select is released, as stock does with Onion's keymon, and closes it. Not when another button went down while Select was held: Select with L2 or R2 is keymon's brightness, and Select, Start and L1 or R1 its CPU clock. While Select or Start is held, MainUI ignores the other buttons, which are keymon's, so a combo neither pages nor jumps in a list. Keymon still sends a Menu press after the CPU clock combo, and on the Mini Plus and Flip after Select with L2 or R2; unlike stock, that does not open the menu here. |
| Start | Reloads the console grid or ROM list when released, as stock acts on release. Not after a combo: Start with L2 or R2 is keymon's volume boost. |
| Menu | Opens the context menu, as Select does, when Menu is released. With Onion's default "Context menu" long press (Tweaks > Button shortcuts), keymon sends MainUI only that release, as for stock. A second release, such as the physical one after keymon's, does not close the menu; B or Select does. Keymon also sends an L1 press after its release, after each repeat of Menu while it is held and after the physical release. Every L1 within 3 s of a Menu event, with no other key between, is ignored with its repeats, so holding Menu does not move the selection in a list. |

Either button can be turned off with `false` or `"disable"` (exactly) as its shortcut in `keymap.json`, such as `"mainui_button_x": false`: its presses, holds and releases then do nothing anywhere in MainUI, including Game Info, the gallery, Apps, Settings and dialogs, and a press held as the button is turned off does nothing on release.
On the on-screen keyboard it still works, X typing a space and Y erasing. The other button keeps its own shortcut. MainUI cannot stop keymon acting on the press: keymon must take these values as no shortcut too.

The main menu's context menu shows Search, Tweaks and Themes only while their app (`App/Search`, `App/Tweaks`, `App/ThemeSwitcher`) is installed, also when `.tmp_update/config/main-menu.json` lists them, as Settings shows Tweaks and Themes. Installed again, they come back without changing that file.

Apps are ordered as consoles are: by name, with the same case rule as the other lists, and an app's own `"order"` in its `config.json` puts it first, as described under Console order in [CATALOG_CACHE.md](CATALOG_CACHE.md#differences-from-stock). Stock lists them in the order the SD card lists their folders; the `.appsort` file that sorted them by name before 1.2.1 is no longer read.
Consoles and ROMs are sorted by name too (see [CATALOG_CACHE.md](CATALOG_CACHE.md#differences-from-stock)).

The window scrolls only as far as needed to keep the selected row on screen. A row that is already visible never moves the window.

The counter at the bottom right gives the selected game's position, such as `3/120`. On a folder in a ROM list it gives the folder's number of games, such as `(42)` or `(0)`, as for a Favorites folder: the games in it and in every folder within it, at any depth, so a folder holding only folders shows their games; not Onion's entries starting with `~`, such as `~Filter`.
Each folder's count is read once from the cache while it is open, the last 16 kept, so moving back and forth reads it again only once the cache has changed.
A game listed twice counts twice.
The count is read once per folder selected, from the console's ROM list cache as it is; nothing shows for `..`, a list read from the folders, Search's results, a game collection (`"externalcache": 1`), or when the cache cannot be read then.

### Flat ROM lists

`"flatlist": 1` in a console's `config.json` (for example `Emu/SFC/config.json`) lists all its games as one list, by name, whatever folder each is in, and no folder. MSU-1 games can stay in their own folders with their `.pcm` and `.msu` files and still sit among the other games. Without it, or with any other value, the console shows its folders as always.
MainUI reads it with the console's other settings, as it starts and whenever it reads the consoles again, such as for a cache rebuild.

```json
"flatlist": 1
```

It applies in Games and Expert, not to Search, game collections or apps. The list is the console's ROM list cache read another way: every game it holds, with the names and pictures a `miyoogamelist.xml` gives, two games of one name in two folders both listed.
Games launch with their own paths, from their own folders; Favorites, Recents, Game Info, videos, saves, returning from a game and Delete are as in folders, and deleting a game leaves its folder and the files beside it. B goes back to the consoles.
Returning to a game left in a folder before the console was made flat finds it in the flat list, and a game left in a flat list opens the console's list when it shows folders again.
When the cache cannot be read and the console's folder is scanned instead, it is shown with its folders for that visit; the next visit lists it flat again.

A selected title too long for its row scrolls when `.tmp_update/config/.romListTitleScroll` holds a delay and a speed, such as `700,120` (700 ms, then 120 px/s). It rolls round, its start following its end after a gap.
A third value, `700,120,bounce`, makes it bounce instead: after the delay it travels until its end shows, rests there, travels back, rests again, and repeats.
Each way speeds up smoothly from rest and slows into the end, over about a quarter of a second, and runs at the set speed in between. The rest lasts as long as scrolling 84 px takes at that speed, at least 400 ms and at most 2 s: 720 ms at 120 px/s.
With a cover shown, its end stops at the cover's edge. A title starting with Hebrew or Arabic starts at its right end and moves the other way. `rolling`, nothing or any other third value rolls, as before.
The same file makes the selected app's description in Apps scroll when it is too long for its row, with the same delay, speed and bounce; app names and other rows stay still. Left starts it again from its start, as Left does for a game's title. Despite its name, the file covers both.
While the context menu, Info, Game Info, a message or a confirmation is open, a title, description or app name stops where it is, or in its delay, and goes on from there when you come back, with what was left of the delay.

### Video previews

With a file named `.romListVideoPreview` in `.tmp_update/config`, a game that stays selected in a ROM list, Favorites, Recents or Search results plays its video in place of its cover: the gallery's video in `media/videos` ([below](#game-infos-media-gallery)), silently and repeating, fitted to the cover's 250x360 area.
The file holds the delay in milliseconds and the mode, separated by a comma or spaces: `1500`, `800,cover` or `800,fullscreen`. Without a delay it is 1000 ms, so an empty file is `1000,cover`; delays are kept within 0 to 30000, and to at least 100 for `fullscreen`. Without the file nothing plays, as before.
Scrolling past games plays nothing: a video starts only once its game has been selected for the whole delay, and it stops, showing the cover again, as soon as the selection moves or anything opens over the list (Game Info, a menu, a message or Search). It stops while the device sleeps and starts again on waking.
A game without a video, or a video that cannot be played, keeps its cover, without a message. A game with a video but no cover shows the video where the cover would be, and titles stop at its edge as at a cover's.

`fullscreen` (in any case; any other mode is `cover`) plays the video over the whole screen instead, header and footer too, fitted to it on black, also silently and repeating. The list stays until the video's first frame is ready, and comes back if the video cannot play.
B, and X where it acts as B, closes the video and stays in the list; held down, it does nothing more until released. Any other button closes it and does what it does in the list: Up and Down select another game, whose video plays after the delay, A launches the game, Right opens Game Info and Select or Menu the context menu, after which the video stays closed.
A video closed this way does not play again until another game has been selected, also after sleep.

### Preview style

A file named `preview.json` in `.tmp_update/config` sets how covers and inline video previews look in lists: ROM lists, Favorites, Recents, Search results and consoles shown as a list with their cover on. It is yours, whatever the theme; MainUI reads it once at start and never writes it.

```json
{ "style": "rounded", "radius": 8, "padding": 6, "color": "#000000", "opacity": 25 }
```

| Key | Meaning | Values | Default |
|---|---|---|---|
| `style` | `"classic"` as always, or `"rounded"` | `classic`, `rounded` | `classic` |
| `radius` | the cover's corners, rounded | 0 to 24 px | 8 |
| `padding` | how far the underlay reaches past the picture | 0 to 16 px | 6 |
| `color` | the underlay's color | `#RRGGBB` | `#000000` |
| `opacity` | the underlay's opacity | 0 to 100 % | 25 |
| `width` | the preview pane's width, from the right edge | 160 to 480 px, whole | as always |
| `selectedontop` | the selected row drawn over the preview | `true`, `false` | `false` |
| `clipselection` | the selection bar ending at the preview | `true`, `false` | `false` |
| `valign` | where the cover or video sits, up or down | `top`, `center`, `bottom` | `center` |
| `enabled` | covers and video previews in lists at all | `true`, `false` | `true` |

With `"rounded"`, a semi-transparent rounded rectangle of that color lies behind the picture, `padding` px larger each side, its corners `radius + padding`.
The picture's own corners are rounded by `radius`, at most half its shorter side. The cover keeps its place, size and transparency; the underlay shows only through transparent parts, and stays within the preview area, never over the list, header or footer.
Both follow the cover's visible part: the smallest rectangle around its pixels that are not fully transparent. A cover with clear margins, such as a ScreenScraper mix, gets its corners and underlay around what it shows, not around the margins; holes inside that rectangle still show the underlay. A cover with nothing visible gets neither.
It is a rectangle, not the artwork's outline, so a panel with corners of its own keeps them, and the padding can still leave a border around it.
`radius` 0 keeps square corners and `opacity` 0 draws no underlay; both 0 is classic. A missing, invalid or out-of-range value keeps its default, and a missing or malformed file is classic.
A video preview gets the underlay but keeps square corners, so that its frames still draw as fast as without the style. Nothing changes for full-screen video, Game Info, the console grid and carousel, or the small console pictures.

### Lists without previews

`"enabled": false` in `preview.json` turns the lists' covers and inline video previews off: no cover, no inline video and no preview background, beside the rows or behind the footer. MainUI does not look for or read the pictures either.
A full-screen video preview, set in `.romListVideoPreview`, needs no pane and still plays after its delay; once closed, the list is as before, without a cover.

```json
{ "enabled": false }
```

The lists look as they would if no game had a cover: titles have the whole width, and a Favorite's mark sits at the right edge, with or without `.romListDynamicFavPos`.
The other keys in `preview.json` and `.romListVideoPreview` stay as they are and apply again once `enabled` is `true` or gone.
Game Info, its media gallery, Saved Games, Apps, and the console grid and carousel keep their pictures. In consoles shown as a list, the consoles have no cover, as with `"list": {"thumbs": false}` in `console-view.json`.

### Preview width

`width` in `preview.json` gives the preview pane a fixed width, in the screen's 640x480 pixels, from the right edge, between the header and the footer: 320 is half the screen. Any whole number from 160 to 480 works, with either `style`.

```json
{ "width": 320 }
```

A cover is scaled down to fit the pane's width and 360 px, never up and never cropped, keeping its proportions, and centred in the pane; a 640x480 cover is 320x240 at 320, a 200x200 one stays 200x200. An inline video is fitted to the pane the same way, as a full-screen one is to the screen.
While a cover or video shows, the list's icons and titles stop at the pane and scroll within what is left. The selection bar keeps the whole row, as without a width, beneath the preview, so it shows wherever the cover or video does not.
`"clipselection": true` ends the selection bar at the pane instead, while a cover or video shows, with or without `width`; without it, the pane starts where the theme's preview background does. Without `width` and with a theme's preview background wider than 480 px, which puts the cover over the list, the bar is as without `clipselection`.
It changes only the bar: icons, titles and marks keep their places. A row drawn over the preview with `selectedontop` keeps its whole bar, and without a cover or video the bar is as always.
A Favorite's mark sits 20 px left of the pane. A game without a cover has the whole width, as always, and its mark stock's place, 20 px left of where a 250 px cover would start, or the right edge with `.romListDynamicFavPos`.
Without `width`, or with an invalid one, the pane is as always: it starts where the theme's preview background does, and covers fit 250x360. That is not the same as `"width": 250`. Game Info, full-screen video, the console grid and carousel, Saved Games and Apps are not affected.
Game Info still shows covers at up to 250x360. When the list's cover was made for a wider pane, or smaller to save memory, Game Info reads the picture again when it opens or changes game, and keeps it while that game stays selected; a very large picture can make that a moment slower on the device.
The theme's `skin/preview-bg.png` is drawn at its own size against the right edge, as always, cut to the pane: narrower, the theme's background shows beside it; wider, its left part is cut off. One 420 px tall runs on beneath the footer, cut the same way. A theme's narrow decorative panel can therefore end inside a wider pane.

### Vertical alignment

`valign` in `preview.json` places a list's cover or inline video at the `top` or `bottom` of the preview's band, y 60 to 419, instead of in its middle. `center`, or any other value, is as always.

```json
{ "valign": "top" }
```

The picture keeps its size and its place across; only it moves, with its rounded corners and underlay. The theme's preview background, the rows and the footer stay where they are.
With `"rounded"` and an underlay that shows, the picture keeps up to `padding` px from that edge, so the underlay is not cut off there; a picture too tall for that gets what room there is, and a full-height one stays at the top.
It works with or without `width`, and with `selectedontop` and `clipselection`. Game Info, Saved Games, full-screen video, the console grid and carousel, and Apps are not affected.

### Selected row over the preview

`"selectedontop": true` in `preview.json` draws the selected row of a game list over its cover or video, across the whole screen, so a long title has the room it would have without a cover. Any other value, or none, keeps the rows beside the preview.

```json
{ "selectedontop": true }
```

It applies to ROM lists, Favorites, Recents, Search results and collections, with covers and inline videos, with either `style` and with or without `width`. The other rows stay beneath the preview, as always.
The whole row is drawn over it: the theme's selection bar at its own size and transparency, the icon, the title and a Favorite's mark, laid out as for a game without a cover. A title that fits the screen does not scroll; a longer one scrolls across the whole row, as set in Settings.
Nothing changes while no cover or video shows, and for the list of consoles, Apps, Game Info, Saved Games, the console grid and carousel, and full-screen video. A selection bar narrower than the screen, or see-through, leaves the preview showing beside or through it.

## Game-list context menus

`.tmp_update/config/game-menu.json` can reorder and hide the rows of the context menus in ROM lists, Favorites, Recents and Search results. It cannot add actions. This file, with every ID each section knows, gives the default menus:

```json
{
  "roms": ["launch", "favorite", "delete", "search", "refresh"],
  "favorites": ["move", "create_folder", "sort", "remove_favorite", "rename_folder", "delete_folder"],
  "recents": ["launch", "remove_recent", "clear_recents"],
  "search_results": ["launch", "favorite"],
  "details": ["game_info", "gallery", "saved_games", "maps", "walkthrough", "manual"],
  "gallery": { "right_shortcut": true, "upscale_images": true, "direct_from_list": false },
  "saved_games": { "resume_mode": "backup", "left_shortcut": false, "show_auto": false, "upscale_preview": true, "correct_aspect_ratio": true, "layout": "framed", "disabled_rom_dirs": ["ARCADE"] }
}
```

A menu shows the rows listed for its section, in that order, that the selection offers, as without the file: a folder in a ROM list offers only Search and Refresh roms, and a Favorites folder offers no Sort or Remove Favorite.
The Search console, and any console listing an [external database](CATALOG_CACHE.md#external-game-databases), offers only Launch and Favorite on a game and nothing on a folder: their games belong to other consoles and their lists to another program, so they cannot be deleted, searched in place or refreshed there.
`favorite` is Add to favorites or Remove Favorite, and `move` is Move here while a Favorite is being moved. A row left out is hidden; an empty list means that section has no menu, and Select or Menu does nothing there.

A missing section keeps its default menu. Unknown and repeated IDs are skipped. A missing file gives the default menus, and so does a file that is not a JSON object, which the log notes once (`[menu] ... game-menu.json is not a JSON object`).
`details` orders and hides the rows of Game Info's [media menu](#media-menu-maps-and-manuals) the same way. Game Info always stays in it, first unless the list places it, and leaving out `saved_games` turns [Saved Games](#saved-games) off, Left in game lists too.
`gallery`'s `right_shortcut`, `false`, turns off Right's gallery in Game Info; Select still opens it from the media menu. Anything else keeps it on.
`direct_from_list`, `true`, makes Right in a game list open the [gallery](#game-infos-media-gallery) at once, instead of Game Info; anything else keeps Game Info first. It needs `right_shortcut` on.
`upscale_images`, `false`, shows an image smaller than the screen at its own size, centred; larger ones are still made to fit. Anything else enlarges them to the screen, keeping their shape. Videos, maps and Saved Games are not affected.
`saved_games`'s `resume_mode` is `backup`, `overwrite` or `swap`; anything else is `backup`. Its `left_shortcut`, `true`, turns on Left's Saved Games in game lists, which are otherwise only in the media menu; `upscale_preview`, `false`, keeps a save's picture at its own size when it fits the screen, instead of enlarging it; `show_auto`, `true`, shows the game's Auto save among them.
A save's picture shows in its console's screen shape, enlarged or not, unless `correct_aspect_ratio` is `false`: 4:3 for FC, NES, FDS, SFC, SNES, MD, GEN, GENESIS, SMS, MS, PCE, PCECD, TG16, PS, PS1 and PSX, 10:9 for GB, GBC and GG, and 3:2 for GBA, by the name of the ROM folder in any case.
RedOnion's NEOGEO, NEOCD, SEGACD, THIRTYTWOX, SEGASGONE, SATURN, ATARI, FIFTYTWOHUNDRED, SEVENTYEIGHTHUNDRED, EIGHTHUNDRED, ATARIST, COLECO, INTELLIVISION, MSX, AMIGA, AMIGACD, DOS, ZXS, COMMODORE, CPC, PANASONIC, SGFX, SATELLAVIEW, FAIRCHILD and ODYSSEY are 4:3 too; arcade folders and handhelds with other screens keep their pictures' shape.
With `false`, and for other folders, a picture keeps its own shape; anything else keeps the default. Only the picture shown changes, not its file nor RetroArch's settings.
An arcade game's picture shows as RetroArch saved it, never turned: a vertical game's is saved in the same landscape size as a horizontal game's, so the two cannot be told apart, and a vertical game's picture can show on its side or squeezed.
`disabled_rom_dirs` lists ROM folders, by name in any case, whose games have no Saved Games: Left is as before for them, the media menu does not offer them, and their save states are not even looked for; the files themselves stay as they are.
Without it the list is `["ARCADE"]` (see [Cores and save states](#cores-and-save-states)); a list given replaces it, such as `["ARCADE", "SCUMMVM"]`, and `[]` keeps Saved Games everywhere. Entries that are not folder names are skipped.
`layout`, `"overlay"`, shows Saved Games' pictures over the whole screen with their labels on boxes the picture shows through; anything else is `"framed"`, the default, which fits them between the theme's title bar and a footer of their own.
The file is read when MainUI starts and never written. Confirmations still ask as before. The main menu's context menu (`main-menu.json`) and Apps are not affected; the console page's menu is set with `menu` in [`console-view.json`](#carousel-and-list).

## Apps grid

With `"apps": "grid"` in [`console-view.json`](#carousel-and-list), Apps shows its apps as a grid of eight a page, four across and two down, instead of the list, which stays the default. The other keys of that file are for consoles and do not apply to Apps, except `grid.navigation` and `grid.wrap`.
It is laid out as the Games grid: 155x170 cells from the same place, each with the theme's Games grid tile, `skin/bg-game-item-n.png` or `skin/bg-game-item-f.png` for the selected app, placed as the Games grid places it.
In it is the app's `icon`, or its `iconsel` when selected, centred 25 px above the cell's middle, 15 px higher than a console's picture, as app icons are smaller; one so tall that this would take it above the cell goes up only as far as the cell's top.
Each app's name is under its icon, in the grid font, size and colors, as console names are (`grid.grid1x4` at 0 hides them too).
An app's `"labelshort"` in its `config.json`, such as `"labelshort": "Music"` beside `"label": "Music Player Deluxe"`, is the name the grid shows; without one, or with an empty or blank one, its `label`. The grid sorts apps by the names it shows, after those with an `"order"`, as the list sorts them by `label`. The list, Info, Favorites and Recents keep the `label`.
Icons are not scaled: one larger than its cell is cut to it. Names keep 10 px from the cell's sides, inside tiles narrower than the cell. A name too long for that shows its start, cut at its right end; the selected app's scrolls instead, as a long title does in a list, with `.romListTitleScroll` ([Lists](#lists)).
An app whose `iconsel` is missing or cannot be read shows its `icon`; one without a readable `icon` shows its tile and name, and is selected and launched as any other. A Favorite shows the theme's Favorite mark at its cell's top right.
The D-pad, L1 and R1, and L2 and R2 move as in the Games grid; A launches the selected app and B goes back to the main menu. Select and Menu open the app's context menu, with [Info](#descriptions-in-apps) for its description, and X and Y keep their shortcuts, as in the list. The footer counts pages, such as `1/4`.
A return from an app, or a start after MainUI was stopped, selects the app launched and shows its page, also when Apps changed between the list and the grid meanwhile.

## Descriptions in Apps

An app's description, below its name, is in the theme's `grid.color`, as stock draws it, except on the selected row: there it is in `list.color`, as the app's name is, so it stays readable on the theme's highlight, whatever its color. A long one scrolls there ([Lists](#lists)).

Info, in an app's context menu after Launch and Add to favorites, shows its description over Apps, in the list and the [grid](#apps-grid) alike, titled with the app's name. It is offered only when the description has something besides spaces, tabs and line breaks; line breaks in it (`\n` in `config.json`) start new lines.
The text wraps to the popup, a page of it at a time: Up and Down scroll a line, Left, Right, L2 and R2 a page, and a long text's popup keeps its size to the last page.
It is a modern dialog with `dialog.style` set to `modern`, its text in the size a short message's has, else the theme's `skin/pop-bg.png` as messages use, or their plain panel. A, B or Select closes it, back on the same app and page; other keys do nothing, and nothing is launched.

## Favorites in Apps

An app that is a Favorite shows the theme's Favorite mark, `skin/ic-favorite-mark.png` at its own size, at the right of its row in Apps, centred in the row. With that image in the theme, every row's name and description stop short of it, so adding or removing a Favorite moves nothing; a theme without it shows no mark, and Apps is as before.
In the [Apps grid](#apps-grid) it is at the top right of the app's cell.
Apps are added and removed with the context menu, as before, or with `fav` as the X or Y shortcut ([Lists](#lists)). Onion's FavFix must keep app Favorites: an older FavFix removed them again after the change to `favourite.json`.

## Game Info's description

L2 and R2 move Game Info's description a page at a time, as before. With a file named `.gameInfoAutoScroll` in `.tmp_update/config`, the description also scrolls down on its own, pixel by pixel, once a game's Game Info has shown for a delay, and stops at its last full page.
The file holds the delay in milliseconds and the speed in pixels per second, separated by a comma or spaces: `1500,30`. Empty, it is `2000,20`. Delays are kept within 0 to 30000 and speeds within 5 to 150. A delay that is not a number keeps both defaults, and a speed that is not one keeps its own.
Before the scrolling starts, L2 or R2 moves a page at once and the scrolling no longer starts. Once it moves, the first L2 or R2 press only stops it where it is, also when held; the next presses move a page from there as before.
A message, the context menu and sleep pause it, and it goes on after them. Opening the gallery or the media menu stops it and puts the description back at the top, where it starts again after the delay on return. Up and Down show another game, whose description starts again after the delay.
Only the description scrolls. Without the file Game Info is as before.

Game Info's genre, rating and description follow the ROM list's font size (`.romListFontSize` in `.tmp_update/config`): 3/4 of it, at least 15, as the theme's list size gives without it, so 28 gives 21 and 60 gives 45.
A file named `.gameInfoFontSize` in the same folder, holding one whole number from 15 to 36, such as `20`, gives them that size instead, as it is, whatever the ROM list's size or the theme. Anything else in the file, such as a comma, a sign or another number, or a file over 63 bytes, and it is ignored. MainUI reads it when it starts and never writes it.
With either, their lines are as far apart as the font is tall, and while a game has a description, a long title and the genre and rating stop where a line of it still shows.
Without either, Game Info is as before, and TXT walkthroughs keep their own size either way.

## Game Info's media gallery

Right in Game Info opens a fullscreen gallery of the game's media, when it has any, and only the gallery: without gallery items Right does nothing there, and Select opens the [media menu](#media-menu-maps-and-manuals) for its other media.
With `right_shortcut` `false` under `gallery` in [`game-menu.json`](#game-list-context-menus), Right does nothing there, and the media menu still offers the gallery.
With `direct_from_list` `true` there, Right in a game list, Favorites, Recents or Search results opens the gallery at once; a game without gallery items opens Game Info, as before. B, or Left on the first item, goes back to the list, and the held Right that opened it moves nothing until it is pressed again. Select's Game Info shows Game Info, and B there goes back to the list.
In the gallery, Right shows the next item, and on the last one does nothing, and Left the previous one; Left on the first item goes back to Game Info, as B does from any item, when Right opened the gallery. Opened from the media menu, it stops at both ends, and B goes back.
A video starts once it has been shown for 100 ms, so moving past it with Right or Left starts nothing. On a video, A pauses it (a pause sign shows at the bottom left) and plays it on, and L and R jump about 5 seconds back and forward; paused, it stays paused there.
A jump lands on a keyframe, a picture the video can start from, and shows it at once: forward the first one at least 5 seconds on, back the last one at least 5 seconds back, so it can go further than 5 seconds; past the last one the video starts again.
Videos with a keyframe every second or two, such as `ffmpeg -g 30` makes at 30 frames per second, jump closest to 5 seconds. While the device sleeps a video stands still, and on waking it goes on from there. Select opens the media menu over the gallery. Other buttons do nothing in the gallery, and the X and Y shortcuts do not act there.

The media is in a `media` folder in the console's ROM folder, beside `Imgs`, under the ROM file's name without its extension (not the game's title). Every folder is optional. In this order:

```text
Roms/GB/
├── Game.gb
├── Imgs/
│   └── Game.png              the list's and Game Info's cover, as before; not in the gallery
└── media/
    ├── box2dfront/Game.png   front cover
    ├── box2dback/Game.png    back cover
    ├── box3d/Game.png        3D box
    ├── screenshot/
    │   ├── Game.png
    │   ├── Game-1.png
    │   └── Game-2.png        and on, up to 20 screenshots
    ├── videos/Game.mp4       video
    ├── maps/
    │   ├── Game.png          maps, below; not in the gallery
    │   └── Game-1.png
    └── manuals/
        ├── Game.txt          walkthrough
        └── Game.pdf          manual
```

The folders are named as [Skraper](https://www.skraper.net/) names them by default, so the media it downloads can be copied to the SD card as it comes, its `media` folder beside the ROMs.
Numbered screenshots stop at the first missing number from `-2` on: a missing `-1` does not end them, so screenshots numbered from `-2` show too.
On the SD card's FAT the folder names match in any case; elsewhere they must be lowercase, as above. A game in a subfolder uses the same `media` folder, at the console's ROM folder. The console is found as for Game Info, so the gallery works from ROM lists, Favorites, Recents and Search results, also for consoles that share a ROM folder.
Only these files are looked for, when the gallery opens. The `videos` folder is read only when `Game.mp4` is not there: a video can also be `.mkv`, `.avi`, `.mov`, `.webm` or `.m4v`, its extension in any case, and with more than one the first in that order plays. The `maps` folder is read for the game's maps, their names in any case.
A `media` folder, in any case and at any depth, is never listed as a ROM folder, nor anything in it, as for `Imgs` (see [CATALOG_CACHE.md](CATALOG_CACHE.md#differences-from-stock)).

Images are scaled to fit the screen, keeping their shape, on black. A counter such as `2/5` shows at the bottom right when there is more than one item.
Videos play as soon as they are shown, and repeat. They use the FFmpeg libraries Onion already has for its video player, in `.tmp_update/lib/parasyte`, loaded from there only while a video plays, so MainUI starts without them.
Without them, or for a file they cannot play, the gallery says so instead.
A video's sound plays in place of the theme's music, which goes on when the video is left, at the device's volume rather than the menu music's. It plays without gaps, and the picture follows it, within about 50 ms.
Sound and pictures are read ahead of each other, so files that store their sound in blocks some way from its pictures (as MP4Box does) play smoothly too.
A video without sound, or whose sound cannot be decoded, plays silently; so do videos when the theme's music cannot play (no SDL_mixer). H.264 MP4 files of about 320x240 at 15 to 30 frames per second suit the Miyoo Mini; videos over 1280x720 are not played.

### Media menu, maps and manuals

Select in Game Info, for a game with any media, opens a menu in the theme's context-menu style over Game Info: Gallery, Saved Games, Game Maps, Walkthrough (TXT) and Manual (PDF), each only when the game has it, in the order `details` in [`game-menu.json`](#game-list-context-menus) gives.
Up and Down move round it, A opens the row, and B or Select closes it. For a game without media, or when `details` leaves the menu no row for the game, Select does nothing there.
Select in the gallery, Saved Games, a map or the walkthrough opens the same menu over it, with Game Info as its first row and without the one shown; B or Select goes back to it as it was, a video paused by the menu playing on from where it stopped.
B in the gallery, Saved Games, a map or the walkthrough goes back to Game Info, and B there back to the list, as before. No titles or button hints show in the gallery, the maps or the walkthrough. The gallery's counter and pause sign and a map's counter sit on black boxes the picture shows through; the walkthrough's line number, over text, on a solid one.

Maps are PNG pictures in `media/maps`, named after the ROM file: `Game.png`, then `Game-1.png`, `Game-2.png` and on, in number order, up to 32. JPEG and BMP maps and the older `Game_map1.png` names are not shown.
A map shows fitted to the screen, with which one it is, such as `2/3`, at the bottom right. L and R show the previous and next map, round the ends.
R2 shows the map at its own size, up to 2000 pixels a side, where the D-pad moves round it, and L2 fits it again; A switches between the two.

The walkthrough is `media/manuals/Game.txt`, UTF-8 (other bytes show as `?`), of which the first 2 MiB are read. It shows in the theme's Game Info font, wrapped at words, with the number of its top line at the bottom left: Up and Down move a line, L and R 15 lines, L2 and R2 75.
A searches it: the keyboard opens with the last search, and its OK looks for that text from the page shown, A to Z in any case, going round from the start. The line found goes to the top, every match on the page marked; Start finds the next one. When there is none, `Not found` shows for 2 seconds in place of the line number.
The manual is `media/manuals/Game.pdf`, opened in Onion's PDF reader, Green (`.tmp_update/bin/green/green`, with its libraries in `.tmp_update/lib/parasyte`), which MainUI does not install. While Green shows it MainUI hands over the screen and sound, and takes them back after; Menu in RedOnion Green closes it (B there rotates the page). Without Green the menu says so.
A gallery video is not kept while Green runs, so it starts again from its beginning.
As for the gallery, the folder and file names match in any case on the SD card's FAT, and must be as above elsewhere.

### Saved Games

A RetroArch game's save states show as Saved Games: Saved Games in Game Info's media menu opens them over Game Info. With `left_shortcut` on in [`game-menu.json`](#game-list-context-menus), Left on the game in a ROM list, Favorites, Recents or Search results opens them too, and B there goes back to the list.
They are the states RetroArch keeps in `Saves/CurrentProfile/states/<core>/`, `Game.state` (slot 0) and `Game.state1` and on, named after the ROM file, with their pictures, `Game.state1.png` and so on.
The core is the one the game launches with: its own, chosen in Game List Options, else, on RedOnion, the one chosen there for all the system's games (`.tmp_update/config/system_cores`), each only when its `.so` is in `RetroArch/.retroarch/cores`, else its console's in `launch.sh`; the folder is named as the core's `.info` names it.
A game whose launcher names no RetroArch core, or without any state shown, Auto included with `show_auto`, has no Saved Games, and Left is as before for it; so has a game in a folder `disabled_rom_dirs` lists.

They show from left to right by slot number: the Previous session, below, first, then the ten highest slots, the lowest of them first, then, with `show_auto`, Auto save, the game's `Game.state.auto`, when there is one. They open on the rightmost.
Each shows as its picture in its console's shape, or its own with `correct_aspect_ratio` `false` (only made to fit when `upscale_preview` is `false`), or a grey box saying "No thumbnail" when it has none, under the theme's title bar with Saved Games in it.
By default, `"framed"`, the picture is fitted within 628x348, 6 px in from the 640x360 between the title bar and a footer, on the theme's background.
It has corners of 10 px on black at 45% 6 px larger each side, as rounded ROM list previews have; neither the theme nor `preview.json` changes that, and the No thumbnail box has none.
The footer has the theme's footer bar, with its slot, such as `#5`, or its name at the left and which one it is, such as `5/5`, at the right, in the footer's font and colour, without button hints.
With `"layout": "overlay"` the picture is scaled to the full screen, and the labels are at the bottom left and right on boxes the picture shows through. The highest slot is not always the latest save, as slots can be saved over; save times are not used.
Left goes to lower slots and Right to higher ones; Left stops at the first, and the held Left that opened them does nothing more. Opened by Left in a list, Right on the last goes back to the list as B does, a held Right stopping at the last; opened from the media menu, Right stops at the last, and B goes back to Game Info.
A on Auto save starts the game from it, changing no file. A on a slot resumes it: it goes into the game's Auto state, and the game starts, loading Auto, as GameSwitcher resumes a state (Onion's `/tmp/force_auto_load_state`).
`resume_mode` in [`game-menu.json`](#game-list-context-menus) says what becomes of Auto:

| Mode | Auto before | The state chosen | If the game cannot launch |
| --- | --- | --- | --- |
| `backup` (default) | kept in one backup per game, `Game.state.auto.mainui-backup`, replaced by the next load | unchanged | Auto is put back from the backup |
| `overwrite` | replaced | unchanged | Auto keeps the state, as there is nothing to put back |
| `swap` | moved into the chosen slot (only copied there without an Auto) | holds Auto's | they are exchanged back |

With `backup`, the backup shows first as Previous session: A on it exchanges it with Auto, so neither is lost, and again exchanges them back; without an Auto, it is copied into Auto and stays. Only `swap` ever writes a numbered state; RetroArch's slot numbering is left as it is. Pictures go with their states; a state without one leaves Auto without one.
Each file is written in full beside the one it replaces, as `.mainui-new`, then put in its place, so it is always whole, old or new.
If the card refuses that, what was not put in place stays as `.mainui-new`, perhaps the only copy of the Auto before, and a message says so. Such a file is never overwritten: a resume that would write over it is refused, naming it, until it is copied back by hand or deleted. A on Auto save changes no file, and a resume writing other files leaves it alone.

#### Cores and save states

Saved Games lists the states RetroArch has saved for the game's core, and A resumes one as GameSwitcher does: the state becomes Auto, and the core loads it as the game starts. Whether that works is up to the core, not MainUI.
Some cores save states but refuse to load one before their first frame: MAME 2003-Plus, RedOnion's default arcade core, is one, so its Auto save can exist and still not load at startup, the game then starting from the beginning, and what it supports differs from game to game; this is why `disabled_rom_dirs` lists ARCADE by default.
MAME 2003 is game-dependent too, while MAME 2000, FinalBurn Neo (with some limits) and DOSBox Pure support states.
Some cores have none at all, so Saved Games show none for them: blueMSX, the original DOSBox core (DOSBox-SVN), ScummVM (its games' own saves still work) and fake-08 for PICO-8.
With the default `backup` mode the Auto before a resume stays as Previous session, so a state a core would not load loses nothing: choose Previous session to go back.
This follows the libretro documentation; the cores RedOnion installs, and the one chosen for a game, decide what actually happens.

## When a list changes

Edits change the list under the window: Create, Rename, Sort, Delete, Move and Paste in Favorites, removing a Favorite or Recent, and deleting a ROM. After an edit:

- **The window stays where it is** if the selected row still fits on it. Moving a Favorite a few rows within the screen does not scroll the list.
- **Otherwise it scrolls just far enough** to show the selected row, as moving the cursor there would.
- **No gap is left at the bottom.** When a removal shortens a long list, the rows above move into view rather than leaving an empty row under the last one.
- **A short list keeps its top row.** In a folder, the `..` row stays in view, also after pasting or creating the first entry there.

Paste puts the moved Favorite where the cursor is: in place of the selected row, or at the end of the open folder on "..". A game pasted on a folder goes into that folder instead, after its games, and the cursor stays on the folder.
A game pasted on the folder it was moved out of, where it would change nothing, moves up into the open folder instead, after its games: Back from a folder selects it, so Move, Back, Paste takes a game out of its folder, also when that folder is all the open folder holds. A folder pasted on a folder takes that folder's place; to put it inside, open the folder and paste there.

Folders remember where you were. Back returns to the row and window you entered the folder from, also after editing inside it, at any depth. The remembered place of a folder you have visited survives edits elsewhere, and is dropped only when that folder is removed.

This also holds when the folders were reordered outside MainUI while a game ran: Back selects the folder you came from at its new row.

## Settings order

Settings lists its rows in Open MainUI's order, not stock's: Shutdown, Brightness, Wi-Fi, Menu sound, Sleep timer, Display, Tweaks, Themes, Change language and About device. A `"settings"` list in `.tmp_update/config/main-menu.json` keeps its own order; in the object form, the rows it names come first, in its order, and the others follow in this one.

## Wi-Fi in Settings

On the Mini+ and Mini Flip, Settings' Wi-Fi row shows a value between arrows, as Brightness does: the address once connected, `Connected` without one, `Disconnected`, `OFF`, or `unknown` when nothing says. While Wi-Fi turns on or off it shows `ON...` or `OFF...`, then `ON` until the connection's status is read.
Left turns Wi-Fi off and Right turns it on, there and on the Wi-Fi page's first row; A opens the Wi-Fi page from Settings, and switches Wi-Fi on the page. Each press asks once, also when held. A press that asks for the state already being set, or already set, does nothing; after a change failed, the same press tries again.
The change is saved in `system.json` first and then made in the background, so moving on, leaving Settings or the page, does not stop it. Pressed again meanwhile, the last press wins: the change being made finishes, then the latest one is made.
A change that cannot be saved, cannot start, or fails says so in Settings or on the Wi-Fi page; elsewhere the log has it, and Settings shows the status as it is when opened again. An address too wide for the value's room takes the arrows' room as well, and they are not drawn on that row.

## Confirmations and messages

Delete ROM, Clear Recents, Shutdown and Delete folder in Favorites ask before they act. Deleting a Favorites folder removes all it holds: the folders inside it and their Favorites, which leave the Favorites list (`favourite.json`); the games themselves stay on the SD card.
Holding A after it opened the question never answers it: release A and press it again. Likewise, A that confirms or dismisses a message acts once; holding it does nothing more until it is released. Leaving MainUI's focus or going to sleep cancels an open question.

A message shown over game details takes the keys first: A or Back dismisses it, and the details stay open behind it.
A message, and Info in Apps, show one way out: A's picture with OK in a modern dialog, or `A: OK` in a classic one, B's with [`.swapab`](#a-and-b-swapped). B closes them too. OK is stock's (ID 46) in the language set, as is Connect (ID 133) in the Wi-Fi page's `Connect...` while it connects.
