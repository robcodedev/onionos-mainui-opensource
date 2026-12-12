# Card-data resource limits

Artwork loaded by thumbnails (including game details) and themes uses one pre-decode guard. PNG, JPEG and Windows BMP are recognized by their contents, regardless of filename. Each dimension must be 1–2000 pixels; encoded files must be at most 16 MiB. Unsupported formats and images outside these limits follow the existing missing-artwork behavior.
Theme-owned retained artwork additionally has a 32 MiB pixel-storage budget, including lazy settings and popup artwork.
Main-menu and console-grid icons have their own 24 MiB budget: Expert icons keep only the centered 192x72 that Expert draws, other icons are kept whole so they look as before, a selected icon naming the same file as the normal one shares its surface, and an icon over the budget is left out and logged once.
A main-menu icon is decoded when the home screen first shows it, not at start, and a console page's icons, then the carousel's kept artwork, make room for it when it would not fit.
A console page decodes all its normal icons and the selected console's selected icon before it is shown; the other selected icons, drawn only when their console is selected, are decoded afterwards, one at a time while no input waits, the newly selected console's first. Until then a console shows its normal icon when selected. Snapshots and scripted input decode them all at once.
Excess assets use the existing missing-artwork fallback, and each rejected asset is logged once to stderr with its size and the budget already used (after 64 distinct assets, further reports are suppressed). A single decode/conversion can temporarily allocate beyond that retained budget; thumbnails and text caches are separate.
Cached UI text retains a UTF-8-safe key of up to 4095 bytes. Before rendering, text dimensions are limited to 8192 by 256 pixels and 262,144 pixels overall (1 MiB at 32 bpp per cached surface); oversized labels render the longest fitting UTF-8 prefix, cached under their original bounded key.
Game Info keeps the line breaks of the last 5 titles it showed, about 26 KiB in all, and draws their lines from that text cache; a title over 4095 bytes or 256 lines is wrapped again on each frame instead.
The thumbnail cache holds 32 images scaled to at most 250 by 360 pixels (about 11 MiB of pixels at 32 bpp). Opening a list waits at most 80 ms for its first thumbnail, then continues asynchronously. The two rows below the selected one and the two above are read ahead, round the ends as Up and Down wrap: on the last row, the first two. Game details never wait for a cover: it appears when its decode is done.
Game Info's media gallery keeps one item at a time. Its images use the same pre-decode guard and are kept fitted to the screen (at most 640 by 480 pixels, 1.2 MiB).
A video over 1280 by 720 pixels is not played. Every video stream in the file must state its size, within that, before FFmpeg probes the file (probing can decode), or the video is refused; cover art stored in the file is never decoded.
The size is checked again before the video's decoder opens, and a decoder is refused the buffer for any larger picture, while probing too: a stream whose own size is larger than the file states, or grows midway, stops there. Only the decoder's smaller tables, sized by the stream, are not limited by MainUI.
One that plays keeps two frames fitted to the screen (2.4 MiB) and its decoder, on a thread that runs only while it plays and waits, reading and decoding nothing, while the device sleeps.
The FFmpeg libraries are loaded when a video is shown and closed when it is left. Closing a video stops FFmpeg's opening, probing and reading through its interrupt callback, at their next check; what is under way is waited for: a library being loaded, a decode call, or a read blocked on the card until it returns.
Its sound is decoded up to 1 second ahead, 16-bit stereo at the mixer's rate, in a 3-second buffer (562 KiB at 48 kHz); the oldest is dropped beyond that. Sound of an unusual rate (outside 1 to 384 kHz) or with more than 8 channels is not played.
To read that far, up to 512 compressed pictures, at most 4 MiB, are read ahead of decoding. When that is full, the pictures already read are decoded first, in order, before a new one.
A list's video preview (`.romListVideoPreview`) plays one video at a time, without sound, fitted to the cover's area: two frames of at most 250 by 360 pixels (0.7 MiB) and its decoder, on a thread that runs only while that game stays selected; the libraries are loaded when it starts and closed when it stops.
In `fullscreen` mode its two frames are fitted to the screen, at most 640 by 480 pixels (2.3 MiB), as the gallery's.
Game Info's maps and walkthrough are read only when chosen. At most 32 maps are listed, and one is kept at a time: fitted to the screen (at most 1.2 MiB), or at its own size within the same pre-decode guard, at most 2000 by 2000 pixels (15.3 MiB).
The walkthrough reads at most its first 2 MiB and wraps at most 32,768 lines, kept as offsets into that text (256 KiB at most on the device), laid out only as far as they are shown or a search needs; a search goes through the text read, never the file again. A PDF manual is never read by MainUI: Green opens it.
A search within a console's list shows at most 10,000 games. One that finds more is refused with a message, not cut short: a longer search term narrows it.
Saved Games list at most a game's ten highest slots, read from its core's states folder only when Left or the media menu asks for them, and keep one picture at a time, scaled to the screen (at most 1.2 MiB). A resume copies a state 64 KiB at a time, holding no whole state in memory.
Theme fonts are limited to 64 MiB per encoded file before SDL_ttf opens them; larger fonts are logged and fall back to the default font. FreeType reads fonts on demand, so this only rejects implausible files, and large CJK fonts fit.

The arcade-name map is limited to 8 MiB and 131,072 lines, bounding both its text buffer and hash table. Larger maps use the original filename fallback. The existing large-map compatibility fixture remains within these limits.

Directory scans accept at most 65,536 retained entries per folder (ROMs and included subfolders, rather than every raw directory entry). Cache construction uses the same per-folder scan limit, a depth limit, and an overall million-row limit.
Scanning materializes a folder in memory, so allocation failure can still stop a build below the entry limit, particularly with long paths or deeply nested large folders. Failed rebuilds retain the published cache. Existing caches use a bounded entry window. Corrupt root caches are rebuilt when corruption is positively identified; unsupported WAL caches are preserved.

XML-backed cache imports keep a hash index of filenames and entry types for each referenced folder until the import ends. Exact regular-file matches avoid per-ROM stat calls. Unknown types, symlinks and lookup misses retain stat-based checks, including differently cased paths on case-insensitive filesystems.
Index allocations are capped at 32 MiB; folders that cannot be indexed fall back to the previous stat-based behavior. All indexes are freed on success, failure or cancellation.

Before building a cache, the writer removes that cache's abandoned .building.* files and their SQLite sidecars while holding its file lock. The published database, other consoles' build files, and exact legacy .building reservations are left alone.
For 1.0, an exact legacy .building or .writing file still blocks the corresponding write; integration cases use these reservations to exercise failed-write preservation. Unique temporary files continue to use process IDs, atomic counters and exclusive creation.

Audio initialisation currently runs before the first frame. MI_SYS_Init inside SDL costs about 230 ms warm and 1231 ms cold, so it dominates startup; audio's contribution is unmeasured.

On device builds, a successful launch persists its Recent record, then finishes position writes and joins background jobs.
It removes the SDL timer, joins the thumbnail decoder, closes audio and calls SDL_Quit before flushing diagnostics and exiting without unrelated memory cleanup. No drawing occurs after SDL_Quit. The unsuccessful direct framebuffer-clear/page-reset experiment was removed.
Jobs are still joined because they can perform writes or external operations. Normal exits, host runs and snapshots retain full cleanup. This change does not guarantee a latency target; keypress-to-emulator timing requires device measurement.

## Regression checks

```sh
# Create build/ and compile the regression-test executable:
make build/fixture-allocation_bounds
# Run the regression test:
python3 tests/integration/run.py allocation_bounds
```

The fixture covers compressed oversized PNGs, JPEG/BMP dimension limits, malformed and unsupported data, valid format detection, both preview paths, theme loading and both name-map caps. It requires Pillow but no Onion theme.

## ROM deletion recovery

This section covers the internals. For what users do when recovery refuses, see [TROUBLESHOOTING.md](TROUBLESHOOTING.md#resolving-an-interrupted-rom-deletion).

Cached deletion publishes a bounded (16 KiB read limit) `<cache>.delete.json` journal under the existing nonblocking cache writer lock. New journals store original, key, staged and size (a decimal string to preserve 64-bit precision).
The staged name is `<rom>.mainui-delete.<16 hex digits>` from 64 random bits, with a process/time/counter fallback. No inode or timestamp is persisted. Legacy journals use their fixed staging path and the size component of identity.

Journal publication and ROM moves use same-filesystem rename and parent-directory sync, requiring the exclusive cooperative lock. Launch handoff publication keeps its existing hard-link semantics. Catalog entry skips recovery if the lock is busy and retries on the next console entry (depth zero), not on subfolder entry; it never waits for that lock.

Malformed journals are discarded only when no staging file is found in the console tree. The scan does not follow symlinks, stops at depth 64, and preserves the journal on an I/O error or uncertain result. Existing staging files are left for recovery.
Valid journals check both existing paths are regular files within the SD and console roots and match the recorded size. The console root and its ancestors beneath the SD root must be directories, not symlinks. SQLite determines whether to restore or finish deletion, using the same value, SQL-length and query-work limits as the normal cache reader.
Recovery preserves both files and the journal when live and staged names coexist. If SQLite indicates a committed deletion but a live original exists, recovery also preserves it and the journal, even when the staging file is gone.
Matching file sizes do not establish ownership, so recovery never resolves these conflicts itself. While a journal remains, Delete and automatic cache builds or repairs are refused for that console; browsing continues.
Refresh roms (an in-list rebuild or a selector invalidation, including one with no cache left) first attempts recovery and, if it refuses, removes only the journal (`mainui_delete_abandon`) under the same lock, then rebuilds from the files.
It never deletes or renames a ROM or staged file, so the worst outcome is an unlisted staged copy left on the card, never a lost ROM. The journal removal is synced best effort; if it is lost, Delete is blocked again until the next Refresh roms.

Run `make check-no-hardlinks` for the unprivileged Linux regression and `make check-vfat` in CI with dosfstools and passwordless sudo for loop mounts. The latter unmounts and remounts between injected delete crashes and recovery.
## Scan and import failures

Directory scans grow their entry arrays geometrically and reject readdir errors instead of publishing partial catalogs. Emulator configurations allocate only their actual bounded text length.
Running out of memory or file handles fails discovery, keeping the previous screen. A configuration file that is missing, malformed or cannot be read (for example an I/O error) skips just that system, with a log line; opening Games, Expert or Apps again reads it again.

When a missing cache cannot be built, an ordinary console can fall back to directory browsing. This fallback does not bypass a present miyoogamelist.xml, pending delete journal, missing ROM root, or cancellation. Individual XML paths that cannot be normalized or exceed navigation depth are skipped before creating any folder rows.
A miyoogamelist.xml whose content is unusable as a whole (over 16 MiB, over 32 element levels or one million records, or without a usable `<gameList>`) is logged and treated as absent: the cache is built from the ROM files and saved. One that cannot be opened or read (I/O or permission error) fails the build instead, keeping the previous cache. See [CATALOG_CACHE.md](CATALOG_CACHE.md).

The million-row cache ceiling is an input bound, not a device capacity promise: SQLite sorting, temporary storage and available memory can impose a much lower practical limit.

## Persistence and compatibility decisions

Directory scans (Emu, App, RApp and ROM folders) never follow symlinks and list only regular files and directories; an entry that disappears during the scan is skipped.
A single entry that cannot be represented (an overlong path, a backslash in a host file name, or a console or app `config.json` with an unusable path or `extlist`) is logged and skipped; only resource failures and the entry limit fail a scan. A scanned Emu, App or RApp folder that is itself a symlink is refused (an unusable Emu starts with an empty Games list).
`miyoogamelist.xml` imports are the intentional exception: a ROM the XML names is still resolved with `stat`, so a symlinked ROM file it references is followed.
Console ROM roots must be lexically beneath the SD root. Before entering, building or removing a cache, the existing ROM root and its ancestors are checked as real directories without symlinks. Missing configured roots remain discoverable and report "ROM folder is missing".
Cached Delete also rejects a cache file or ancestor that is a symlink before opening SQLite read/write. Uncached deletion reports a successful removal separately from a failed directory flush. Delete additionally checks every existing path component against both the SD and console roots, rejecting symlinks.
Favorite folder create/rename/move operations enforce the full 255-byte path including separators; existing overlong folders do not block launch, and compatibility return fields truncate at UTF-8 boundaries.

Lock and staging descriptors are close-on-exec. Wi-Fi children close all nonstandard descriptors before exec, and shutdown finishes active and queued radio-power transitions.

Exact legacy .writing reservations remain intentional, as required by the existing persistence contract. Generic .writing.* cleanup is not performed without an ownership protocol, since another writer may still own a file.
Writes publish a complete file and then flush its folder. If only that flush fails, settings, positions, Favorites, saved actions, device requests and ROM caches count as saved and the failure is logged, because the new file is already visible; reporting failure would claim the old file was kept.
Launch publication and the ROM-deletion journal remain strict: they require the flush, and launch tracks visible-file ownership separately from directory-sync success, so cleanup includes files published before a sync failure. A consumed launch return file stays consumed when only its folder flush fails.
The launch command/return-envelope commit window is unchanged; closing it safely requires a coordinated producer/consumer protocol. XML case-variant canonicalization and non-UTF-8 compatibility remain deferred pending FAT/runtime parity validation.

Wi-Fi helpers are started with an empty signal mask, default signal handling and every MainUI descriptor above stderr closed, so daemons such as `wpa_supplicant` and `udhcpc` respond to SIGTERM and cannot keep MainUI's file locks. At exit or launch, finishing Wi-Fi power changes is limited to 5 seconds in total; a change still running after that is cancelled and logged.

Cache builds use journal_mode=OFF, synchronous=FULL and an 8 MiB SQLite page-cache target on their private temporary database. Failed builds close and discard it without an explicit rollback.
Successful builds commit, close SQLite, explicitly fsync and close the database file, then rename it and sync the parent directory. The schema and published-cache reader settings are unchanged. The page cache reduces I/O but does not guarantee that SQLite's separate index sorter never uses temporary storage.

Refused delete recovery leaves console browsing available and retains the journal, blocking Delete and automatic rebuilds until recovery succeeds or Refresh roms removes the journal (see [ROM deletion recovery](#rom-deletion-recovery) and [TROUBLESHOOTING.md](TROUBLESHOOTING.md#resolving-an-interrupted-rom-deletion)).
Recovery still uses the nonblocking cache lock and retries on the next console entry (depth zero), not on subfolder entry.

All cooperative file locks are advisory `flock` locks on `/tmp/mainui-locks/<hash>.lock`, keyed by the protected path. Nothing lock-related is written to the SD card; `<file>.lock` files on a card are leftovers from earlier builds and can be deleted.
