# SPDX-License-Identifier: GPL-3.0-only
"""A ROM folder's games in the footer, "(3)", as a listed console's: those in
the folder and every folder within it, from the list's cache. Nothing for
"..", the page counter for games, and the count queried once per folder, not
every frame."""
import json
import os
from pathlib import Path
import re
import signal
import sqlite3
import subprocess
import tempfile
import time
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402
from PIL import Image

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="folder-counts-", dir=BUILD))
SD = OUT / "sd"
CONFIG = OUT / "config"
CONFIG.mkdir()
(CONFIG / "console-view.json").write_text('{"games": "list"}')
ROMS = SD / "Roms/FC"
(SD / "Emu/FC").mkdir(parents=True)
ROMS.mkdir(parents=True)
(SD / "Emu/FC/config.json").write_text(json.dumps(dict(
    label="Alpha", rompath="../../Roms/FC", extlist="nes")))
# Three games in Three, none in Zero (only the folder Deep, empty): the
# console's three games, and Three's.
ROWS = [("Three", "./Three", 1, "."), ("Zero", "./Zero", 1, "."),
        ("Deep", "./Zero/Deep", 1, "./Zero")]
ROWS += [(f"Game {i}", f"./Three/{i}.nes", 0, "./Three") for i in range(3)]
with sqlite3.connect(ROMS / "FC_cache6.db") as db:
    db.execute("CREATE TABLE FC_roms (id INTEGER PRIMARY KEY, disp TEXT NOT NULL, "
               "path TEXT NOT NULL, imgpath TEXT NOT NULL, type INTEGER DEFAULT 0, "
               "ppath TEXT NOT NULL, pinyin TEXT NOT NULL, cpinyin TEXT NOT NULL)")
    db.executemany("INSERT INTO FC_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) "
                   "VALUES (?,?,'',?,?,'','')", ROWS)
db.close()
for folder in ("Three", "Zero/Deep"):
    (ROMS / folder).mkdir(parents=True)
for i in range(3):
    (ROMS / f"Three/{i}.nes").write_bytes(b"")
# A second console, Beta: Outer holds only Middle, which holds only Inner's
# three games; Mixed holds one game and Sub's three.
BETA = SD / "Roms/GB"
(SD / "Emu/GB").mkdir(parents=True)
(SD / "Emu/GB/config.json").write_text(json.dumps(dict(
    label="Beta", rompath="../../Roms/GB", extlist="gb")))
NESTED = [("Outer", "./Outer", 1, "."), ("Middle", "./Outer/Middle", 1, "./Outer"),
          ("Inner", "./Outer/Middle/Inner", 1, "./Outer/Middle"),
          ("Mixed", "./Mixed", 1, "."), ("Own", "./Mixed/own.gb", 0, "./Mixed"),
          ("Sub", "./Mixed/Sub", 1, "./Mixed")]
NESTED += [(f"Inner {i}", f"./Outer/Middle/Inner/{i}.gb", 0, "./Outer/Middle/Inner")
           for i in range(3)]
NESTED += [(f"Sub {i}", f"./Mixed/Sub/{i}.gb", 0, "./Mixed/Sub") for i in range(3)]
BETA.mkdir(parents=True)
with sqlite3.connect(BETA / "GB_cache6.db") as db:
    db.execute("CREATE TABLE GB_roms (id INTEGER PRIMARY KEY, disp TEXT NOT NULL, "
               "path TEXT NOT NULL, imgpath TEXT NOT NULL, type INTEGER DEFAULT 0, "
               "ppath TEXT NOT NULL, pinyin TEXT NOT NULL, cpinyin TEXT NOT NULL)")
    db.executemany("INSERT INTO GB_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) "
                   "VALUES (?,?,'',?,?,'','')", NESTED)
db.close()
for name, path, kind, _ in NESTED:
    target = BETA / path
    if kind:
        target.mkdir(parents=True, exist_ok=True)
    else:
        target.write_bytes(b"")
# A third console, Gamma: 18 folders, F00 to F17, one game each, for the
# kept counts (16 at most).
GAMMA = SD / "Roms/MD"
(SD / "Emu/MD").mkdir(parents=True)
(SD / "Emu/MD/config.json").write_text(json.dumps(dict(
    label="Gamma", rompath="../../Roms/MD", extlist="md")))
MANY = [(f"F{i:02d}", f"./F{i:02d}", 1, ".") for i in range(18)]
MANY += [(f"G{i:02d}", f"./F{i:02d}/g.md", 0, f"./F{i:02d}") for i in range(18)]
GAMMA.mkdir(parents=True)
with sqlite3.connect(GAMMA / "MD_cache6.db") as db:
    db.execute("CREATE TABLE MD_roms (id INTEGER PRIMARY KEY, disp TEXT NOT NULL, "
               "path TEXT NOT NULL, imgpath TEXT NOT NULL, type INTEGER DEFAULT 0, "
               "ppath TEXT NOT NULL, pinyin TEXT NOT NULL, cpinyin TEXT NOT NULL)")
    db.executemany("INSERT INTO MD_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) "
                   "VALUES (?,?,'',?,?,'','')", MANY)
db.close()
for name, path, kind, _ in MANY:
    target = GAMMA / path
    if kind:
        target.mkdir(parents=True, exist_ok=True)
    else:
        target.write_bytes(b"")
COUNTER = (500, 430, 640, 470)
COMMAND = [os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev")), "--sd-root", str(SD),
           "--theme", str(ONION_THEME), "--config-dir", str(CONFIG), "--systems"]


def counter(actions=""):
    target = OUT / "shot.bmp"
    command = COMMAND + ["--snapshot", str(target)] + (["--input", actions] if actions else [])
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    return Image.open(target).convert("RGB").crop(COUNTER).tobytes()


console = counter()           # Alpha, listed: "(3)"
three = counter("E")          # its folder Three
zero = counter("ED")          # Zero
parent = counter("EDE")       # inside Zero: ".."
deep = counter("EDED")        # Deep, empty
game = counter("EED")         # inside Three: a game, "1/3"
assert three == console, "Three's (3) as the console's"
assert zero == deep and zero not in (three, parent), "(0), not nothing"
assert game not in (parent, three, zero), "a game keeps its page counter"
# Nothing for "..": the footer without a counter, as for a folder on a page
# read from the folders, here as the cache is WAL, which is never opened.
saved = (ROMS / "FC_cache6.db").read_bytes()
with sqlite3.connect(ROMS / "FC_cache6.db") as db:
    db.execute("PRAGMA journal_mode=WAL")
db.close()
assert counter("ED") == parent, "no count without a cache"
for extra in ("-wal", "-shm"):
    (ROMS / ("FC_cache6.db" + extra)).unlink(missing_ok=True)
(ROMS / "FC_cache6.db").write_bytes(saved)

# Delete a game in Three through its menu (Select, Delete, A, A to confirm),
# then B: Three shows (2), as the console then counts, not the (3) kept from
# before it was entered; Zero, beside it, still (0); and the console list,
# after B again, (2). Each run deletes Game 0 again from the same files.
saved = (ROMS / "FC_cache6.db").read_bytes()
DELETE = "EEDSDDA-AA-A"


def after_delete(actions):
    shot = counter(DELETE + actions)
    assert not (ROMS / "Three/0.nes").exists(), "Game 0 deleted"
    two = counter()
    (ROMS / "Three/0.nes").write_bytes(b"")
    for extra in ("-journal", "-wal", "-shm"):
        (ROMS / ("FC_cache6.db" + extra)).unlink(missing_ok=True)
    (ROMS / "FC_cache6.db").write_bytes(saved)
    return shot, two


shot, two = after_delete("B")
assert two not in (console, three, zero, parent) and shot == two, "Three's (2) after B"
shot, two = after_delete("BD")
assert shot == zero, "Zero's (0) beside it"
shot, two = after_delete("BB")
assert shot == two, "the console's (2)"

# Folders within folders: Outer and Middle, holding only folders, count
# Inner's three. Beta's rows: Mixed, then Outer.
assert counter("DED") == three, "Outer's (3), all in Inner"
assert counter("DEDED") == three, "Middle's (3)"
# Deleting a game in Mixed/Sub: back in Mixed, Sub shows (2); back on Beta's
# page, Mixed its own one and Sub's two, (3).
saved_beta = (BETA / "GB_cache6.db").read_bytes()
BETA_DELETE = "DEEDEDSDDA-AA-A"  # Beta, Mixed, Sub, its first game, Delete


def beta_delete(actions):
    shot = counter(BETA_DELETE + actions)
    gone = not (BETA / "Mixed/Sub/0.gb").exists()
    (BETA / "Mixed/Sub/0.gb").write_bytes(b"")
    for extra in ("-journal", "-wal", "-shm"):
        (BETA / ("GB_cache6.db" + extra)).unlink(missing_ok=True)
    (BETA / "GB_cache6.db").write_bytes(saved_beta)
    assert gone, "Sub 0 deleted"
    return shot


assert beta_delete("B") == two, "Sub's (2)"
assert beta_delete("BB") == three, "Mixed's (3): its own and Sub's two"



def live(actions):
    """Queries and statements made selecting as actions do, then idle."""
    process = subprocess.Popen(COMMAND + ["--handoff-dir", str(OUT), "--input", actions],
                               cwd=ROOT, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    for line in process.stderr:
        if line.startswith("[input] done"):
            break
    time.sleep(1)
    process.send_signal(signal.SIGTERM)
    log, errors = process.communicate(timeout=30)
    assert process.returncode == 0, (process.returncode, errors[-2000:])
    found = [re.search(name + r" (\d+)", log) for name in ("folder-count-queries",
                                                           "folder-count-prepares")]
    (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    return tuple(int(match.group(1)) if match else 0 for match in found)


# Live: Three, then Zero, then idle frames: two queries, none per frame, one
# statement; back and forth between them, no more: each is kept.
assert live("ED") == (2, 1), live("ED")
assert live("EDUDUD") == (2, 1)
# Gamma's 18 folders down and back up: 18 queries down; up, F16 to F02 are
# kept, F01 and F00 were given up for the last two, so two more.
assert live("DDE" + "D" * 17 + "U" * 17) == (20, 1)
assert counter("DDE" + "D" * 17 + "U" * 17) == counter("DDE"), "F00's (1) again"
print("a ROM folder's games in the footer, as a console's; nothing for '..' or without a "
      "cache; one query per folder")
