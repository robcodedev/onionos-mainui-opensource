# SPDX-License-Identifier: GPL-3.0-only
"""Returning to a game collection finds the game launched by its ROM and its
launcher. When the read of another page fails once (a lock held a moment
too long, tests/sqlite_ioerr.c) and then reads, the return still finds the
right row there, shows it, and A launches it: the failed read is tried
again rather than skipped, and the error it left is not the list's. A page
that stays unreadable is read once a row: with the error set, by the saved
row's page, the rows after it are not read twice, and the readable rows
before them do not clear it."""
import json
import os
from pathlib import Path
import shutil
import sqlite3
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme, unlink_if_exists  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="external-return-", dir=BUILD))
SD = OUT / "sd"
HANDOFF = OUT / "handoff"
HANDOFF.mkdir()
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps({"menu": dict(games=True)}))
for folder, label in (("GBA", "Game Boy Advance"), ("GBA2", "Game Boy Advance 2")):
    (SD / "Emu" / folder).mkdir(parents=True)
    (SD / "Emu" / folder / "config.json").write_text(json.dumps(dict(
        label=label, rompath=f"../../Roms/{folder}", launch="launch.sh", extlist="gba")))
    (SD / "Roms" / folder).mkdir(parents=True)
(SD / "Roms/GBA/Alpha.gba").write_bytes(b"rom")
(SD / "Emu/AllGames").mkdir(parents=True)
(SD / "Emu/AllGames/config.json").write_text(json.dumps(dict(
    label="All games", rompath="../../App/Games/Library", launch="launch.sh",
    externalcache=1)))
LIBRARY = SD / "App/Games/Library"
LIBRARY.mkdir(parents=True)
DB = LIBRARY / "Library_cache6.db"
ALPHA = "/mnt/SDCARD/Emu/GBA/../../Roms/GBA/Alpha.gba"
GBA, GBA2 = "/mnt/SDCARD/Emu/GBA/launch.sh", "/mnt/SDCARD/Emu/GBA2/launch.sh"
libraries = subprocess.run(["ldd", str(BUILD / "MainUI-dev")], check=True, capture_output=True,
                           text=True)
asan = next((line.split("=>", 1)[1].split()[0] for line in libraries.stdout.splitlines()
             if "libasan.so" in line), "")
ONCE = dict(os.environ, MAINUI_TEST_IOERR_ONCE="1", LD_PRELOAD=" ".join(filter(
    None, (asan, os.environ.get("LD_PRELOAD"), str(BUILD / "sqlite-ioerr.so")))))


def collection(gba2_name, games=70):
    """The same ROM as Alpha under GBA and as gba2_name under GBA2, with
    games other games, Game 000 to Game 069 by default, after them by name.
    No gba2_name: neither Alpha."""
    unlink_if_exists(DB)
    with sqlite3.connect(DB) as db:
        db.execute("CREATE TABLE 'Library_roms' (id INTEGER PRIMARY KEY AUTOINCREMENT,disp TEXT "
                   "NOT NULL,path TEXT NOT NULL,imgpath TEXT NOT NULL,type INTEGER DEFAULT 0,"
                   "ppath TEXT NOT NULL,pinyin TEXT NOT NULL,cpinyin TEXT NOT NULL)")
        db.execute("CREATE INDEX browse ON 'Library_roms' (ppath,type DESC,disp COLLATE NOCASE)")
        rows = [("Alpha", f"{GBA}:{ALPHA}"), (gba2_name, f"{GBA2}:{ALPHA}")] if gba2_name else []
        rows += [(f"Game {i:03}", f"{GBA}:Game{i}.gba") for i in range(games)]
        if gba2_name and gba2_name != "Alpha 2":
            rows.append(("Aardvark", f"{GBA}:Aardvark.gba"))
        db.executemany("INSERT INTO Library_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) "
                       "VALUES (?,?,'',0,'.','','')", rows)
    db.close()


def run(actions, system="All games", env=None):
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(ONION_THEME),
               "--input", actions, "--snapshot", str(OUT / "shot.bmp"), "--handoff-dir",
               str(HANDOFF)]
    if system:
        command[1:1] = ["--system", system]
    result = subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True,
                            text=True, env=env)
    unlink_if_exists(SD / "appconfigs/romwinidx.json")
    path = HANDOFF / "cmd_to_run.sh"
    return (path.read_text() if path.exists() else None), result.stderr


for gba2_name, row in (("Game 062a", 65), ("Game 061a", 64)):
    # Launch Alpha 2, GBA2's, second in the list, then return to the list
    # reordered: Aardvark first, so GBA's Alpha takes the saved row, and
    # GBA2's past the first 64 rows, at row (65, then 64).
    for entry in HANDOFF.iterdir():
        entry.unlink()
    collection("Alpha 2")
    command, _ = run("DA")
    assert GBA2 in command, command
    (HANDOFF / "cmd_to_run.sh").unlink()
    collection(gba2_name)
    saved = OUT / "saved"
    shutil.rmtree(saved, ignore_errors=True)
    shutil.copytree(HANDOFF, saved)
    # The return, its first read past 64 rows failing once: GBA2's game
    # shown, as when moved to directly.
    _, log = run("", system=None, env=ONCE)
    assert "[sqlite-ioerr] row query failed" in log, log[-2000:]
    returned = (OUT / "shot.bmp").read_bytes()
    for entry in HANDOFF.iterdir():
        entry.unlink()
    run("D" * row)
    assert returned == (OUT / "shot.bmp").read_bytes(), (gba2_name, "another row shown")
    # The same return, then A: GBA2's launcher.
    shutil.rmtree(HANDOFF)
    shutil.copytree(saved, HANDOFF)
    command, log = run("A", system=None, env=ONCE)
    assert "[sqlite-ioerr] row query failed" in log, log[-2000:]
    assert command and f'"{GBA2}" "{ALPHA}"' in command, (gba2_name, command)
# A page that stays unreadable (every read past 64 rows fails): launch
# Game 070, then return with it gone. Its saved row is on that page, so the
# error is set before the readable rows 0 to 63 are looked at, and stays:
# each row past them is read once more, not twice. Ten more such rows cost
# ten more reads.
ALWAYS = dict(ONCE)
del ALWAYS["MAINUI_TEST_IOERR_ONCE"]
reads = []
for games in (80, 90):
    for entry in HANDOFF.iterdir():
        entry.unlink()
    collection(None, games)
    command, _ = run("D" * 70 + "A")
    assert command and "Game70.gba" in command, command
    (HANDOFF / "cmd_to_run.sh").unlink()
    with sqlite3.connect(DB) as db:
        db.execute("DELETE FROM Library_roms WHERE disp = 'Game 070'")
    db.close()
    _, log = run("", system=None, env=ALWAYS)
    # The lookup's reads: those before the first frame finds the page unreadable.
    lookup = log.split("Cannot read cache page", 1)[0]
    reads.append(lookup.count("[sqlite-ioerr] row query failed"))
assert reads[1] - reads[0] == 10, reads
print("a collection's return reads a failed page again and launches the game shown, "
      "and reads a page that stays unreadable once a row")
