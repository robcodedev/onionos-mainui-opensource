# SPDX-License-Identifier: GPL-3.0-only
"""A MainUI started again (after the Game Switcher, say) opens Games and Expert
on the console last selected in each, which it keeps in the runtime folder by
config file, not by row; a console that is gone gives the first one.

Without a return of its own or a state.json from Onion, it also opens the
screen last shown: Home, a section, or the remembered console's ROM list, at
its first entry. A launch's return and a startup tab from Onion come first."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
TOP = Path(tempfile.mkdtemp(prefix="console-position-", dir=BUILD))
SD, RUNTIME = TOP / "sd", TOP / "runtime"
FILE = RUNTIME / "console-position.json"
UI = os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev"))
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(
    json.dumps({"menu": dict(games=True, expert=True, apps=True, settings=True)}))
for root in ("Emu", "RApp"):
    for i in range(12):
        (SD / root / f"C{i:02}").mkdir(parents=True)
        (SD / root / f"C{i:02}/config.json").write_text(json.dumps(dict(
            label=f"Console {i:02}", rompath=f"../../Roms/C{i:02}", launch="launch.sh",
            extlist="nes")))
    # Two emulators for one ROM folder, listed right after Console 00.
    for name in ("A", "B"):
        (SD / root / f"Shared{name}").mkdir(parents=True)
        (SD / root / f"Shared{name}/config.json").write_text(json.dumps(dict(
            label=f"Console 00 {name}", rompath="../../Roms/C00", launch="launch.sh",
            extlist="nes")))
for i in range(12):
    (SD / f"Roms/C{i:02}").mkdir(parents=True, exist_ok=True)
    (SD / f"Roms/C{i:02}/Game.nes").write_bytes(b"rom")
RUNTIME.mkdir()


def shot(actions, remember=True, screen=False, positions=False):
    """screen: the screen last shown opens again; without it, each start is on
    Home, as the checks of the remembered consoles expect."""
    out = TOP / f"{actions}{remember}{screen}.bmp"
    options = ["--handoff-dir", str(RUNTIME)] if remember else []
    if remember and not screen and FILE.exists():
        try:
            kept = json.loads(FILE.read_text())
        except ValueError:
            kept = None
        if isinstance(kept, dict):
            kept.pop("active", None)
            kept.pop("rom_list", None)
            FILE.write_text(json.dumps(kept))
    subprocess.run([UI, "--sd-root", str(SD), "--theme", str(ONION_THEME), "--input", actions,
                    "--snapshot", str(out), *options], cwd=ROOT, check=True, timeout=30,
                   capture_output=True)
    if not positions:
        (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    return out.read_bytes()


def remembered():
    return json.loads(FILE.read_text())


# Home is Games, Expert, Apps, Settings; Games and Expert are 4x2 / 3x3 grids.
first_games, first_expert = shot("E", False), shot("RE", False)
games, expert = shot("EDDDR", False), shot("REDDR", False)
assert games != first_games and expert != first_expert
assert shot("EDDDR") == games
assert remembered() == {"games": str(SD / "Emu/C11/config.json"), "active": "games",
                        "rom_list": False}
assert shot("E") == games                 # started again: the same console
assert shot("REDDR") == expert            # Expert has its own
assert shot("RE") == expert and shot("E") == games
assert set(remembered()) == {"games", "expert", "active", "rom_list"}
assert shot("EBREBLE") == games           # by way of Expert, as before
# Entering a console's ROM list leaves it remembered, and a new start opens
# the console again, not its ROM list.
assert shot("EEBBE") == games and shot("E") == games
# With nothing remembered, the first console.
FILE.unlink()
assert shot("E") == first_games
# Of two emulators sharing a ROM folder, the selected one: by its config file.
shared = shot("ERR", False)
assert shot("ERR") == shared and shot("E") == shared
# A console no longer there, or a damaged file: the first console.
FILE.write_text(json.dumps({"games": str(SD / "Emu/Gone/config.json")}))
assert shot("E") == first_games
FILE.write_text("{")
assert shot("E") == first_games and shot("RE") == first_expert

# The screen last shown. Home is Games, Expert, Apps, Settings.
FILE.unlink()
home, apps, settings = shot("", False), shot("RRE", False), shot("RRRE", False)
grid, expert_grid = shot("ED", False), shot("RED", False)
assert shot("ED") == grid and remembered()["active"] == "games"
assert not remembered()["rom_list"]
assert shot("", screen=True) == grid                    # the grid, on the same console
assert shot("RED") == expert_grid and shot("", screen=True) == expert_grid
assert shot("RRE") == apps and remembered()["active"] == "apps"
assert shot("", screen=True) == apps
assert shot("RRRE") == settings and remembered()["active"] == "settings"
assert shot("", screen=True) == settings
assert shot("EB") == home and remembered()["active"] == "home"
assert shot("", screen=True) == home
# A console's ROM list opens again at its first entry, not at the place kept
# for it, which opening it from the grid gives.
for i in range(30):
    (SD / f"Roms/C02/Game {i:02}.nes").write_bytes(b"rom")
top, kept = shot("EDE", False), shot("EDE" + "D" * 12, False)
assert top != kept
# Games now opens on that console: E and E open its ROM list.
shot("EE" + "D" * 12 + "A", positions=True)             # a launch keeps the place
for name in ("mainui-return.json", "cmd_to_run.sh", "state.json"):
    (RUNTIME / name).unlink(missing_ok=True)            # left from GameSwitcher
assert remembered()["active"] == "games" and remembered()["rom_list"]
assert shot("", screen=True, positions=True) == top
assert remembered()["rom_list"]                         # shown, so kept
assert shot("E", positions=True) == grid and shot("EE", positions=True) == kept
# Search's results in a ROM list are in that list: its first entry again.
# Expert has its own ROM lists.
expert_top = shot("REDE", False)
assert shot("REE") == expert_top and remembered() == {
    **remembered(), "active": "expert", "rom_list": True}
assert shot("", screen=True) == expert_top
# A nested folder opens as its console's ROM list.
(SD / "Roms/C02/Folder").mkdir()
(SD / "Roms/C02/Folder/Inner.nes").write_bytes(b"rom")
(SD / "Roms/C02/C02_cache6.db").unlink()                # listed again with the folder
top = shot("EDE", False)
assert shot("EEE") != top and remembered()["rom_list"]
assert shot("", screen=True) == top
# A list still opening when MainUI stops is not shown yet: the grid.
shot("EEC")
assert not remembered()["rom_list"] and shot("", screen=True) == grid
# The console gone: its section's grid, on the first console, no ROM list.
shot("EE")
FILE.write_text(json.dumps({**remembered(), "games": str(SD / "Emu/Gone/config.json")}))
assert shot("", screen=True) == first_games
# A section no longer on the main menu, an unknown screen, a damaged file:
# Home.
shot("RRE")
menu = SD / ".tmp_update/config/main-menu.json"
menu.write_text(json.dumps({"menu": dict(games=True, expert=True, settings=True)}))
assert shot("", screen=True) != apps and remembered()["active"] == "home"
menu.write_text(json.dumps({"menu": dict(games=True, expert=True, apps=True, settings=True)}))
FILE.write_text(json.dumps({"active": "elsewhere", "rom_list": True}))
assert shot("", screen=True) == home
FILE.write_text("{")
assert shot("", screen=True) == home
# A launch's return and a startup tab from Onion come first.
shot("RRE")
(RUNTIME / "state.json").write_text(json.dumps({"list": [
    {"title": 157, "type": 0, "currpos": 0, "pagestart": 0, "pageend": 3},
    {"title": 0, "type": 16, "currpos": 0, "pagestart": 0, "pageend": 5}]}))
assert shot("", screen=True) == shot("RE", False) and remembered()["active"] == "expert"
FILE.write_text(json.dumps({"games": str(SD / "Emu/C02/config.json")}))
kept = shot("EDE" + "D" * 12, False)                    # now with the folder
shot("EE" + "D" * 12 + "A", positions=True)
assert (RUNTIME / "mainui-return.json").exists()
(RUNTIME / "cmd_to_run.sh").unlink()                    # the game has run
FILE.write_text(json.dumps({**remembered(), "active": "apps", "rom_list": False}))
assert shot("", screen=True) == kept
(SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
# Favorites and Recents open at their top.
menu.write_text(json.dumps({"menu": dict(recents=True, favorites=True, games=True,
                                         expert=True, apps=True, settings=True)}))
(SD / "Roms/favourite.json").write_text("".join(json.dumps({
    "label": f"Favorite {i:02}", "rompath": str(SD / f"Roms/C02/Game {i:02}.nes"),
    "imgpath": "", "launch": str(SD / "Emu/C02/launch.sh"), "type": 5}) + "\n"
    for i in range(12)))
favorites = shot("RE", False)
assert shot("RE" + "D" * 9) != favorites and remembered()["active"] == "favorites"
assert shot("", screen=True) == favorites
recents = shot("E", False)
assert shot("E") == recents and remembered()["active"] == "recents"
assert shot("", screen=True) == recents
print("Games and Expert open on the console last selected in each after a restart, "
      "and a restart opens the screen last shown")
