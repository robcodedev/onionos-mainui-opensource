# SPDX-License-Identifier: GPL-3.0-only
"""A ROM folder's games in the footer, "(3)", as a listed console's: those
directly in the folder, from the list's cache. Nothing for "..", the page
counter for games, and the count queried once per folder, not every frame."""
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

# Live: Three, then Zero, then idle frames: two queries, none per frame.
process = subprocess.Popen(COMMAND + ["--handoff-dir", str(OUT), "--input", "ED"], cwd=ROOT, stdout=subprocess.PIPE,
                           stderr=subprocess.PIPE, text=True)
for line in process.stderr:
    if line.startswith("[input] done"):
        break
time.sleep(1)
process.send_signal(signal.SIGTERM)
log, errors = process.communicate(timeout=30)
assert process.returncode == 0, (process.returncode, errors[-2000:])
queries = int(re.search(r"folder-count-queries (\d+)", log).group(1))
assert queries == 2, queries
print("a ROM folder's games in the footer, as a console's; nothing for '..' or without a "
      "cache; one query per folder")
