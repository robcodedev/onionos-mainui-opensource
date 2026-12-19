# Notes for theme authors

Open MainUI works with themes that provide only the normal stock assets. This page lists the optional settings and assets it adds, and a few places where the behaviour is worth knowing when designing a theme. Most of it matches the [patched MainUI](https://github.com/robcodedev/onionos-mainui-patcher) theme-author guide, so a theme made for one works on the other.

The active theme's `config.json` is read. If the active theme has no `config.json`, the stock theme's configuration is used as a whole; fields are not merged.
Onion's theme overrides from Tweaks (Appearance > Theme overrides), saved in `Saves/CurrentProfile/theme/config.json`, are then applied over it field by field, as Onion does: each field in an object of the overrides (for example `batteryPercentage.size` or `hideLabels.hints`) replaces the theme's, and the object's other fields stay as the theme set them.
A missing override file changes nothing; one that cannot be read or is not a JSON object is logged and ignored. Files in Onion's profile override folder (`Saves/CurrentProfile/theme/skin/`) take precedence over the theme's own `skin/` files.

## Upgrading a stock theme

A stock theme works unchanged: everything below is optional, and each step stands alone. The sections further down give the details.

1. **`config.json`:** add any of these to the theme's `config.json`. A profile's theme overrides can set them too.
   - `gamelist.bold`, `gamelist.iconleftmargin` and `gamelist.searchcolor` ([Optional settings](#optional-settings)).
   - `hideLabels.icons` and `hideLabels.hints` ([Optional settings](#optional-settings)).
   - `list.valuecolor` and `list.arrows` for Settings' values ([Settings values and arrows](#settings-values-and-arrows)).
   - `list.settingsicons` set to `"compact"` for smaller Settings icons ([Compact Settings icons](#compact-settings-icons)).
   - `title.align` set to `"left"`, with its pictures ([Left-aligned page headers](#left-aligned-page-headers)).
   - `dialog` with `"style": "modern"` and its colors ([Modern dialogs](#modern-dialogs)).

   ```json
   {
     "gamelist": { "iconleftmargin": 12, "searchcolor": "#9E2C45" },
     "list": { "valuecolor": "#A3A3A8", "arrows": "selected", "settingsicons": "compact" },
     "title": { "align": "left" },
     "dialog": { "style": "modern" }
   }
   ```
2. **New pictures in `skin/`** ([Optional assets](#optional-assets)): `bg-list-s_N.png` for a row count, a `preview-bg.png` 420 px tall to run on under the footer, `bg-list-popup-s.png` for context menus, `icon-theme.png`, `fixit.png` and `icon-sleep-48.png` for Settings, a wide `icon-game.png` spacer, and `header/` with `header-badge.png` for left-aligned headers.
3. **Console artwork** ([Optional assets](#optional-assets)):
   - `consoles/<name>.png` and `consoles/_default.png`: the carousel's and the list cover's pictures. MainUI fits them itself, so one size serves every setting.
   - `consoles/small-src/<name>.png` and `consoles/small-src/_default.png`: masters for the console list's small row pictures, which are drawn unscaled and so are generated for the row count. Never ship `consoles/small/`.
4. **Not the theme's:** `console-view.json` (Games and Expert as grid, carousel or list, `carousel.scale`, `row_icon`), the row count and the alternative footer are the user's choices, in Onion's configuration. A theme cannot set them; design for all of them.
5. **Check before release:**
   - The selected row's text is readable on the selection bar: `list.selectedcolor`, or `list.color` without it ([List colours](#list-colours)).
   - `total.color` and `grid.color` are readable on `pop-bg.png`, the classic dialog.
   - Borders and icons at 6 rows and at 20 ([Safe margins and borders](#safe-margins-and-borders)).
   - The fonts have the characters of the languages offered ([Fonts and languages](#fonts-and-languages)).
   - Dialogs classic and modern, and the consoles as grid, carousel and list.

## Optional settings

A theme can set both game-list options in its top-level `config.json`:

```json
{
  "gamelist": {
    "bold": false,
    "iconleftmargin": 12,
    "searchcolor": "#9E2C45"
  }
}
```

Keys are lowercase, as in `list`. Themes made for earlier versions can keep `iconLeftMargin` and `searchColor`, which are still read; when a theme has both spellings, the lowercase one is used.

- **Game-list icon left margin:** `gamelist.iconleftmargin` places the folder and game icons, and with them the start of the title, at an absolute distance from the left edge. It applies at every row count, including the stock six rows.
  `0` is valid and lets artwork start at the list edge; values above 300 are treated as 300. A missing, negative or invalid value keeps the normal layout, which depends on the row count. One value controls both folder and game rows.
- **Search match colour:** `gamelist.searchcolor` (`#RRGGBB`) colours the part of a title that matches an in-list search. Missing or invalid, it is purple on a light `list.color` and yellow on a dark one, as before.
- **Game-list font weight:** `gamelist.bold` set to `false` draws ROM, Favorites, Recents and Search result rows in the normal (not bold) style. Missing, invalid or `true` keeps the stock bold style. Other text (Settings, Apps, titles, game details, the keyboard) is not affected.
- **Hidden labels:** `hideLabels.icons` and `hideLabels.hints` hide the main-menu icon labels and the footer hint text, as in Onion. The older `hideIconTitle` still hides both.
- **Font size 0:** as in stock, a size of 0 hides that text: `hint.size` the footer hints and page counter, `grid.grid1x4` the main-menu labels and the Games console labels, `grid.grid3x4` the Expert console labels, and `title.size` the screen title.
  Dialogs, messages and details that share these fonts stay readable at the default size. Only an explicit 0 counts: a missing `hint.size` follows `title.size` but stays visible.

## Optional assets

- **Selection background per row count:** with a row count `N` from 6 to 20, ROM, Favorites and Recents lists first try `skin/bg-list-s_N.png` from the active theme, then the ordinary `skin/bg-list-s.png`. Keep the stock asset width, horizontal alignment and transparency. The row height is `floor(360 / N)`.
- **Preview background under the footer:** `skin/preview-bg.png` is drawn from y 60, against the right edge, behind a list's cover or video preview, whenever one shows. One at least 420 px tall (250x420, say) also runs on beneath the footer, to the bottom of the screen: its rows 360 to 419 are drawn behind `tips-bar-bg.png`, the hints and the counter.
  Shorter ones keep the footer as it was, including 364 px ones that reach 4 px into it. A bar with transparent or rounded parts shows the panel through them; an opaque bar covers it. Under the classic context menu it is darkened with the rest of the footer. The cover's place and size do not change, and lists without a preview keep the plain footer.
  A user's preview width ([NAVIGATION.md](NAVIGATION.md#preview-width)) keeps it at its own size against the right edge, cut to the pane: in a wider pane the theme's background shows left of it.
  A user's `selectedontop` ([NAVIGATION.md](NAVIGATION.md#selected-row-over-the-preview)) draws the selected row, `bg-list-s.png` with it, over the preview. The bar is drawn as it is, so one narrower than the screen or see-through leaves the cover showing beside or through it.
- **Popup selection background:** context-menu rows use `skin/bg-list-popup-s.png` from the active theme if present, otherwise `skin/bg-list-s.png`. Make it as wide as `bg-pop-menu-1.png` to `bg-pop-menu-6.png`; a height of 60 px, matching a popup row, is the safest choice. This is the highlighted-row strip; the numbered `bg-pop-menu-N.png` files remain the popup backgrounds.
- **Context menu labels:** each starts 20 px from the popup's left edge. A label too wide to end at the popup's right edge is shortened to end in `...`, 5 px clear of that edge. An empty file `.tmp_update/config/.noContextMenuEllipsis` turns this off, and such a label is cut off at the edge, as before 1.0.10.
- **Numbered popup backgrounds:** `bg-pop-menu-1.png` to `bg-pop-menu-6.png` should share width, border placement, transparency and horizontal padding. Heights may differ. A missing larger one is built from the largest smaller one that exists, by repeating its 60 px rows, unless that image is already tall enough for every row (a full-screen background, for example), which is then drawn as it is.
- **Wide game-icon spacers:** a `skin/icon-game.png` at least 120 px wide and at least three times as wide as it is tall is treated as a deliberate spacer.
  Its full width is kept and only extra height is cropped; titles start after it, and Favorite markers move to the far right so they do not overlap it. Normal icons are unaffected. Theme resizing tools should use the same rule (`width >= 120 && width >= 3 * height`) and leave such assets unchanged.
- **Settings icons:** supply `skin/icon-theme.png` for the **Themes** row and `skin/fixit.png` for the **Tweaks** row in Settings. **Sleep timer** uses `skin/icon-sleep-48.png`; a theme without it shows its own `skin/icon-device-info-48.png`, About device's icon, there, and only a theme with neither uses the built-in theme's.
- **Console pictures:** a `consoles` folder at the theme's root gives the console carousel and the console list (`console-view.json`, see [NAVIGATION.md](NAVIGATION.md)) its own pictures, named as in the `thumbs` folder: `sfc.png` for `Emu/SFC`. Each picture is tried on its own, before the `thumbs` folder's, and `consoles/_default.png` before that folder's `_default.png`.
  A theme can therefore supply only a few. A missing or unreadable picture falls back on the next, and then on the console's theme icon. The grid does not use the folder. Without `thumbs`, the theme's pictures still show; `list.thumbs` set to `false` turns them off in the list too.
- **Small console pictures:** the console list's row pictures with `"row_icon": "console"` ([NAVIGATION.md](NAVIGATION.md)) are drawn as they are, never scaled, so they must match the row count. A theme ships their masters only: `consoles/small-src/<name>.png` and `consoles/small-src/_default.png`, square, 96 to 128 px, with transparency where wanted. **Never ship `consoles/small/`.**
  On RedOnion, `consoles/small/` is generated from those masters, and `miyoo/app/consoles/small/` from RedOnion's own, on a theme switch, a row count change, an install or update. They fit within the folder icon's width, the row height, and the selection bar's visible height (its rows at least half opaque) less 5 px; at 75 % of the slot when the bar cannot be read.
  MainUI reads, for each console, the first that opens: the theme's `consoles/small/<name>.png`, `<thumbs>/small/<name>.png`, the theme's `consoles/small/_default.png`, `<thumbs>/small/_default.png`; else the folder icon. Each is centred in a slot as wide as the folder icon and in its row; a larger one is cut off. Without a `thumbs` key, only the theme's are read.
  Elsewhere, a `consoles/small/` already there is used as it is, but nothing resizes it for another row count. The theme's `consoles/` pictures (above) are a different matter: MainUI fits those to the carousel and the list's cover itself.

## List colours

List rows use `list.color`. The selected row of a list drawn with the selection bar uses `list.selectedcolor` when it is a `#RRGGBB` color, so a light bar can have dark text:

```json
"list": { "color": "#FFFFFF", "selectedcolor": "#181818" }
```

That covers game lists (also a title while it scrolls), consoles shown as a list, Settings and its pages with the selected row's value, Apps as a list with the selected app's description, the context menu and Change language.
Unselected Settings values keep `list.valuecolor`, and the grids keep `grid.selectedcolor`. Titles, footers, Game Info and icons are not affected.
Without `list.selectedcolor`, or with anything but `#RRGGBB`, the selected row uses `list.color`, as before 1.2.1. A profile's theme overrides can set it, as any other key.
Choose a color readable on the theme's own selection bar: MainUI does not check the contrast. Stock MainUI reads `list.selectedcolor` only for the first row of its Wi-Fi screen.

## Compact Settings icons

`list.settingsicons` set to `"compact"` in the theme's `config.json`, or a profile's, lays Settings' rows out as RedOnion's Tweaks does, for icons smaller than stock's 48 px, or 48 px pictures with a smaller icon in the middle:

```json
{
  "list": { "settingsicons": "compact" }
}
```

The icons keep their files, such as `skin/icon-brightness-48.png` (the `48` in a name is not a size), and are centred on x 34, and in their 60 px rows, at their own size: none is scaled, cropped or recoloured. A 28x28 icon is drawn from x 20, and a 48x48 picture from x 10, its middle where a 28 px icon's is. The names start at x 65.
Every name starts at the same x: 7 px right of the widest icon of the rows Settings lists, when that is further right than x 65, as for icons wider than 50 px, so no name meets an icon, also when a larger one comes from the built-in theme. Rows without an icon line up with the others.
Missing, `"classic"` or any other value keeps the classic layout, names at x 80. Only Settings' own list changes; its pages, values, arrows, selection bar and rows do not.

## Settings values and arrows

Two optional `list` keys change how Settings shows its values: Brightness, Menu sound, Sleep timer and Wi-Fi in Settings, the four Display controls, the Wi-Fi switch and About device's details.

```json
{
  "list": {
    "valuecolor": "#A3A3A8",
    "arrows": "selected"
  }
}
```

- `list.valuecolor` (`#RRGGBB`) colors the values on unselected rows; the selected row's value and every label stay in `list.color`. Missing or invalid, values use `list.color`, as before. MainUI never picks a muted color itself, so choose one readable on the theme's background.
- `list.arrows` set to `"selected"` shows the left and right arrows only on the selected row. `"all"`, or a missing or other value, shows them on every adjustable row, as before. Values stay in place either way.

Tweaks' overrides in the profile (`Saves/CurrentProfile/theme/config.json`) can set both, as any other field.

## Left-aligned page headers

`title.align` set to `"left"` gives pages a header starting at the left: a small picture, the parent page and the page's title. `"center"`, or a missing or other value, keeps the centred title.

```json
{
  "title": {
    "align": "left"
  }
}
```

- **Where:** Settings, Display, Wi-Fi, About device, Change language, Apps, Favorites and its folders, Recents, Games and Expert's consoles (as a grid, carousel or list), their ROM lists and folders, Game Info, Saved Games, and the keyboard.
- **Parents:** Game Info has its list as parent, with the list's picture, and Saved Games has Game Info, or the list when Left opened it there. The main menu, Game Info's gallery, maps, walkthrough and manual, and popups keep their own headers.
- **Text:** the parent page in the title font at 70% of `title.size` (25 gives 18), then a chevron, then the page's title in the title font and color 22 px after the parent, all on one baseline, as RedOnion's apps draw it. The chevron is drawn, not a character, so every font gets it upright: 6x10 px, its tip 13 px after the parent, centred 35% of the parent font's ascent above the baseline.
  The parent and chevron are in `list.valuecolor` when the theme sets it, the same grey as unselected Settings values, otherwise in the title color; the hint font plays no part.
  Settings' pages have Settings as parent. A folder has its Favorites or console as parent and shows its own name, not the folders above it. Search results have Search's picture and their title, with no parent, as they can come from many consoles.
  The parent shows only when it fits whole beside the title; a title still too wide is shortened to end in `...`, 5 px clear of a point 8 px before the leftmost status icon (battery, percentage, Wi-Fi or hotspot), which stay where they are. Text is never shrunk. `title.size` 0 hides the title, parent and picture.
- **Pictures:** `skin/header/<page>.png`, exactly 20x20, for `settings`, `display`, `wifi`, `about`, `language`, `apps`, `favorites`, `recents`, `games`, `expert` and `search`, drawn at x 22, y 20 on `skin/header-badge.png`, exactly 32x32, at x 16, y 14. The text then starts at x 60.
  Use PNGs with transparency; the badge is a separate file so its color can change without the pictures. Without a page's picture there is no badge either, and the text starts at x 20; without the badge the picture is drawn alone. A file of another size is not used, and nothing is scaled.
  The profile's skin is tried first, then the theme's; the built-in theme's are never used.
- **Console pictures:** a ROM list and its folders show the console's own `skin/header/consoles/<name>.png`, exactly 32x32, at x 16, y 14, without the badge; the text then starts at x 60. The name is the console's folder in lower case, as in the theme's `consoles` folder: `sfc.png` for `Emu/SFC`.
  Expert's consoles, whose `RApp` folders can share a name with an `Emu` one (`DOS`, say), use `skin/header/consoles/expert/<name>.png`. Without one, or of another size, the list's header has no picture and its text starts at x 20. A picture is read once when its console's list opens.
- **Title bar:** `bg-title.png` is drawn as before. MainUI does not look at it: a title bar with a logo or picture where the left header draws should keep the centred title.
- **Rows:** Settings and Change language start their rows at y 62, as Settings' other pages always have, so `bg-list-s.png` sits in the same place on all of them. Centred, they start at y 60 as before.

## Background orientation

`skin/background.png` is stored upside down, as for stock MainUI and Onion's own apps: it is rotated 180 degrees when loaded. Check the result on the device or in a screenshot, not in an image viewer. The other images are used as stored.

## Fonts and languages

The theme's `font` entries are used in every language. Stock MainUI also reads `fontascii` keys; Open MainUI reads only `grid.fontascii`, for the Expert console labels (see below). No theme in the Onion theme repository sets any of them.

If a theme font cannot be opened, Open MainUI falls back to a built-in font chosen by language, as stock does:

- a language other than English (any language file whose name does not start with `en.lang`): `wqy-microhei.ttc`, then `Exo-2-Bold-Italic.ttf`;
- English: `Exo-2-Bold-Italic.ttf`.

These are looked up in `miyoo/app` and then, on the device, in `/customer/app` on internal flash.

Stock reloads its fonts immediately when the language is changed. Open MainUI chooses the fallback when the theme is loaded, so when a theme relies on a fallback font and the change switches between English and another language, it restarts itself: Onion starts MainUI again and it reopens Settings on the language row.
A change to or from Arabic (`ar.lang`) or Bengali (`bn.lang`) restarts MainUI in the same way with any theme, so Onion's `runtime.sh` can decide again, as it starts MainUI, whether to preload a library that shapes these scripts.
Without a runtime handoff folder (host development builds), the new fallback applies from the next start instead. Other changes with themes whose fonts all load are not affected.

A theme font must contain the characters of the languages its users choose; neither stock nor Open MainUI substitutes another font for missing characters. A Latin-only font shows boxes for Chinese, Japanese, Korean or Cyrillic labels.

Arabic and Bengali need two things that neither Onion nor Open MainUI includes:

- A font with their letters, as the theme's font or a fallback font. No font shipped with Onion has them.
- A library that shapes the text before SDL_ttf draws it, preloaded into MainUI (`LD_PRELOAD`), which Onion's `runtime.sh` would have to add.
  Shaping, as HarfBuzz does it, picks each Arabic letter's joined form and places Bengali's vowel signs and conjuncts; the SDL_ttf Onion uses draws each character on its own.
  Right-to-left text must also be put in display order, by the Unicode bidirectional algorithm (as in FriBidi).

Without both, these languages show boxes, or letters that are unjoined and in the wrong order.
Open MainUI's part is to restart on a change to or from them, so `runtime.sh` can choose the library, and to show right-to-left titles from their start.
A title whose first letter is Hebrew or Arabic and that does not fit its row shows its right end, where it begins, and scrolls right from there, to be read in its own direction. While a cover is shown it stops at the cover's pane, so its beginning is not hidden. Other titles are unchanged.

## Safe margins and borders

The 640x480 screen reserves a 360 px band for the game list, between the title and the footer:

```text
y =   0..59    title
y =  60..419   game list
y = 420..479   footer (hints and counter)
```

The areas above `y = 60` and from `y = 420` down are outside list rows, though the title and footer use them. Inside the list band there is no fixed top or bottom margin: the row height changes with the row count, and selection and icon artwork may fill the whole row.
Borders that must never touch a row should stay outside the 360 px band. Borders inside `bg-list-s_N.png` should fit within that row's own `floor(360 / N)` height.

Horizontally, do not rely on the stock 20 px inset. At high row counts the outer padding shrinks to 15 px, and `gamelist.iconleftmargin` can move icons and titles further left, down to zero. For a permanent left border of `B` pixels, set `iconleftmargin` to at least `B` plus the gap you want.
On the right, keep important border artwork conservative: dense rows can approach the 15 px inset, Favorite markers can use the far-right lane, and wide-spacer layouts use more width than stock. Test border-heavy themes at the smallest and largest row counts they support.

Main-menu labels may wrap to two centred lines within a 136 px width. Dialog action labels use the theme's hint style.
Hint text (footer hints, counter, dialog actions) uses `hint.font`; without it, the default font (Exo 2 Bold Italic, or the language font), as in stock, not `title.font`. It is drawn slanted with SDL_ttf's italic style, as in stock: an upright `hint.font` (a pixel font, say) leans, and a font that is italic already stays as it is.
With the user's `.swapab` ([NAVIGATION.md](NAVIGATION.md#a-and-b-swapped)), `skin/icon-B-54.png` is drawn where `icon-A-54.png` is otherwise, beside what confirms, and the other way round, in footers, keyboards and dialogs; the pictures themselves are not changed.

An empty file `.tmp_update/config/.mainuiFooterAltLayout` selects an alternative footer: the page counter, or a Favorites folder's game count, starts at x 20, and the hints end at x 620, B's before A's, each button beside its own action, OK and CANCEL too. Without it the footer is stock's. Hidden hints and hint text apply to both.
The main menu shows A's hint alone, as B does nothing there; stock also shows B's. Display, which applies each change at once, shows B's alone.
Settings, About device, the Wi-Fi page and Change language count their rows as lists do, such as `3/8` on the third of eight; stock shows no counter there.
Expert console labels use `grid.fontascii`, or without it the list font (`list.font`), at the `grid.grid3x4` size, in the font file's own style, as in stock; a blank `grid.font` that hides the Games labels does not hide them.
Main-menu and Games console labels are drawn bold in the default font; a `grid.font` the theme names keeps its own weight. This differs from stock on purpose: stock makes them bold in any font, which visibly thickens pixel fonts.

The Games grid uses `bg-game-item-n.png` and `bg-game-item-f.png` for every console; Expert draws only `bg-ra-list-item.png` (214x120), behind the selected console and 2 px right of and below its cell, as stock does; Expert icons and labels sit 1 px lower than the Games rule would put them, as in stock.
The [Apps grid](NAVIGATION.md#apps-grid) uses the same two tiles, placed the same way, with the apps' names in `grid.color` and `grid.selectedcolor`.

On the home screen `skin/miyoo-topbar.png` replaces the title, drawn at x 20 and centered on the 60 px header, without clipping, as in stock: a taller image also draws below the header, under the home icons.
The battery icon is `power-0%-icon.png` up to 4 %, `power-20%-icon.png` up to 14 %, `power-50%-icon.png` up to 44 %, `power-80%-icon.png` up to 69 % and `power-full-icon.png` above, as in stock MainUI (Onion's own screens change at 5, 30, 60 and 90 %), and `ic-power-charge-100%.png` while charging.
While charging, the Mini Plus and Mini Flip show the battery percentage beside it, as the theme places it; stock hides it. On the Mini, Onion does not know the level while charging, so only the icon shows, as in stock.
The battery and charging state are checked every second, as Onion's own screens do; on the Mini Plus and Mini Flip, where charging is read from the power chip every 2 seconds, the charging icon can take up to about 3 seconds to appear or go after the charger is plugged in or out.

The Wi-Fi icon (`icon-wifi-signal-02.png` to `-04.png`) is centered in stock's 48x48 status slot left of the battery, at x 504 and y 6; a wider or taller image spreads evenly around it.
When the battery or its percentage would overlap an icon up to 48 px wide, the icon moves left to 8 px from them; stock leaves the two overlapping, with the icon behind. Wider artwork, drawn to spread from the slot, stays where stock puts it.
While Onion's hotspot runs and Wi-Fi is not connected, `icon-hotspot-wifi.png` takes that slot, as in stock. The Wi-Fi icon shows also when the battery icon cannot be drawn (its level unknown, or no image).
`skin/headphone-icon.png` is not drawn: stock shows it only while `/dev/dsp1` exists, which appears to be an audio device rather than the headphone jack.
Onion's optional clock overlay (`libmainuihooks.so`, with the theme's `time` settings) should draw over the header as it does with stock MainUI: MainUI prints the start-up line it waits for. This is not yet confirmed on a device.

Confirmations, the Refresh roms panel and messages are drawn on `skin/pop-bg.png`, centred, as in stock. A confirmation has its title in the top 50 px, its question in the next 100 px and its buttons below.
The title is drawn in `total.color` and the text in `grid.color`, as stock's dialog does; messages use the same two colours, the hint as the text.
Both keys are mainly used elsewhere (the footer's page count, the console grid), so check them against `pop-bg.png`: a colour close to the art's leaves that text hard to read or invisible, in stock as here. TechDweeb's dialog title, in its `total.color`, is an example.
A message's title, text and hint are centred together in the image, at least 30 px from its top and 45 px from its bottom, with the text 50 px from its sides; a message whose text does not fit there, or a theme without the image, gets a plain dark panel instead.
Behind the context menu, messages and confirmations the screen above the footer is darkened with black at 0xAA alpha, as in stock. Where the footer bar is see-through, such as rounded corners or a bar apart from the edges, the background behind it is darkened too; the bar and its hints are not.

### Modern dialogs

`"dialog": {"style": "modern"}` draws confirmations, messages and the Loading panel as RedOnion's apps draw their dialogs, with no new pictures. Any other style, or no `dialog`, keeps the classic dialogs above, unchanged. The section is shared with RedOnion, whose apps use its colors and opacity whatever the style.

```json
"dialog": {
  "style": "modern",
  "background": "#2E2E31",
  "titlecolor": "#F4F4F5",
  "textcolor": "#C8C8CE",
  "buttoncolor": "#F4F4F5",
  "buttonbackground": "#2E2E31",
  "bordercolor": "#FFFFFF",
  "overlayopacity": 66
}
```

- **Colors:** every field is optional. A missing or invalid color, other than `#RRGGBB`, is the default shown; `buttonbackground` defaults to the dialog's `background`, as set. Classic dialogs do not use them.
- **Overlay:** `overlayopacity`, a whole number from 0 (none) to 100 (black), darkens the whole screen, header and footer too, once under the dialog; otherwise 66. The context menu keeps its classic darkening.
- **Overrides:** a profile's theme overrides may change any of these fields, as for other sections.
- **Layout:** fixed, in the 640x480 screen: a panel 500 px wide with 16 px rounded corners and 24 px padding, centred. The title is in the title font, in capitals, on the left; the text in the title font below it (centred without a title), wrapped at spaces and inside a word longer than a line, up to five lines.
- **Fitting:** the title and text are drawn smaller where needed, down to 70% and 60% of their size; a title still too long ends in "...", and so does a button's word.
- **Buttons:** outlined 220x46 boxes with 10 px corners and a 2 px border, in the hint font, in capitals: B CANCEL on the left and A OK on the right. The A and B pictures, `skin/icon-A-54.png` and `skin/icon-B-54.png`, are scaled to fit 26 px high; without them a box shows its word alone. They show which key does what: nothing is selected, and A and B work as before.
- **Messages** are as narrow as their text allows, from 240 px, with one box, the A picture and OK in the language set (B's with the user's `.swapab`), though either button closes them. Text longer than five lines is shown in the list font, up to nine lines; longer still, it is shown in the classic message.
- **Loading** shows the translated Loading, with B CANCEL while the search or refresh can still be cancelled.

Test unusually large fonts, borders, icons and preview art on the device: assets are cropped, not rearranged, when they do not fit.

## On-screen keyboard

Every text input uses the same keyboard, drawn with the theme's keyboard pictures as in 1.1.1, unscaled and cut off where larger than their place, from the profile's skin, the theme's or the built-in theme's:

- **Keys:** `skin/bg-btn-01-n.png` and `skin/bg-btn-01-f.png` (selected) for the 52x52 keys, every 60 px from (24,126); `skin/bg-btn-02-n.png` and `skin/bg-btn-02-f.png` for the 112x52 SHIFT, ?#, SPACE and OK at y 362. The new < and > keys are 52x52.
- **Field:** `skin/input.png`, 592x52 at (24,64). Its text and cursor are black, as in stock, and selected text white on a black box, so the picture should be light.
- **Field color:** for a dark `input.png`, `"keyboard": {"color": "#RRGGBB"}` sets the text, the cursor and the selection's box; selected text is then black or white, whichever stands out more. Use it only with an `input.png`: without one the field is light grey.
- **Icons:** `icon-shift.png`, `icon-shift-active.png` (one-shot Shift and Caps Lock, which adds a bar under it), `icon-character.png`, `icon-abc.png`, `icon-space.png`, `icon-delete.png` (now on a 52x52 key, the last of the third row) and `icon-OK.png`. A key without its icon shows a word instead: SHIFT, ONCE, CAPS, ?#, ABC, SPACE, DEL or OK. < and > are always words.
- **Hints:** `icon-L2.png`, `icon-R2.png`, `icon-x.png`, `icon-y.png` and `icon-START.png`, on the right of a wide key as in 1.1.1 and above a narrow key's icon or word. Without its picture a hint is written, and < and > show L and R. A hint that does not fit beside its key's icon or word is left out; the icon never is.
- **Footer:** A's SELECT, B's CANCEL and, on the other side, Select All: `skin/icon-SELECT-54.png`, if the theme has one (32x32 like `icon-A-54.png` and `icon-B-54.png`, despite the name; it is not scaled), then "ALL", placed as A's and B's pictures and words are; without it the words "SELECT: ALL". In the hint font, or the description font where that does not fit; left out where neither fits.
- **Text:** characters in the list font, or the description font when the list font is taller than a key; words and written hints in the description font; all in `list.color`, and white in Search, as before.
- **Without pictures:** a key is drawn grey, lighter when selected, and the field light grey. The body behind the keys is black, as in stock.

With `title.align` `"left"`, the Wi-Fi inputs have Wi-Fi as parent and its picture, folder names Favorites and its picture, and Search its title and Search's picture.
