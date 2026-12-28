# ROM cache browsing and creation

MainUI reads existing ROM caches and creates missing ones. This document records the on-disk format and query behaviour, so other Onion tools reading the same databases stay compatible.

## Input contract and sources

`src/randomGamePicker/randomGamePicker.c` and `src/renameRom/renameRom.c` in the Onion source derive the filename and table from the ROM root basename: `<basename>_cache6.db` in that directory and `<basename>_roms` inside the database.
Root rows use `ppath='.'`; folders are type 1 and games type 0. A child query uses the folder row's unchanged `path` as its `ppath` value. `disp` is authoritative for the displayed name.

The reader selects `disp,path,imgpath,type`, filters by a bound `ppath`, and orders by type descending and `disp` with the configured BINARY/NOCASE collation. `id` breaks exact name ties deterministically; stock tie equivalence needs more fixtures.
Identifiers are double-quoted and escaped; values are bound, including folder keys containing apostrophes. No SQL is assembled from an unescaped filename or value.

ROM/art paths beginning `/mnt/SDCARD/` map to the chosen host SD root. Relative cached paths resolve from the system ROM root, including in nested folders. The original folder key is kept separately from the resolved host path. Empty image paths fall back to the configured image directory and ROM basename for thumbnails.
A folder's cover is `<image directory>/<folder name>.png` at any depth, with its whole name, dots included. Its row keeps stock's imgpath, the folder's own path, so caches stay as stock writes them and the cover is worked out when it is shown.
A folder and a ROM with the same name without its extension, such as `Zelda` and `Zelda.nes`, show the same `Zelda.png`, anywhere in the console: folders and ROMs in subfolders all use the one image directory, as two ROMs of the same name in different subfolders already share an image. Favorites folders show no cover.
A Favorite or Recent whose saved imgpath is not an absolute PNG path looks for its cover in its console's image folder.
Its console, as Game Info names it, is the one with its saved launcher, since consoles can share a ROM folder, or for an Expert console while Games is open, the one its launcher's `config.json` describes. Without a usable launcher it is the first console whose ROM folder holds the game, as before.
Covers are read once per run, by design: MainUI keeps the last 32 covers it decoded and the covers it found missing, and the console found for the last 6 saved games, for as long as it runs. Cover files and console configurations are not expected to change while MainUI runs, so a PNG added, replaced or removed meanwhile shows from the next start. This is not a bug.

## Ownership, paging and failures

`src/catalog/cache.c` owns the read-only SQLite connection and prepared row query for each open folder. Each connection has one owner. Workers transfer models to the UI only after joining; changed generations cannot be paged into an older model.
`src/catalog/catalog.c` owns decoded entries; `mainui_catalog_entry` returns a borrowed pointer whose lifetime ends on a window replacement or navigation. Callers use it immediately rather than storing UI pointers.

There are at most 64 decoded rows per open cached folder. A full replacement is decoded before the old window is freed. The total count drives the viewport, so libraries larger than the filesystem scanner's 10,000-row cap can be browsed.
SQL LIMIT/OFFSET queries have a VM-work budget and a short lock timeout. Decoded-row memory is bounded; deep OFFSET queries are not guaranteed constant-time. Entry/Search/rebuild worker I/O is implemented; matched device performance remains open.

A missing cache is built transactionally on first system entry. If opening an existing cache fails, confirmed SQLite corruption or a missing ROM table triggers one atomic replacement attempt at the system root, then a retry. Failed repair preserves scan fallback.
The same repair runs when the cache opens but its first page holds damaged content (a row the reader rejects, or SQLite corruption): it is rebuilt once and read again. Unsupported WAL, permission/locking, busy, I/O and memory errors never trigger replacement; they produce a diagnostic and a scan of the folder for that visit.
A later window that cannot be read while browsing is recovered in the background, each step once: the list is reloaded (it may have changed outside MainUI); only if the cache content itself is damaged (a row the reader rejects, or SQLite corruption) the console's cache is rebuilt, as Refresh roms does, while a busy, I/O or memory failure never replaces it; then the console is browsed by scanning its folder for this visit, including folders opened and lists reloaded during it; an explicit Refresh roms ends it.
The next time the console is entered, its cache is read again, so a passing failure does not turn the cache off. Each step keeps the selected row and window. Refresh roms and this repair act only on the console they were started for, identified by its configuration file: if it cannot be found again, they fail before changing any cache.
While a ROM deletion is unfinished (its journal cannot be recovered), the rebuild only tries to recover it and no scan bypasses it: the list is then left with a message pointing to Refresh roms, which as an explicit request may set the journal aside. Only if the scan fails too, the list is left with the message "This list cannot be read."; Back during recovery leaves the list.
A valid empty cache remains empty even when files exist on disk: its data is authoritative. A later window failure retains the old model and returns an error, which starts that recovery rather than showing an incomplete list.

No long read transaction is held. Generation checks reject changed cache windows; active-source polling and focus return schedule a reload, including same-count SQL edits. See [catalog contracts](RESPONSIVENESS_DURABILITY_DEVICES.md). This does not turn existing caches into automatic recursive ROM scanners: new files still need Refresh roms.

## Verification

`tools/test_cache.py` creates synthetic databases only in `build/cache-fixtures/`. It runs `tests/test_cache.c` against ten scenarios, checks input hashes and absence of extra database files, and renders five SDL scenarios.
Coverage includes 13,002 rows, nested/empty folders, BINARY/NOCASE sorting, quoted identifiers and parent keys, authoritative titles, artwork path remapping, malformed data and failed-window recovery. Existing filesystem catalog and ten browser SDL scenarios also pass.

No reference database or real ROM content was used. Full stock fixture equivalence, Parent rows are projected by the browser controller.

## WAL-mode boundary

WAL caches are rejected by inspecting the database header before opening them with SQLite, rather than relying on a `SQLITE_OMIT_WAL` build. This keeps the rejection behaviour consistent across host and device SQLite builds.
These caches fall back to filesystem browsing because read-only WAL connections may still need to create or update auxiliary shared-memory (`-shm`) files. See SQLite's official [read-only WAL documentation](https://www.sqlite.org/wal.html#read_only_databases).
The carousel's and list's game counts and Search's results read the caches the same way: WAL ones are not opened, and a count's query has the reader's budget of SQLite instructions, so a damaged cache cannot hold the screen. A WAL fixture verifies that no sidecar appears. Full WAL reading would require a separate no-write design; do not enable it silently in this development preview.

## Missing caches and explicit rebuild

Opening a system without its cache creates `<basename>_cache6.db` in its ROM root. The builder uses the reference eight-column schema, relative `path`/`ppath` keys, folder/game types, a transaction and a deferred browsing index. An exclusively reserved `.building` database is published only after successful commit/close.
Existing caches are preserved unless `--refresh-caches` is explicitly requested. The main-menu SELECT action Refresh all roms invokes the same builder. Confirmed corrupt caches also rebuild automatically on system entry; failed repair uses scan fallback.

Without XML, only names and directory metadata are scanned, and folders named `Imgs`, `Manuals` or `media` (in any case) or the console's image folder are never listed, and a folder is listed only when a file matching the console's `extlist` lies somewhere below it, so empty folders and game data folders (a ScummVM game's `AUDIO` or `DRIVERS`, a port's data) are left out; ROM contents are not read and `disp` strips the extension.
An empty or missing `extlist` matches every file with an extension, as in stock, except `miyoogamelist.xml`, `gamelist.xml`, ROM list caches (`*_cache*.db` and their build, journal and deletion files) and the copy of a ROM held while it is deleted.
As in stock, a file ending in `.bin` is left out when a `.cue` file of the same name is in the same folder (a folder or link named so does not count), but only when the `extlist` lists `.cue` files too (or is empty): stock also hides it when the `.cue` is not listed, which leaves no entry for the game.
With XML, `disp` comes from `<name>`. Shortname filesystem rebuilds now resolve Arcade labels from the Onion name file. Both pinyin fields store the same initials, which Search matches. Stock can fill `cpinyin` from a Chinese name instead; Onion's arcade name list has no Chinese names, so with Onion both fields would hold the same text.
`tools/test_cache_build.py` verifies nested paths, quoted system names, integrity, explicit refresh and failed publication.


## Differences from stock

How a ROM list built from the files differs from stock MainUI's, and what is the same.

- **Same as stock:** hidden files and folders (a name starting with `.`) are never listed. With an empty or missing `extlist`, only files with an extension are listed. A `.bin` is left out when the `.cue` of the same name is beside it and listed. A folder is listed only when a ROM lies somewhere below it.
  With `"hidebios": 1` in the console's `config.json`, a file whose name starts with `[BIOS]` (as spelled) is left out; a folder of that name is not.
  Neo Geo's BIOS, a file named `neogeo.zip` (in any case), is always left out of a list built from the folder, with or without `hidebios`, whatever the console; a folder of that name is not. A `miyoogamelist.xml` that lists the file itself still shows it: the gamelist decides what its list holds. A list built before 1.2.0 can still show it until Refresh roms.
- **Not skipped here:** stock always leaves out `gngeo_data.zip`, `COPYING`, `LICENSE`, and `.db`, `.sav`, `.svs`, `.gz` and `.gqs` files. Open MainUI does not skip them by name: the `extlist` alone decides, so they are listed only when it names their extension, or when it is empty.
- **Listed here, not in stock:** a `.bin` whose `.cue` is beside it but not in the `extlist` (`extlist` `bin`, say). Stock hides it anyway, leaving no entry for the game.
- **Skipped here, not in stock:** with an empty or missing `extlist`, `miyoogamelist.xml`, `gamelist.xml`, ROM list caches (`*_cache*.db` and their build, journal and deletion files) and the copy of a ROM held while it is deleted. Folders named `Imgs`, `Manuals` or `media`, in any case, and the console's image folder are never listed, whatever the `extlist`, nor anything in them.
  `media` holds Game Info's gallery ([NAVIGATION.md](NAVIGATION.md#game-infos-media-gallery)); a folder of ROMs named so, at any depth, is no longer listed, nor a game in one that `miyoogamelist.xml` lists. A list built before 1.1.0 can still show a `media` folder until Refresh roms.
- **Order:** folders first, then by name. Unpatched stock compares names case-sensitively (`Zebra` before `alpha`); Open MainUI ignores case unless `.romListCaseSensitiveSort` is set, as the patched MainUI allows. Neither sorts numbers naturally (`10` comes before `2`). The same holds for the Games and Expert console grids: stock shows Expert's `fMSX` before `fbneo`, Open MainUI `fbneo` first.
- **Console order:** `"order"` in a console's `config.json`, a whole number from 0, puts it before the consoles without one in Games or Expert, lowest first, in the grid, carousel and list alike. Equal orders, and the consoles without one, keep the order by name, so without any `order` the list is as before.
  Apps follow the same rules, with `"order"` in an app's `config.json`.
  A negative, fractional or non-number value, or one over 268435454, counts as none, and the console is still listed. Search and game collections are ordered like any console: for example `"order": 10` for Search and `"order": 20` for a collection put them first, and larger numbers anywhere else.
  A hidden console (`"hide": 1`) stays hidden; shown again, it takes its place. A MainUI started again opens on the console last selected, wherever it now is. ROM lists and their saved places are not affected.
- **Refresh all roms:** Open MainUI rebuilds the cache of each console in Games and Expert, removing its `<name>_cache6.db` and that database's `-wal`, `-shm` and `-journal` files, also for consoles whose ROMs are outside `Roms`.
  Stock removes every file whose name starts with `<folder>_cache` in each `Roms/*` folder, including old cache versions and folders no console uses. Those leftovers are never read, so lists look the same; they only take space.
- **Game details:** the whole genre and description are shown, the description scrolling as far as it goes. Stock cuts the genre at 255 bytes and the description at 64 lines. Both collapse line breaks and runs of spaces in the genre and description.

## XML import checkpoint

Missing-cache creation and explicit refresh now prefer `miyoogamelist.xml` in the ROM root. A present usable XML file is authoritative, including an empty `gameList`; unlisted filesystem games are not merged into it. When the file is absent, or present but unusable (see below), the existing filtered directory scan runs. `gamelist.xml` details remain independent.

The importer reads direct `game` children with nonempty `path` and `name`, checks that each ROM exists as a file, and imports `name` and `image`. Missing or empty images store an empty string, never the previous record's image.
Paths resolve from the ROM root, with `/mnt/SDCARD/` remapped to the host SD root in development builds. Navigable ancestor folder rows are deduplicated and use the existing relative path/parent keys.

The XML is read leniently, as stock reads it, since many gamelists are written without escaping (Onion's own `miyoogamelist_gen.sh` writes names as they are):

- UTF-8 (optional BOM), predefined and numeric entities, comments and CDATA are decoded. A bare `&`, an unknown entity or an invalid reference stays as written. A byte that does not start valid UTF-8 is read as Windows-1252, so a hand-edited list in that encoding shows its accents and quotes; control characters are dropped.
- Inside an imported field only an end tag of an open element is markup: `A < B` and `A <b>x</b>` are text. An end tag closes up to its open element, so a missing `</name>` is closed by `</game>`; a stray end tag is ignored. Attributes are skipped, and `<!DOCTYPE ...>` and other declarations are skipped without expanding anything, so XML cannot trigger file reads.
- A repeated field keeps its first value. Anything outside the `<gameList>` root is ignored, including a second root. A list cut off after a whole game keeps the games before the cut.
- A long title, genre, rating or description is cut at a character boundary once it reaches 4,092 UTF-8 bytes (room is kept for a four-byte character within the 4,095-byte field). A path or image that long is never cut, since its first part could name a different file: the game is skipped (with a log line), or keeps no image. A game whose path cannot be stored is skipped too.

A file is unusable when its content cannot be used: it is larger than 16 MiB, nests deeper than 32 element levels, exceeds one million game records, or has no `<gameList>` that was either closed or held a game (for example an empty file or `<gameList>` alone).
An unusable file is reported on the log (`miyoogamelist.xml is unusable (<reason>); listing the ROM files instead`), left unchanged, and the cache is built from the ROM files as if it were absent. A dry pass checks the whole file first, so one found unusable halfway leaves no rows behind. To use a fixed file, run Refresh roms.

A file that is present but cannot be opened or read (an I/O or permission error) is different: its content may be fine, so the build fails, the log says `could not be read (<reason>); the previous cache is kept`, and the previous cache stays as it was. A transient card error therefore never replaces a gamelist-based cache with one made from file names.

Existing navigation depth bounds also apply. The parser keeps one record and a bounded input buffer; folder deduplication uses a temporary SQLite table. SQL, allocation and cancellation errors abort the build; the existing transaction and exclusive `.building` publication keep the previous database unchanged. Source XML and ROM contents are not written.

Current compatibility boundaries requiring further reference acceptance:

- Only the ROM-root `miyoogamelist.xml` is selected; emulator `gamelist` overrides are not implemented. Encodings other than UTF-8 and Windows-1252 are not recognized.
- This is a lenient, bounded XML subset, not a general XML library: DTDs and external entities are never read.
- Missing paths/names, missing files, directories and paths outside the ROM root are skipped. Folder rows are derived from imported games; explicit empty XML folder records are not imported. Exact stock edge-case equivalence remains open.
- Each ROM uses a file-status check. The bounded root filename set optimization and matched device performance remain map is applied separately. Scanning runs on the worker thread and is cancellable.

Run `tests/integration/case_gamelist.py` after `make`. It verifies names, artwork strings, nested folder keys, entities, CDATA, Unicode, missing/empty images, invalid records, lenient reading of unescaped and Windows-1252 text, unusable lists falling back to the ROM files, unchanged XML, authoritative empty lists, scan fallback, and 10,050-row import plus SDL navigation.
Existing core, catalog, cache-build and 13,002-row cache-reader checks also pass.

The [screen contracts](SCREEN_CONTRACTS.md) establish name lookup precedence, parent-row/cache offset separation and independent detail-metadata formats.

## External game databases

A console whose `config.json` has `"externalcache": 1` (exactly the number 1; 0, any other value or a string is an ordinary console) lists a database another program writes, such as a collection of games from many consoles. Search's `App/Search/data` is one without the setting, as before.
`hide`, `label`, icons, sorting and pictures are as for any console; pictures are named after the Emu folder, lowercased, so `Emu/AllGames` uses `consoles/allgames.png` and `skin/header/consoles/allgames.png`.

The database is the ROM folder's `<folder>_cache6.db` with its `<folder>_roms` table, in Search's format, named after the configured `rompath` folder like any cache: `App/Games/Library` gives `Library_cache6.db` and `Library_roms`. Rows are games, `type` 0 and `ppath` `"."`, in the stock columns, sorted as any cache is; an index on `(ppath, type DESC, disp COLLATE NOCASE)` keeps deep pages quick.
Each game's `path` is `<launcher>launch.sh:<ROM>`, as in Search's results: the launcher is the game's own console's, `/mnt/SDCARD/Emu/GBA/launch.sh`, and the ROM either a full `/mnt/SDCARD/...` path, kept as spelled in Favorites and Recents, or a path relative to that console's `rompath`.
`imgpath` is a full `/mnt/SDCARD/...` path or empty; when empty, artwork is looked up in the game's own console's `imgpath`, as for Search. A relative `imgpath` would be read in the database's folder, not the game's console's.
A folder's row (`type` 1, `path` its name, the `ppath` of its games) shows `<imgpath>/small/<name>.png` in place of the theme's folder icon, when the console's `config.json` has an `imgpath` and that picture is there. It is centred in a slot as wide as the folder icon, so names line up with folders without one, and scaled down where it is larger than that slot or the row; it is never enlarged. Ordinary consoles look for no such picture.
A game runs with its own console's launcher, never the collection's: a row without `launch.sh:` is listed but does not start, and Search's actions (`search`, `clear`, `setstate:`) are actions only in Search. Each console's `config.json` is read once while among the last eight used, as an A-to-Z list alternates consoles from row to row.
The same ROM may be listed under two consoles; returning from a game, or to a saved session, selects the row with that ROM and the launcher it was started or left with.
Every row needs its launcher. A row with only a ROM path cannot be started, and if it duplicates another row's ROM, a return from that game may select it instead of the row that was launched.

MainUI only reads these databases. It never builds, repairs, rebuilds, removes or scans one, and never recovers a ROM deletion into it: Refresh all roms passes over them as done, a missing one shows "Game collection unavailable.", and one that cannot be read "Cannot read game collection. Refresh it externally." (Search keeps its own messages). Their files are never listed as ROMs.
Leaving and reopening a collection restores the row number and viewport saved in `romwinidx.json`, like any console's, under its configured `rompath`; a collection regenerated meanwhile may have another game at that row. Search's results keep none, as before.

## Rebuilding caches for other programs

`MainUI --rebuild-cache` rebuilds ROM list caches and exits, without a screen, for a program such as EmulationStation that shows the same consoles. It starts no SDL, theme, session or launch, and writes nothing but the caches.

```sh
MainUI --rebuild-cache --system Emu/FC
MainUI --rebuild-cache --system Emu/FC --system RApp/FBNEO
MainUI --rebuild-cache --all
```

A `--system` is a console's folder from the SD card's root, `Emu/<name>` or `RApp/<name>`, as installed, not its label or ROM folder; give one or more, or `--all`, not both. `--all` takes every console of Games and Expert with a ROM list.
Game collections (`"externalcache": 1`), Search's results, standalone Expert launchers and apps are never built; asking for one, an unknown console, or any other path, is an invalid request. The card is `/mnt/SDCARD` on the device, `--sd-root DIR` elsewhere (relative to where it runs, or absolute), and `.romListCaseSensitiveSort` is read as MainUI reads it.
Consoles whose ROM folders are the same share one cache, built once, with the console asked for, as its relative stored paths start from its folder; with `--all`, the first. The same folder is the same whatever its spelling, as `Roms/FC` and `Roms/fc` on FAT.
Every console is looked at for that, also those not asked for: when such consoles would build it differently (folder spelling, extensions, image folder, stored paths, `hidebios`, `shortname`), or the folder is a game collection's, hidden ones too, or Search's, the cache is not built and its line says why.
The consoles' `config.json` files in `Emu` and `RApp` are read for that once a run, before the first cache; if one cannot be read or is not a JSON object, no cache is built, since it may be a collection's, and each line names the file.
Each cache is built with MainUI's own writer, as Refresh roms builds it, a `miyoogamelist.xml` included, under the same lock, with the same private `.building` file, fsync and rename, so the old cache stays until the new one is complete. The new database is also checked (SQLite's quick check, every row there) before it replaces the old one.
Stricter than Refresh roms: a pending ROM deletion (`.delete.json`) is left for MainUI to finish, and SQLite's own files beside the cache (`-wal`, `-shm`, `-journal`) for their writer; both are a failure, nothing touched. A caller closes its own readers first. An empty ROM folder makes an empty cache; a missing one is a failure, the old cache kept. Caches are built one after another.
SIGINT or SIGTERM stops it: the cache being built is given up before it is published, and none is started after. Caches already published stay.

stdout has one JSON line a cache, written as it finishes, and nothing else; diagnostics go to stderr.

```jsonl
{"system":"Emu/FC","systems":["Emu/FC"],"destination":"Roms/FC/FC_cache6.db","status":"ok","rows":842}
{"system":"RApp/FBNEO","systems":["RApp/FBNEO"],"destination":"Roms/ARCADE/ARCADE_cache6.db","status":"busy","error":"Another catalog writer is active"}
```

`system` is the console it was built with: the one asked for, with `--all` the first sharing the cache, `systems` every console sharing it, so a caller knows which lists to read again, and `destination` the cache from the card's root. `status` is `ok`, with `rows`, every row written, folders too; `busy`, another writer holds its lock; `error`; or `cancelled`, also for a cache not started.
All but `ok` have an `error`. A cache published whose folder could not be flushed has a `warning`.

| Exit status | Meaning |
|---|---|
| 0 | Every cache rebuilt, or none to rebuild with `--all` |
| 1 | A failure or a cancellation, whatever else happened |
| 2 | Invalid arguments or console: nothing written, no line |
| 3 | Busy caches and no failure; the others rebuilt |

The lines, not the status, tell which caches were published.

## Flat ROM lists

A console with `"flatlist": 1` (exactly the number 1, as `externalcache`) reads its ordinary cache another way, for a [flat list](NAVIGATION.md#flat-rom-lists): every row of type 0, whatever its `ppath`, by `disp` with the card's collation and then `id`, 64 at a time, and no folder row.
The cache is built, refreshed, repaired and recovered as for any console, with the same rows; switching the setting changes nothing in it, and other programs and older versions read it as before.
A cache built for a console with the setting also gets an index on `(type DESC, disp COLLATE NOCASE)` (without `NOCASE` on a case-sensitive card), so deep pages need no sort of the whole console: on a host, 20,000 games over 400 folders read in windows in 0.2 s rather than 6.6 s. A cache built before the setting works without it, more slowly, until Refresh roms.
External databases and Search's are never read flat. When the cache cannot be read and the folder is scanned, the scan lists folders as always.

## Console-list refresh and detail lookup

Every real console ROM-list context menu ends with **Refresh roms** (language ID 27), including folder, parent, and empty-list selections. It rebuilds only that console's cache and restores the open folder against the rebuilt cache.
The shared console grid offers **Refresh all roms** followed by **Refresh roms** for the selected console. The synthetic ` Search ` console omits only the console-specific action; its grid popup retains **Refresh all roms**. Main-menu **Refresh all roms** keeps its existing scope.

Game details for `Roms/SNES/Sub/Game.sfc` first read `Sub/gamelist.xml` using `Game.sfc`. Missing local XML or no matching game triggers a second lookup in `SNES/gamelist.xml` using `Sub/Game.sfc`.
A matching local record wins in full, even when its metadata fields are empty. Details use the same lenient reader; a local `gamelist.xml` that is unusable gives no details. This detail lookup is independent of `miyoogamelist.xml` cache import.
For a Favorite or Recent whose system is not in the open grid (an Expert emulator while Games is shown), the system's ROM folder comes from its launcher's `config.json` `rompath`, so the second lookup works there too.

**Sort A-Z** in Favorites retains the selected numeric index and viewport instead of following the previously selected game to its new sorted position.
