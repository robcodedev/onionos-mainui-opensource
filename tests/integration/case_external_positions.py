# SPDX-License-Identifier: GPL-3.0-only
"""An external game collection keeps its place in romwinidx.json like any
console, keyed by its configured data folder: on reopening it, after a
restart, in a regenerated (shorter) collection, and separately for two
collections. A game's return still selects the game launched. Search's
results are never saved there."""
import json
from pathlib import Path
import sqlite3
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme, unlink_if_exists  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="external-positions-", dir=BUILD))
SD = OUT / "sd"
HANDOFF = OUT / "handoff"
HANDOFF.mkdir()
POSITIONS = SD / "appconfigs/romwinidx.json"
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps({"menu": dict(games=True)}))
(SD / "Emu/GBA").mkdir(parents=True)
(SD / "Emu/GBA/config.json").write_text(json.dumps(dict(
    label="Game Boy Advance", rompath="../../Roms/GBA", launch="launch.sh", extlist="gba")))
(SD / "Roms/GBA").mkdir(parents=True)
for i in range(20):
    (SD / f"Roms/GBA/Game {i:02}.gba").write_bytes(b"rom")
SCHEMA = ("CREATE TABLE '{0}_roms' (id INTEGER PRIMARY KEY AUTOINCREMENT,disp TEXT NOT NULL,"
          "path TEXT NOT NULL,imgpath TEXT NOT NULL,type INTEGER DEFAULT 0,ppath TEXT NOT NULL,"
          "pinyin TEXT NOT NULL,cpinyin TEXT NOT NULL)")


def collection(folder, label, games):
    """A collection console Emu/<folder> listing `games` GBA games."""
    (SD / "Emu" / folder).mkdir(parents=True, exist_ok=True)
    (SD / "Emu" / folder / "config.json").write_text(json.dumps(dict(
        label=label, rompath=f"../../App/Games/{folder}", launch="launch.sh", externalcache=1)))
    data = SD / "App/Games" / folder
    data.mkdir(parents=True, exist_ok=True)
    unlink_if_exists(data / f"{folder}_cache6.db")
    with sqlite3.connect(data / f"{folder}_cache6.db") as db:
        db.execute(SCHEMA.format(folder))
        db.execute(f"CREATE INDEX browse ON '{folder}_roms' (ppath,type DESC,disp COLLATE NOCASE)")
        db.executemany(f"INSERT INTO '{folder}_roms' (disp,path,imgpath,type,ppath,pinyin,cpinyin) "
                       "VALUES (?,?,'',0,'.','','')",
                       [(f"Game {i:02}", f"/mnt/SDCARD/Emu/GBA/launch.sh:Game {i:02}.gba")
                        for i in range(games)])


collection("AllGames", "All games", 20)
collection("MoreGames", "More games", 20)
(SD / "Emu/SEARCH").mkdir(parents=True)
(SD / "Emu/SEARCH/config.json").write_text(json.dumps(dict(
    label=" Search ", rompath="../../App/Search/data", launch="../../App/Search/launch.sh",
    extlist="gba")))
(SD / "App/Search/data").mkdir(parents=True)
with sqlite3.connect(SD / "App/Search/data/data_cache6.db") as db:
    db.execute(SCHEMA.format("data"))
    db.execute("INSERT INTO data_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) VALUES "
               "('Game Boy Advance (20)','/mnt/SDCARD/Roms/GBA','',1,'.','','')")
    db.executemany("INSERT INTO data_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) VALUES "
                   "(?,?,'',0,'Game Boy Advance (20)','','')",
                   [(f"Game {i:02}", f"/mnt/SDCARD/Emu/GBA/launch.sh:Game {i:02}.gba")
                    for i in range(20)])


def shot(actions, system="All games", handoff=False):
    target = OUT / "shot.bmp"
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(ONION_THEME),
               "--input", actions, "--snapshot", str(target)]
    if system:
        command += ["--system", system]
    if handoff:
        command += ["--handoff-dir", str(HANDOFF)]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    return target.read_bytes()


def saved():
    return {row["rompath"]: (row["pos"], row["start"], row["end"])
            for row in json.loads(POSITIONS.read_text())["list"]}


def grid_moves(label):
    """The Games grid moves that select console `label`, found by opening
    each grid place once while no position is saved."""
    unlink_if_exists(POSITIONS)
    top = shot("", system=label)
    for moves in ("", "R", "RR", "RRR", "D", "DR", "DRR", "DRRR"):
        found = shot("E" + moves + "A", system=None) == top
        unlink_if_exists(POSITIONS)
        if found:
            return moves
    raise AssertionError(f"{label} not found in the Games grid")


OPEN_ALL = "E" + grid_moves("All games") + "A"
ALL = "/mnt/SDCARD/Emu/AllGames/../../App/Games/AllGames"
ALL2 = "/mnt/SDCARD/Emu/MoreGames/../../App/Games/MoreGames"
# Row 15, scrolled: what the list shows when moved there directly.
fifteen = shot("D" * 15)
unlink_if_exists(POSITIONS)
# Leaving and reopening the collection, in one run: the row and viewport.
assert shot(OPEN_ALL + "D" * 15 + "BA", system=None) == fifteen, \
    "Reopening lost the collection's place"
assert saved()[ALL][0] == 15, saved()
# A new MainUI opens the collection at its saved place, as a console's.
assert shot(OPEN_ALL, system=None) == fifteen, "A restart lost the collection's place"
# Two collections keep their own places, one record each.
OPEN_ALL2 = "E" + grid_moves("More games") + "A"
shot(OPEN_ALL + "D" * 15 + "B", system=None)
shot(OPEN_ALL2 + "D" * 4 + "B", system=None)
assert saved()[ALL][0] == 15 and saved()[ALL2][0] == 4, saved()
assert shot(OPEN_ALL, system=None) == fifteen
assert shot(OPEN_ALL2, system=None) == shot("D" * 4, system="More games")
# The game's return selects the game launched, not the saved place.
unlink_if_exists(POSITIONS)
shot("D" * 3 + "A", handoff=True)
assert "Game 03.gba" in (HANDOFF / "cmd_to_run.sh").read_text()
(HANDOFF / "cmd_to_run.sh").unlink()
rows = json.loads(POSITIONS.read_text())
for row in rows["list"]:
    row.update(pos=15, start=10, end=16) if row["rompath"] == ALL else None
POSITIONS.write_text(json.dumps(rows))
returned = shot("", system=None, handoff=True)
for entry in HANDOFF.iterdir():
    entry.unlink()
unlink_if_exists(POSITIONS)
assert returned == shot("D" * 3), "The return did not select the game launched"
# A regenerated, shorter collection opens at a valid row, as a console does.
shot(OPEN_ALL + "D" * 15 + "B", system=None)
collection("AllGames", "All games", 3)
# Leaving it again saves the place it opened at: its last game, in view.
shot(OPEN_ALL + "B", system=None)
pos, start, end = saved()[ALL]
assert pos == 2 and 0 <= start <= pos <= end <= 2, saved()
# Search's results keep no saved place.
unlink_if_exists(POSITIONS)
shot("A" + "D" * 5 + "BB", system=" Search ")
assert not POSITIONS.exists() or not any("Search" in path for path in saved()), saved()
print("External collections keep their places like consoles")
