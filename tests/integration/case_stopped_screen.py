# SPDX-License-Identifier: GPL-3.0-only
"""Stopped by SIGTERM (keymon, for its GameSwitcher or a shortcut, once it
stops MainUI so), MainUI saves the screen it is on as a launch saves it, and
its next start opens that screen as a return from a game does: the row in a
ROM list or a folder of it, Favorites, Recents and Apps. Onion's state.json
and MainUI's own return come first; a damaged file, or none (keymon's
SIGKILL), leaves the screen last shown, as before."""
import json
import os
from pathlib import Path
import signal
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
UI = os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev"))
TOP = Path(tempfile.mkdtemp(prefix="stopped-screen-", dir=BUILD))
SD, HANDOFF = TOP / "sd", TOP / "handoff"
HANDOFF.mkdir()
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps({"menu": dict(
    recents=True, favorites=True, games=True, expert=False, apps=True, settings=False)}))
for i in range(3):
    (SD / f"Emu/C{i}").mkdir(parents=True)
    (SD / f"Emu/C{i}/config.json").write_text(json.dumps(dict(
        label=f"Console {i}", rompath=f"../../Roms/C{i}", launch="launch.sh", extlist="nes")))
    (SD / f"Emu/C{i}/launch.sh").write_text("#!/bin/sh\n")
    (SD / f"Roms/C{i}").mkdir(parents=True)
for n in range(14):
    (SD / f"Roms/C0/Game {n:02}.nes").write_bytes(b"rom")
(SD / "Roms/C0/Sub").mkdir()
for n in range(5):
    (SD / f"Roms/C0/Sub/Deep {n}.nes").write_bytes(b"rom")


def record(n):
    return dict(label=f"Game {n:02}", rompath=f"/mnt/SDCARD/Roms/C0/Game {n:02}.nes",
                launch="/mnt/SDCARD/Emu/C0/launch.sh", type=5)


(SD / "Roms/favourite.json").write_text("".join(json.dumps(record(n)) + "\n" for n in range(6)))
(SD / "Roms/recentlist.json").write_text("".join(json.dumps(record(n)) + "\n"
                                                for n in range(6, 12)))
for n in range(6):
    (SD / f"App/A{n}").mkdir(parents=True)
    (SD / f"App/A{n}/config.json").write_text(json.dumps(dict(label=f"App {n}",
                                                              launch="launch.sh")))
    (SD / f"App/A{n}/launch.sh").write_text("#!/bin/sh\n")
SCREEN, POSITIONS = HANDOFF / "mainui-screen.json", SD / "appconfigs/romwinidx.json"
count = 0


def shot(keys, *options):
    """A fresh run, no handoff folder: the screen keys lead to."""
    global count
    count += 1
    out = TOP / f"shot-{count}.bmp"
    arguments = ["--input", keys] if keys else []
    subprocess.run([UI, "--sd-root", str(SD), "--theme", str(ONION_THEME), *arguments,
                    "--snapshot", str(out), *options], cwd=ROOT, check=True, timeout=30,
                   capture_output=True)
    POSITIONS.unlink(missing_ok=True)
    return out.read_bytes()


def stop(keys, *options):
    """Keys from Home, then SIGTERM, as keymon would stop MainUI: the screen
    saved. Without the screen last shown, so the keys start on Home."""
    (HANDOFF / "console-position.json").unlink(missing_ok=True)
    process = subprocess.Popen([UI, "--sd-root", str(SD), "--theme", str(ONION_THEME),
                                "--handoff-dir", str(HANDOFF), "--input", keys, *options],
                               cwd=ROOT,
                               stderr=subprocess.PIPE, text=True)
    for line in process.stderr:
        if line.startswith("[input] done"):
            break
    process.send_signal(signal.SIGTERM)
    log = process.communicate(timeout=30)[1]
    assert process.returncode == 0, log
    assert "[return] stopped: the screen is saved" in log, log
    assert SCREEN.is_file()
    POSITIONS.unlink(missing_ok=True)  # the saved screen alone, not stock's list positions


def start():
    """MainUI started again (after the GameSwitcher, say), with the handoff."""
    global count
    count += 1
    out = TOP / f"start-{count}.bmp"
    result = subprocess.run([UI, "--sd-root", str(SD), "--theme", str(ONION_THEME),
                             "--handoff-dir", str(HANDOFF), "--snapshot", str(out)], cwd=ROOT,
                            capture_output=True, text=True, timeout=30)
    assert result.returncode == 0, result.stderr
    assert not SCREEN.exists()  # taken at every start
    POSITIONS.unlink(missing_ok=True)
    return out.read_bytes(), result.stderr


# Home: Recents, Favorites, Games, Apps. The exact screen and row comes back:
# a ROM list scrolled down, a folder in it, Favorites, Recents, Apps, Home.
for keys in ("RRE" + "E" + "D" * 11,  # Games -> Console 0, Game 10
             "RRE" + "E" + "E" + "DDD",  # Console 0 -> Sub, Deep 2
             "RE" + "DDDD",  # Favorites, Game 04
             "E" + "DDD",  # Recents, Game 09
             "RRRE" + "RD",  # Apps, App 5
             "RR"):  # Home, Games selected
    stop(keys)
    shown, log = start()
    assert "[return] opening the screen MainUI was stopped on" in log, (keys, log)
    assert shown == shot(keys), keys

# Search results within a console, with the row in them.
search = ("RRE" + "E" + "SUUET" + "D", "--text", "1")
stop(*search)
shown, log = start()
assert "[return] opening the screen MainUI was stopped on" in log, log
assert shown == shot(*search) != shot("RRE" + "E"), log

# Onion's state.json comes first (Search's results after X, say): it is
# followed, and the saved screen is still taken, never used later.
stop("RE" + "DD")
(HANDOFF / "state.json").write_text(json.dumps({"list": [
    {"title": 157, "type": 0, "currpos": 0, "pagestart": 0, "pageend": 3},
    {"title": 18, "type": 10, "currpos": 0, "pagestart": 0, "pageend": 5}]}))
shown, log = start()
assert "stopped on" not in log and shown == shot("E")  # Recents, from state.json
# Nothing saved now, as after keymon's SIGKILL: the screen last shown.
shown, log = start()
assert "stopped on" not in log and "[return] opening the screen last shown" in log, log

# MainUI's own return comes first: with both there, the return's screen
# opens, and the saved screen is taken all the same.
subprocess.run([UI, "--sd-root", str(SD), "--theme", str(ONION_THEME), "--handoff-dir",
                str(HANDOFF), "--input", "E" + "DD" + "E", "--snapshot",
                str(TOP / "launch.bmp")], cwd=ROOT, check=True, timeout=30, capture_output=True)
returned = (HANDOFF / "mainui-return.json").read_bytes()  # Recents, Game 08
for name in ("mainui-return.json", "cmd_to_run.sh", "state.json"):  # runtime.sh ran it
    (HANDOFF / name).unlink(missing_ok=True)
(HANDOFF / "mainui-return.json").write_bytes(returned)
alone, log = start()  # the return's screen
stop("RE" + "D")
(HANDOFF / "mainui-return.json").write_bytes(returned)
shown, log = start()
assert "stopped on" not in log and shown == alone, log

# A folder gone since: the nearest one still there, as a return from a game.
stop("RRE" + "E" + "E" + "DD")
for game in (SD / "Roms/C0/Sub").iterdir():
    game.unlink()
(SD / "Roms/C0/Sub").rmdir()
for cache in (SD / "Roms/C0").glob("*cache6.db"):
    cache.unlink()
shown, log = start()
assert "[return] opening the screen MainUI was stopped on" in log, log
assert shown == shot("RRE" + "E"), log  # Console 0's list

# A damaged file: the screen last shown, and the file is moved aside.
stop("RE" + "D")
SCREEN.write_bytes(b"{\0}")
shown, log = start()
assert "stopped on" not in log and "[return] opening the screen last shown" in log, log
assert (HANDOFF / "mainui-screen.json.bad").is_file()
print("A stopped MainUI opens again on the screen and row it was stopped on")
