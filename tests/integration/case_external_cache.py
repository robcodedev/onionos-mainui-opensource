# SPDX-License-Identifier: GPL-3.0-only
"""A console with "externalcache": 1 lists another program's database of
games from several consoles. Each game launches with its own console's
launcher and ROM spelling; the list offers no Delete or Search, and Refresh
all roms leaves the database as it is."""
import hashlib
import json
from pathlib import Path
import sqlite3
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme, unlink_if_exists  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="external-cache-", dir=BUILD))
SD = OUT / "sd"
HANDOFF = OUT / "handoff"
HANDOFF.mkdir()
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps({"menu": dict(games=True)}))
for folder, label, extension in (("GBA", "Game Boy Advance", "gba"), ("SFC", "SNES", "sfc"),
                                 ("GBA2", "Game Boy Advance 2", "gba")):
    (SD / "Emu" / folder).mkdir(parents=True)
    (SD / "Emu" / folder / "config.json").write_text(json.dumps(dict(
        label=label, rompath=f"../../Roms/{folder}", imgpath=f"../../Roms/{folder}/Imgs",
        launch="launch.sh", extlist=extension)))
    (SD / "Roms" / folder).mkdir(parents=True)
(SD / "Roms/GBA/Alpha.gba").write_bytes(b"rom")
(SD / "Roms/SFC/Beta.sfc").write_bytes(b"rom")
(SD / "Emu/AllGames").mkdir(parents=True)
(SD / "Emu/AllGames/config.json").write_text(json.dumps(dict(
    label="All games", rompath="../../App/Games/Library", launch="launch.sh",
    externalcache=1)))
LIBRARY = SD / "App/Games/Library"
LIBRARY.mkdir(parents=True)
ALPHA = "/mnt/SDCARD/Emu/GBA/../../Roms/GBA/Alpha.gba"
with sqlite3.connect(LIBRARY / "Library_cache6.db") as db:
    db.execute("CREATE TABLE 'Library_roms' (id INTEGER PRIMARY KEY AUTOINCREMENT,disp TEXT NOT "
               "NULL,path TEXT NOT NULL,imgpath TEXT NOT NULL,type INTEGER DEFAULT 0,ppath TEXT "
               "NOT NULL,pinyin TEXT NOT NULL,cpinyin TEXT NOT NULL)")
    db.execute("CREATE INDEX browse ON 'Library_roms' (ppath,type DESC,disp COLLATE NOCASE)")
    db.executemany("INSERT INTO Library_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) "
                   "VALUES (?,?,'',0,'.','','')",
                   [("Beta", "/mnt/SDCARD/Emu/SFC/launch.sh:Beta.sfc"),
                    ("Alpha", "/mnt/SDCARD/Emu/GBA/launch.sh:" + ALPHA),
                    ("Alpha 2", "/mnt/SDCARD/Emu/GBA2/launch.sh:" + ALPHA)])
RECENT = SD / "Roms/recentlist.json"


def library():
    return {entry.name: hashlib.sha256(entry.read_bytes()).hexdigest()
            for entry in LIBRARY.iterdir()}


def run(actions, system="All games", fresh=True):
    if fresh:
        for entry in HANDOFF.iterdir():
            entry.unlink()
    unlink_if_exists(RECENT)
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(ONION_THEME),
               "--input", actions, "--snapshot", str(OUT / "shot.bmp"), "--handoff-dir",
               str(HANDOFF)]
    if system:
        command[1:1] = ["--system", system]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    unlink_if_exists(SD / "appconfigs/romwinidx.json")
    path = HANDOFF / "cmd_to_run.sh"
    return path.read_text() if path.exists() else None


before = library()
# A and Y launch each game with its own console's launcher, A to Z.
for key in "AY":
    command = run(key)
    assert f'"/mnt/SDCARD/Emu/GBA/launch.sh" "{ALPHA}"' in command, command
    recent = json.loads(RECENT.read_text().splitlines()[0])
    assert recent["rompath"] == ALPHA and recent["launch"] == "/mnt/SDCARD/Emu/GBA/launch.sh"
command = run("DDA")
assert '"/mnt/SDCARD/Emu/SFC/launch.sh" "/mnt/SDCARD/Roms/SFC/Beta.sfc"' in command, command
# The game popup holds Start and Favorite only: two Downs come back to
# Start, where Delete ROM was the third row.
assert run("SDDE") is not None, "The popup offered more than Start and Favorite"
# Refresh all roms (the grid popup's first row) removes the other consoles'
# caches and leaves the collection's database as it is.
run("ERE", system=None)
assert (SD / "Roms/GBA/GBA_cache6.db").exists()
run("ESE", system=None)
assert not (SD / "Roms/GBA/GBA_cache6.db").exists() and library() == before
# The same ROM under two consoles: the return selects the game launched,
# by its launcher, after a row was added ahead of both.
assert "Emu/GBA2/launch.sh" in run("DA")
(HANDOFF / "cmd_to_run.sh").unlink()
with sqlite3.connect(LIBRARY / "Library_cache6.db") as db:
    db.execute("INSERT INTO Library_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) "
               "VALUES ('Aardvark','/mnt/SDCARD/Emu/GBA/launch.sh:Aardvark.gba','',0,'.','','')")
run("", system=None, fresh=False)
returned = (OUT / "shot.bmp").read_bytes()
run("DD")
assert returned == (OUT / "shot.bmp").read_bytes(), "The return selected the other console's game"
with sqlite3.connect(LIBRARY / "Library_cache6.db") as db:
    db.execute("DELETE FROM Library_roms WHERE disp = 'Aardvark'")
print("External databases launch with each game's console and stay as they are")
