# SPDX-License-Identifier: GPL-3.0-only
"""A console's "order" in its config.json, a whole number from 0, puts it
before consoles without one, lowest first; equal orders and the consoles
without one keep the usual order by name. Anything else is no order, and the
console is still listed. Search and game collections are ordered like any
console, hide still hides, and Games and Expert are ordered on their own.
A MainUI started again opens on the console last selected, wherever the new
order puts it; ROM lists are not reordered. Apps are ordered as consoles
are, whatever order their folders come in; .tmp_update/config/.appsort
changes nothing, and a return from an app finds it where the new order puts
it."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
TOP = Path(tempfile.mkdtemp(prefix="console-order-", dir=BUILD))
SD, RUNTIME = TOP / "sd", TOP / "runtime"
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(
    json.dumps({"menu": dict(games=True, expert=True)}))
RUNTIME.mkdir()
CONSOLES = {"SEARCH": " Search ", "ALL": "All games", "SFC": "SNES", "ARCADE": "Arcade",
            "GB": "Game Boy", "PS": "PlayStation", "GBC": "Game Boy Color"}


def emu(folder, label, **keys):
    (SD / "Emu" / folder).mkdir(parents=True, exist_ok=True)
    rompath = {"SEARCH": "../../App/Search/data", "ALL": "../../App/Games/Library"}.get(
        folder, f"../../Roms/{folder}")
    config = dict(label=label, rompath=rompath, launch="launch.sh", extlist="zip")
    config.update(keys)
    if folder == "ALL":
        config["externalcache"] = 1
    (SD / "Emu" / folder / "config.json").write_text(json.dumps(config))
    Path(SD, rompath.replace("../../", "")).mkdir(parents=True, exist_ok=True)


def rapp(folder, label, **keys):
    (SD / "RApp" / folder).mkdir(parents=True, exist_ok=True)
    (SD / "RApp" / folder / "config.json").write_text(json.dumps(dict(
        label=label, rompath=f"../../Roms/{folder}", launch="launch.sh", extlist="zip",
        **keys)))
    (SD / "Roms" / folder).mkdir(parents=True, exist_ok=True)


def consoles(orders, hidden=()):
    shutil.rmtree(SD / "Emu", ignore_errors=True)
    for folder, label in CONSOLES.items():
        keys = {"order": orders[folder]} if folder in orders else {}
        if folder in hidden:
            keys["hide"] = 1
        emu(folder, label, **keys)


def listed(section="games"):
    out = subprocess.run([str(BUILD / "fixture-catalog"), str(SD), "order"], cwd=ROOT,
                         check=True, timeout=30, capture_output=True, text=True).stdout
    return [line.split(":", 1)[1] for line in out.splitlines()
            if line.startswith(section + ":")]


BY_NAME = [" Search ", "All games", "Arcade", "Game Boy", "Game Boy Color", "PlayStation",
           "SNES"]
# No order anywhere: by name, as before, space-padded Search first.
consoles({})
assert listed() == BY_NAME, listed()
# Ordered first, lowest first, then the rest by name.
consoles({"SEARCH": 10, "ALL": 20, "SFC": 30})
assert listed() == [" Search ", "All games", "SNES", "Arcade", "Game Boy", "Game Boy Color",
                    "PlayStation"], listed()
# Zero is an order; equal orders fall back to the name.
consoles({"PS": 0, "GB": 5, "ARCADE": 5})
assert listed()[:3] == ["PlayStation", "Arcade", "Game Boy"], listed()
# Search and the collection go wherever their numbers put them.
consoles({"SFC": 10, "GB": 20, "ALL": 30, "PS": 40, "SEARCH": 50, "ARCADE": 60, "GBC": 70})
assert listed() == ["SNES", "Game Boy", "All games", "PlayStation", " Search ", "Arcade",
                    "Game Boy Color"], listed()
# Not a whole number from 0 to 268435454: no order, and the console is listed.
for bad in (-1, 1.5, "5", True, None, 2 ** 28 - 1, 2 ** 31, 1e12, [], {}):
    consoles({"SFC": bad, "GB": 3})
    assert listed() == ["Game Boy"] + [x for x in BY_NAME if x != "Game Boy"], (bad, listed())
consoles({"SFC": 2 ** 28 - 2, "GB": 3})
assert listed()[:2] == ["Game Boy", "SNES"], listed()
# hide still hides; shown again, the console takes its place.
consoles({"SEARCH": 10, "GBC": 15, "ALL": 20}, hidden={"GBC"})
assert "Game Boy Color" not in listed() and listed()[:2] == [" Search ", "All games"]
consoles({"SEARCH": 10, "GBC": 15, "ALL": 20})
assert listed()[:3] == [" Search ", "Game Boy Color", "All games"], listed()
# Expert has its own orders.
for folder, label, keys in (("X1", "Xa", {}), ("X2", "Xb", {"order": 1}),
                            ("X3", "Xc", {"order": 0})):
    rapp(folder, label, **keys)
assert listed("expert") == ["Xc", "Xb", "Xa"], listed("expert")


def apps(orders):
    """Folders a to e, labelled in the other direction, so neither the order
    their folders come in nor their names alone give the order checked."""
    shutil.rmtree(SD / "App", ignore_errors=True)
    for folder, label in zip("abcde", ("Echo", "Delta", "Charlie", "Bravo", "Alpha")):
        (SD / "App" / folder).mkdir(parents=True)
        config = dict(label=label, launch="launch.sh")
        if label in orders:
            config["order"] = orders[label]
        (SD / "App" / folder / "config.json").write_text(json.dumps(config))


# Apps: by name without any order, then by their orders, as consoles.
apps({})
assert listed("apps") == ["Alpha", "Bravo", "Charlie", "Delta", "Echo"], listed("apps")
apps({"Echo": 1, "Charlie": 0, "Delta": 1, "Bravo": -1})
assert listed("apps") == ["Charlie", "Delta", "Echo", "Alpha", "Bravo"], listed("apps")
# .appsort no longer means anything.
(SD / ".tmp_update/config/.appsort").touch()
assert listed("apps") == ["Charlie", "Delta", "Echo", "Alpha", "Bravo"], listed("apps")
(SD / ".tmp_update/config/.appsort").unlink()


def shot(actions, remember=True):
    out = TOP / "shot.bmp"
    options = ["--handoff-dir", str(RUNTIME)] if remember else []
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                    str(ONION_THEME), "--input", actions, "--snapshot", str(out), *options],
                   cwd=ROOT, check=True, timeout=30, capture_output=True)
    return out.read_bytes()


def keep_console_only():
    """Each start on Home, as case_console_position.py does."""
    state = RUNTIME / "console-position.json"
    if state.exists():
        kept = json.loads(state.read_text())
        kept.pop("active", None)
        kept.pop("rom_list", None)
        state.write_text(json.dumps(kept))


# The grid in the configured order; the carousel and list use the same list.
consoles({"PS": 1})
grid = shot("E", remember=False)
consoles({})
assert grid != shot("E", remember=False)
# The console last selected is kept across a change of order: PlayStation,
# sixth by name, is selected, then ordered third.
for path in RUNTIME.iterdir():
    path.unlink()
consoles({})
shot("ERRRRRB")
keep_console_only()
consoles({"SFC": 1, "GB": 2, "PS": 3})
assert shot("E") == shot("ERR", remember=False), "The selected console was lost"
consoles({})
keep_console_only()
assert shot("E") == shot("ERRRRR", remember=False), "The selected console was lost"
# An app launched, then ordered first: the return selects it there, and A
# launches it again.
(SD / ".tmp_update/config/main-menu.json").write_text(
    json.dumps({"menu": dict(apps=True)}))
for path in RUNTIME.iterdir():
    path.unlink()
apps({})
shot("EDDA")
launch = (RUNTIME / "cmd_to_run.sh").read_text()
assert "/App/c/launch.sh" in launch, launch
(RUNTIME / "cmd_to_run.sh").unlink()
apps({"Echo": 0, "Charlie": 1})
shot("A")
assert "/App/c/launch.sh" in (RUNTIME / "cmd_to_run.sh").read_text()
print("Consoles and apps in their configured order; the rest by name, as before")
