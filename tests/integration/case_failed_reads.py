# SPDX-License-Identifier: GPL-3.0-only
"""A failed read of another cache window, for an L letter jump or for Up in
Game Info, stays that action's: the game selected stays, and A launches it.
Seventy games, the last one's cache row unreadable (an empty path), so the
window past the first 64 rows cannot be read; the first game's L reads it
round the top, as does Up from it in Game Info. A read that fails once and
then reads leaves Game Info and the list on the same game."""
import json
import os
from pathlib import Path
import sqlite3
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="failed-reads-", dir=BUILD))


def make(name, bad):
    """Seventy games; with bad, the last one's cache row unreadable."""
    sd = OUT / name
    (sd / "handoff").mkdir(parents=True)
    emu, roms = sd / "Emu/FC", sd / "Roms/FC"
    emu.mkdir(parents=True)
    roms.mkdir(parents=True)
    (emu / "config.json").write_text(json.dumps(dict(
        label="Alpha", rompath="../../Roms/FC", extlist="nes", launch="launch.sh")))
    (emu / "launch.sh").write_text("#!/bin/sh\n")
    (emu / "launch.sh").chmod(0o755)
    for i in range(70):
        (roms / f"x{i:03}.nes").write_bytes(b"rom")
    with sqlite3.connect(roms / "FC_cache6.db") as db:
        db.execute("CREATE TABLE FC_roms (id INTEGER PRIMARY KEY, disp TEXT NOT NULL, "
                   "path TEXT NOT NULL, imgpath TEXT NOT NULL, type INTEGER DEFAULT 0, "
                   "ppath TEXT NOT NULL, pinyin TEXT NOT NULL, cpinyin TEXT NOT NULL)")
        db.executemany("INSERT INTO FC_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) "
                       "VALUES (?,?,'',0,'.','','')",
                       [(f"Game {i:03}", "" if bad and i == 69
                         else f"/mnt/SDCARD/Roms/FC/x{i:03}.nes") for i in range(70)])
    db.close()
    return sd


SD = make("bad", True)
TRANSIENT = make("transient", False)
# The first read of the window past the first 64 rows fails, as a lock held
# a moment too long would, and the next reads (tests/sqlite_ioerr.c).
libraries = subprocess.run(["ldd", str(BUILD / "MainUI-dev")], check=True, capture_output=True,
                           text=True)
asan = next((line.split("=>", 1)[1].split()[0] for line in libraries.stdout.splitlines()
             if "libasan.so" in line), "")
ONCE = dict(os.environ, MAINUI_TEST_IOERR_ONCE="1", LD_PRELOAD=" ".join(filter(
    None, (asan, os.environ.get("LD_PRELOAD"), str(BUILD / "sqlite-ioerr.so")))))


def launched(actions, sd=SD, env=None):
    """The ROM A launched after actions from the console's first game, or
    None when it launched nothing."""
    handoff = sd / "handoff"
    command = handoff / "cmd_to_run.sh"
    for leftover in handoff.iterdir():
        leftover.unlink()
    (sd / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(sd), "--theme",
                    str(ONION_THEME), "--systems", "--handoff-dir", str(handoff), "--snapshot",
                    str(sd / "shot.bmp"), "--input", "A" + actions + "A"],
                   cwd=ROOT, check=True, timeout=30, capture_output=True, env=env)
    if not command.exists():
        return None
    text = command.read_text(encoding="utf-8", errors="replace")
    return next((f"x{i:03}.nes" for i in range(70) if f"x{i:03}.nes" in text), "?")


assert launched("") == "x000.nes"
# L from the first game reads round the top into the window it cannot read:
# the jump stops, and A launches the first game.
assert launched("1") == "x000.nes", "A after a failed letter jump"
# Game Info, Up round the top into that window: it stays on the first game,
# not skipping to game 64 as past a folder; B, then A launches it.
assert launched("RUB") == "x000.nes", "A after a failed Up in Game Info"
# Down from it still moves to the next game there.
assert launched("RDB") == "x001.nes"
# Visiting the unreadable page itself, Up round the top, still reports it
# and goes to recovery, as before.
(SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
visit = subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                        str(ONION_THEME), "--systems", "--snapshot", str(SD / "shot.bmp"),
                        "--input", "AU"], cwd=ROOT, check=True, timeout=30, capture_output=True,
                       text=True)
assert "Cannot read cache page" in visit.stderr, visit.stderr[-2000:]
# Up in Game Info round the top when the last window's first read fails and
# the next reads: Game Info shows the last game, and the list follows it, so
# A there, and A after B, launch it, not the first.
assert launched("RU", TRANSIENT, ONCE) == "x069.nes", "A in Game Info after a read retried"
assert launched("RUB", TRANSIENT, ONCE) == "x069.nes", "A after B after a read retried"
assert launched("RU", TRANSIENT) == "x069.nes"
print("a failed letter jump or Game Info move keeps A launching the game selected")
