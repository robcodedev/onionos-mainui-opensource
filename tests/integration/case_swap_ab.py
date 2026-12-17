# SPDX-License-Identifier: GPL-3.0-only
"""With .tmp_update/config/.swapab, the physical B confirms and A cancels in
MainUI's menus: B opens, launches and accepts, A goes back and closes, and
the hints show the B picture beside what confirms and the A picture beside
what cancels, as a theme with the two pictures swapped shows them without
the file. Without it, everything is as before. MainUI never writes it."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="swap-ab-", dir=BUILD))
SD = OUT / "sd"
CONFIG = SD / ".tmp_update/config"
HANDOFF = OUT / "handoff"
for directory in ("Emu/FC", "Roms/FC", ".tmp_update/config"):
    (SD / directory).mkdir(parents=True)
(SD / "Emu/FC/config.json").write_text(json.dumps(dict(
    label="NES", rompath="../../Roms/FC", imgpath="../../Roms/FC/Imgs", launch="launch.sh",
    extlist="nes")))
for name in ("Alpha", "Beta", "Gamma"):
    (SD / "Roms/FC" / (name + ".nes")).write_bytes(b"rom")
# Each run starts from this SD card: a launch leaves Recents and more.
PRISTINE = OUT / "pristine"
shutil.copytree(SD, PRISTINE)
FLAG = CONFIG / ".swapab"
ALT = CONFIG / ".mainuiFooterAltLayout"
settings = {"flag": None, "alt": False}
# The theme with the A and B pictures swapped, and both as modern ones.
SWAPPED = OUT / "swapped"
shutil.copytree(ONION_THEME, SWAPPED, symlinks=True)
for theme in (SWAPPED,):
    a, b = theme / "skin/icon-A-54.png", theme / "skin/icon-B-54.png"
    a_bytes, b_bytes = a.read_bytes(), b.read_bytes()
    a.unlink()
    b.unlink()
    a.write_bytes(b_bytes)
    b.write_bytes(a_bytes)
MODERN, MODERN_SWAPPED = OUT / "modern", OUT / "modern-swapped"
for source, target in ((ONION_THEME, MODERN), (SWAPPED, MODERN_SWAPPED)):
    shutil.copytree(source, target, symlinks=True)
    config = json.loads((source / "config.json").read_text())
    config["dialog"] = {"style": "modern"}
    (target / "config.json").unlink()
    (target / "config.json").write_text(json.dumps(config))


def flag(on, contents=""):
    settings["flag"] = contents if on else None


def run(actions, theme=ONION_THEME, system=True, handoff=False):
    shutil.rmtree(SD)
    shutil.copytree(PRISTINE, SD)
    if settings["flag"] is not None:
        FLAG.write_text(settings["flag"])
    if settings["alt"]:
        ALT.write_text("")
    target = OUT / "shot.bmp"
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(theme),
               "--snapshot", str(target)]
    if system:
        command += ["--system", "NES"]
    if actions:
        command += ["--input", actions]
    shutil.rmtree(HANDOFF, ignore_errors=True)
    if handoff:
        HANDOFF.mkdir()
        command += ["--handoff-dir", str(HANDOFF)]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    with Image.open(target) as image:
        return image.convert("RGB").tobytes()


def launched(actions):
    run(actions, handoff=True)
    path = HANDOFF / "cmd_to_run.sh"
    return path.exists() and "Alpha" in path.read_text()


flag(False)
assert launched("A") and not launched("B")
# Without the file, with the pictures swapped: how the screens should look.
before = {keys: run(keys, SWAPPED) for keys in ("A", "B", "S", "SB")}
# The file's contents do not matter, nor does MainUI write it.
for contents in ("", "0", "1\n"):
    flag(True, contents)
    assert launched("B") and FLAG.read_text() == contents
    assert not launched("A"), contents
# Physical B does what A did, and A what B did, in the list and its context
# menu: B launches, and accepts the menu's row; A goes back, and closes it.
flag(True)
assert run("B") == before["A"] and run("A") == before["B"]
assert run("S") == before["S"]
assert run("SA") == before["SB"]
# Hints, by role, in both footer layouts, at home, in a list and its menu.
for alternative in (False, True):
    settings["alt"] = alternative
    for keys, system in (("", False), ("", True), ("S", True), ("D", True)):
        flag(True)
        swapped = run(keys, system=system)
        flag(False)
        expected = run(keys, SWAPPED, system=system)
        assert swapped == expected, (alternative, keys, system)
        assert swapped != run(keys, system=system), (alternative, keys, system)
settings["alt"] = False
# Delete's confirmation, classic and modern, each box with its button: A
# cancels it, B accepts. Search's keyboard and its hints.
for theme, swapped_theme in ((ONION_THEME, SWAPPED), (MODERN, MODERN_SWAPPED)):
    for physical, as_before in (("SDDB", "SDDA"), ("SDDBA", "SDDAB"), ("SDDBB", "SDDAA"),
                                  ("SDDDB", "SDDDA")):
        flag(True)
        swapped = run(physical, theme)
        flag(False)
        assert swapped == run(as_before, swapped_theme), (theme, physical)
print(".swapab: B confirms and A cancels, and the hints show it")
