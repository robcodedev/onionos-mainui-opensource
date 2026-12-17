# SPDX-License-Identifier: GPL-3.0-only
"""A console's "flatlist": 1 in its config.json lists all its games as one
list, by name, whatever folder each is in, and no folder: MSU-1 games stay
in their folders beside their PCM and MSU files. The cache is the same one,
read another way: built, kept and refreshed as before, unchanged by
switching. Anything but 1, a gamelist's console, Search and collections
keep their folders. Games launch, return, delete and restore by their own
full paths; a console that must be scanned is listed with its folders."""
import hashlib
import json
from pathlib import Path
import shutil
import sqlite3
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="flatlist-", dir=BUILD))
SD = OUT / "sd"
EMU = SD / "Emu/SFC"
ROMS = SD / "Roms/SFC"
CACHE = ROMS / "SFC_cache6.db"
HANDOFF = OUT / "handoff"
EMU.mkdir(parents=True)
(EMU / "launch.sh").write_text("#!/bin/sh\n")
GAMES = ["Alpha.sfc", "Zulu.sfc", "MSU Beta/Beta.sfc", "MSU Gamma/Gamma.sfc",
         "Deep/Inner/Delta.sfc", "Twin/Alpha.sfc", "Lower/bravo.smc"]
COMPANIONS = ["MSU Beta/Beta-1.pcm", "MSU Beta/Beta-2.pcm", "MSU Beta/Beta.msu",
              "MSU Gamma/Gamma-1.pcm", "MSU Gamma/Gamma.msu"]
for name in GAMES + COMPANIONS:
    (ROMS / name).parent.mkdir(parents=True, exist_ok=True)
    (ROMS / name).write_bytes(name.encode())


def console(flat=None, **more):
    config = dict(label="SNES", rompath="../../Roms/SFC", imgpath="../../Roms/SFC/Imgs",
                  launch="launch.sh", extlist="sfc|smc", **more)
    if flat is not None:
        config["flatlist"] = flat
    (EMU / "config.json").write_text(json.dumps(config))


def rows(label="SNES"):
    result = subprocess.run([str(BUILD / "fixture-catalog"), str(SD), "rows:" + label],
                            cwd=ROOT, check=True, timeout=60, capture_output=True, text=True)
    lines = result.stdout.splitlines()
    listed = [tuple(line.split("\t")) for line in lines[:-1]]
    return listed, lines[-1]


def digest(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def shot(actions="", handoff=False, keep=False):
    """keep: a return through the handoff kept, without --system."""
    target = OUT / "shot.bmp"
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(ONION_THEME),
               "--snapshot", str(target)] + ([] if keep else ["--system", "SNES"])
    if actions:
        command += ["--input", actions]
    if handoff:
        if not keep:
            shutil.rmtree(HANDOFF, ignore_errors=True)
            HANDOFF.mkdir()
        command += ["--handoff-dir", str(HANDOFF)]
    subprocess.run(command, cwd=ROOT, check=True, timeout=60, capture_output=True)
    (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    with Image.open(target) as image:
        return image.convert("RGB").tobytes()


def launched(actions):
    shot(actions + "A", handoff=True)
    return (HANDOFF / "cmd_to_run.sh").read_text()


# Folders, as always: the first entry builds the cache.
console()
hierarchical, summary = rows()
assert [row[0] for row in hierarchical] == ["d"] * 5 + ["g"] * 2, hierarchical
assert summary == "count 7 folders 5 flat 0", summary
built = digest(CACHE)
connection = sqlite3.connect(CACHE)
assert [row[0] for row in connection.execute(
    "SELECT name FROM sqlite_master WHERE type='index' AND tbl_name='SFC_roms'")] == [
    "mainui_rom_browse"]
connection.close()
# Flat: every game, by name (case aside), the ID telling Alpha from Alpha;
# no folder, no PCM or MSU file, each by its full path.
console(flat=1)
flat, summary = rows()
assert summary == "count 7 folders 0 flat 1", summary
assert [row[1] for row in flat] == ["Alpha", "Alpha", "Beta", "bravo", "Delta", "Gamma", "Zulu"]
assert {row[2] for row in flat} == {str(ROMS / name) for name in GAMES}, flat
assert all(row[0] == "g" for row in flat)
# The cache is the same file, its rows the same: switching changes nothing.
assert digest(CACHE) == built
connection = sqlite3.connect(CACHE)
games = connection.execute("SELECT count(*) FROM SFC_roms WHERE type=0").fetchone()[0]
connection.close()
assert games == len(GAMES)
# Only exactly 1.
for value in (0, 2, "1", True, None, [1]):
    console(flat=value)
    assert rows()[0] == hierarchical, value
console(flat=1.0)
assert rows()[0] == flat

# On screen: no folder rows, 7 games counted; B goes back to the consoles.
console(flat=1)
assert shot() != (console() or shot())
console(flat=1)
# A nested game launches by its own path, from its folder.
assert "/Roms/SFC/Deep/Inner/Delta.sfc" in launched("DDDD")
assert "/Roms/SFC/MSU Beta/Beta.sfc" in launched("DD")
# Back from it: the same game selected, in the flat list.
delta = shot("DDDD")
(HANDOFF / "cmd_to_run.sh").unlink()
shot("DDDD" + "A", handoff=True)
(HANDOFF / "cmd_to_run.sh").unlink()
assert shot(handoff=True, keep=True) == delta
# Launched from its folder without flatlist, returned to with it: no folder
# to open, the game found by its path in the flat list.
console()
shot("A-ADA-ADA", handoff=True)  # Deep, Inner, Delta (after "..")
assert "Delta.sfc" in (HANDOFF / "cmd_to_run.sh").read_text()
(HANDOFF / "cmd_to_run.sh").unlink()
console(flat=1)
assert shot(handoff=True, keep=True) == delta
# And the other way: launched flat, returned to with folders: the console's
# list, safely, its folders shown.
shot("DDDD" + "A", handoff=True)
(HANDOFF / "cmd_to_run.sh").unlink()
console()
assert shot(handoff=True, keep=True) != delta
console(flat=1)

# Entering the flat console with A held never launches its first game, now
# a game rather than a folder (+A repeats); a new press does. From Home,
# right of Favorites: Games, SNES.
for actions, launches in (("RE-EA+A+A", False), ("RE-EA-AA", True)):
    shutil.rmtree(HANDOFF, ignore_errors=True)
    HANDOFF.mkdir()
    shot(actions, handoff=True, keep=True)
    command = HANDOFF / "cmd_to_run.sh"
    assert command.exists() == launches, actions
    assert not launches or "Alpha.sfc" in command.read_text()

# Nor does a held confirm on a context menu row, here Add to favorites: it
# adds the game, and launches nothing until a new press.
for actions, launches in (("SDA+A+A", False), ("SDA-AA", True)):
    shutil.rmtree(HANDOFF, ignore_errors=True)
    HANDOFF.mkdir()
    (ROMS.parent / "favourite.json").unlink(missing_ok=True)
    shot(actions, handoff=True)
    assert (HANDOFF / "cmd_to_run.sh").exists() == launches, actions
    assert (ROMS.parent / "favourite.json").exists(), actions
(ROMS.parent / "favourite.json").unlink()

# Deleting a nested game removes only it: its row, its file; its folder,
# its neighbours and the MSU-1 files stay, as the other folders' rows.
before = digest(ROMS / "MSU Beta/Beta.msu")
shot("DD" + "SDDA-AA")  # Delete, on Beta
assert not (ROMS / "MSU Beta/Beta.sfc").exists()
for name in COMPANIONS:
    assert (ROMS / name).exists(), name
assert digest(ROMS / "MSU Beta/Beta.msu") == before
assert all((ROMS / name).exists() for name in GAMES if name != "MSU Beta/Beta.sfc")
listed, summary = rows()
assert [row[1] for row in listed] == ["Alpha", "Alpha", "bravo", "Delta", "Gamma", "Zulu"]
console()
assert [row[1] for row in rows()[0]] == ["Deep", "Lower", "MSU Beta", "MSU Gamma", "Twin",
                                         "Alpha", "Zulu"]
(ROMS / "MSU Beta/Beta.sfc").write_bytes(b"MSU Beta/Beta.sfc")
CACHE.unlink()

# A gamelist: its names, images and membership, as before; nested games
# among them, folders not listed; an empty one lists nothing.
(ROMS / "miyoogamelist.xml").write_text(
    "<?xml version=\"1.0\"?>\n<gameList>\n"
    "<game><path>./Deep/Inner/Delta.sfc</path><name>Custom Delta</name>"
    "<image>./Imgs/Delta.png</image></game>\n"
    "<game><path>./Alpha.sfc</path><name>Custom Alpha</name></game>\n"
    "</gameList>\n")
console(flat=1)
listed, summary = rows()
assert [(row[1], row[2]) for row in listed] == [
    ("Custom Alpha", str(ROMS / "Alpha.sfc")), ("Custom Delta", str(ROMS / "Deep/Inner/Delta.sfc"))]
assert summary == "count 2 folders 0 flat 1", summary
xml = digest(ROMS / "miyoogamelist.xml")
console()
assert [row[0] for row in rows()[0]] == ["d", "g"]
assert digest(ROMS / "miyoogamelist.xml") == xml
(ROMS / "miyoogamelist.xml").write_text("<?xml version=\"1.0\"?>\n<gameList>\n</gameList>\n")
CACHE.unlink()
console(flat=1)
assert rows()[0] == []
(ROMS / "miyoogamelist.xml").unlink()
CACHE.unlink()

# Many games over many folders: windows of 64, in order, past the first.
for i in range(150):
    (ROMS / f"Many {i // 10:02}" / f"Game {i:03}.sfc").parent.mkdir(exist_ok=True)
    (ROMS / f"Many {i // 10:02}" / f"Game {i:03}.sfc").write_bytes(b"x")
console(flat=1)
listed, summary = rows()
names = [row[1] for row in listed]
assert len(names) == 157 and summary == "count 157 folders 0 flat 1", summary
assert names == sorted(names, key=lambda name: name.lower()), names[:10]
assert names[5] == "Game 000" and names[71] == "Game 066" and names[-1] == "Zulu"
# Built for a flat console, the cache has an index by name across folders
# (the one built at the start, without flatlist, had none, and was not
# changed for it).
connection = sqlite3.connect(CACHE)
indexes = {row[0] for row in connection.execute(
    "SELECT name FROM sqlite_master WHERE type='index' AND tbl_name='SFC_roms'")}
connection.close()
assert indexes == {"mainui_rom_browse", "mainui_rom_flat"}, indexes
# Read where the console is found, so each fresh start sees the config as
# it is now: a cache built then has the index or not with it. The largest
# "order" leaves it as it is.


def indexes_after_rebuild():
    """The indexes of a cache built anew, as reading the console builds one."""
    CACHE.unlink()
    summary = rows()[1]
    with sqlite3.connect(CACHE) as db:
        found = {row[0] for row in db.execute(
            "SELECT name FROM sqlite_master WHERE type='index' AND tbl_name='SFC_roms'")}
    return found, summary


console(flat=0)
indexes, summary = indexes_after_rebuild()
assert indexes == {"mainui_rom_browse"} and summary.endswith("flat 0"), (indexes, summary)
console(flat=1, order=268435454)
indexes, summary = indexes_after_rebuild()
assert indexes == {"mainui_rom_browse", "mainui_rom_flat"}, indexes
assert summary == "count 157 folders 0 flat 1", summary
console(flat=1)

# No readable cache (here not a file): its folders, scanned, for this visit.
CACHE.unlink()
CACHE.mkdir()
result = subprocess.run([str(BUILD / "fixture-catalog"), str(SD), "rows:SNES"], cwd=ROOT,
                        timeout=60, capture_output=True, text=True)
assert result.returncode == 0 and result.stdout.splitlines()[-1].endswith("flat 0"), result
assert "[flatlist]" in result.stderr, result.stderr
CACHE.rmdir()
print("flatlist: one list of a console's games, from the same cache")
