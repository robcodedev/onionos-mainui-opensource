# SPDX-License-Identifier: GPL-3.0-only
"""list.selectedcolor colors the selected row's text in every list drawn with
the selection bar: a game list, a long title while it scrolls, Settings and
its pages with the selected value, the context menu, Change language and
Apps as a list. Other rows keep list.color. Missing, invalid or the same as
list.color, everything is as before; the profile's config.json can set it."""
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import tempfile
import time
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="selected-color-", dir=BUILD))
SD = OUT / "sd"
CONFIG = SD / ".tmp_update/config"
for directory in ("Emu/FC", "Roms/FC", ".tmp_update/config", "App/Tool", "App/Other"):
    (SD / directory).mkdir(parents=True)
(SD / "Emu/FC/config.json").write_text(json.dumps(dict(
    label="NES", rompath="../../Roms/FC", launch="launch.sh", extlist="nes")))
for name in ("Alpha with a title long enough to scroll past the right edge", "Beta", "Gamma"):
    (SD / "Roms/FC" / (name + ".nes")).write_bytes(b"rom")
(SD / "App/Tool/config.json").write_text(json.dumps(dict(
    label="Tool", launch="launch.sh", description="A tool for things")))
(SD / "App/Other/config.json").write_text(json.dumps(dict(
    label="Utility", launch="launch.sh", description="Another tool")))
CONFIG.joinpath("main-menu.json").write_text(json.dumps(
    {"menu": {"settings": True}, "settings": ["brightness", "sound", "display", "language",
                                              "about"]}))
(SD / "system.json").write_text('{"brightness":7,"vol":10,"language":"en.lang"}')
PROFILE = SD / "Saves/CurrentProfile/theme"
THEME = OUT / "theme"
shutil.copytree(ONION_THEME, THEME, symlinks=True)
BASE = json.loads((ONION_THEME / "config.json").read_text())
LIST = (255, 255, 255)
SEL = (0, 255, 255)


def screen(actions="", theme_list=None, profile_list=None, system=None, elapsed=None,
           apps=False):
    config = json.loads(json.dumps(BASE))
    config.setdefault("list", {}).update(theme_list or {})
    (THEME / "config.json").write_text(json.dumps(config))
    if (PROFILE / "config.json").exists():
        (PROFILE / "config.json").unlink()
    if profile_list is not None:
        PROFILE.mkdir(parents=True, exist_ok=True)
        (PROFILE / "config.json").write_text(json.dumps({"list": profile_list}))
    target = OUT / "shot.bmp"
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(THEME),
               "--fallback", str(ONION_THEME), "--snapshot", str(target)]
    if system:
        command += ["--system", system]
    if elapsed is not None:
        command += ["--elapsed", str(elapsed)]
    if actions:
        command += ["--input", actions]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB")


def colors(image, top, height=60, x0=0, x1=640):
    return {image.getpixel((x, y)) for x in range(x0, x1) for y in range(top + 3, top + height - 3)}


# A game list: the selected row's title in the selected color, the others
# in list.color, wherever the selection moves.
for keys, selected in (("", 0), ("D", 1)):
    image = screen(keys, {"selectedcolor": "#00FFFF"}, system="NES")
    for row in range(3):
        found = colors(image, 60 + row * 60, x1=560)
        assert (SEL in found) == (row == selected), (keys, row)
        assert (LIST in found) == (row != selected), (keys, row)
# The long title scrolling: still in it.
(CONFIG / ".romListTitleScroll").write_text("100,200")
scrolled = screen("", {"selectedcolor": "#00FFFF"}, system="NES", elapsed=2000)
assert SEL in colors(scrolled, 60, x1=560) and LIST not in colors(scrolled, 60, x1=560)
assert scrolled.tobytes() != screen("", {"selectedcolor": "#00FFFF"}, system="NES",
                                    elapsed=0).tobytes()

# Missing, invalid or list.color itself: as before, byte for byte.
for keys, system in (("", "NES"), ("E", None), ("EDDE", None), ("S", "NES")):
    before = screen(keys, system=system, elapsed=2000).tobytes()
    for value in ("red", "#00FFF", "#00FFFG", "#FFFFFF", 7):
        assert screen(keys, {"selectedcolor": value}, system=system,
                      elapsed=2000).tobytes() == before, (keys, value)
(CONFIG / ".romListTitleScroll").unlink()

# Settings, its pages (Display, About) and Change language: one row, the
# selected one, in the selected color, without list.color right of the
# icons; the others in list.color. The Settings rows start at y 60, a
# page's at 62.
def one_selected_row(image, top, x0=80):
    rows = [colors(image, top + i * 60, x0=x0) for i in range(6)]
    marked = [i for i, found in enumerate(rows) if SEL in found]
    assert len(marked) == 1, marked
    assert LIST not in rows[marked[0]]
    assert any(LIST in found for i, found in enumerate(rows) if i != marked[0])
    return marked[0]


for keys, top in (("E", 60), ("EDDE", 62), ("EDDDDE", 62), ("EDDDE", 62)):
    one_selected_row(screen(keys, {"selectedcolor": "#00FFFF"}), top, 80 if keys == "E" else 0)
# The selected value, right of its label.
image = screen("E", {"selectedcolor": "#00FFFF"})
assert SEL in colors(image, 60, x0=376, x1=576)
# The context menu over a game list: its selected row, at the top.
image = screen("S", {"selectedcolor": "#00FFFF"}, system="NES")
assert SEL in colors(image, 0, x1=400) and SEL not in colors(image, 60, x1=400)
# Apps as a list: the selected app's name and description, the other
# app's in list.color and grid.color.
menu = CONFIG.joinpath("main-menu.json").read_text()
CONFIG.joinpath("main-menu.json").write_text(json.dumps({"menu": {"apps": True}}))
image = screen("E", {"selectedcolor": "#00FFFF"})
assert SEL in colors(image, 62, height=90, x0=0, x1=600)
assert LIST not in colors(image, 62, height=90, x0=0, x1=600)
assert SEL not in colors(image, 152, height=90, x0=0, x1=600)
assert LIST in colors(image, 152, height=90, x0=0, x1=600)
assert screen("E", {"selectedcolor": "red"}).tobytes() == screen("E").tobytes()
CONFIG.joinpath("main-menu.json").write_text(menu)

# The profile's config.json sets it too, over the theme's.
image = screen("D", None, {"selectedcolor": "#00FFFF"}, system="NES")
assert SEL in colors(image, 120, x1=560) and SEL not in colors(image, 60, x1=560)
image = screen("D", {"selectedcolor": "#00FFFF"}, {"selectedcolor": "#FFFFFF"}, system="NES")
assert SEL not in colors(image, 120, x1=560)

# Live: the long title scrolling redraws only its row, in the selected
# color, alike in full and in part. The theme's own, without the profile's.
(PROFILE / "config.json").unlink(missing_ok=True)
config = json.loads(json.dumps(BASE))
config.setdefault("list", {})["selectedcolor"] = "#00FFFF"
(THEME / "config.json").write_text(json.dumps(config))
(CONFIG / ".romListTitleScroll").write_text("100,200")
handoff = OUT / "handoff"
handoff.mkdir()
process = subprocess.Popen([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                            str(THEME), "--fallback", str(ONION_THEME), "--system", "NES",
                            "--handoff-dir", str(handoff)], cwd=ROOT,
                           env=dict(os.environ, MAINUI_VERIFY_PARTIAL="1"),
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
try:
    time.sleep(2.5)
finally:
    process.send_signal(signal.SIGTERM)
    log, errors = process.communicate(timeout=10)
assert process.returncode == 0 and "differs" not in errors, errors[-2000:]
assert int(re.search(r"verified-partial (\d+)", log).group(1)) > 0, log[-1000:]
print("list.selectedcolor colors the selected row's text; missing or invalid, as before")
