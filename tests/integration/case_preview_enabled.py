# SPDX-License-Identifier: GPL-3.0-only
"""preview.json's "enabled": false turns lists' covers off: no cover, no
preview background, beside the rows or behind the footer, whatever else
preview.json sets. A list then looks as one whose games have no covers, with
each Favorite's mark at the right edge, .romListDynamicFavPos or not.
Missing or true, everything is as before. Game Info still shows its cover,
and going back from it leaves none in the list."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="preview-enabled-", dir=BUILD))
SD = OUT / "sd"
CONFIG = SD / ".tmp_update/config"
ROMS = SD / "Roms/FC"
for directory in ("Emu/FC", "Roms/FC/Imgs", ".tmp_update/config"):
    (SD / directory).mkdir(parents=True)
(SD / "Emu/FC/config.json").write_text(json.dumps(dict(
    label="NES", rompath="../../Roms/FC", imgpath="../../Roms/FC/Imgs", launch="launch.sh",
    extlist="nes")))
STYLE = CONFIG / "preview.json"
DYNAMIC = CONFIG / ".romListDynamicFavPos"
COVERS = {"A landscape": ((640, 480), (200, 40, 40)), "B portrait": ((600, 900), (40, 40, 200)),
          "C small": ((200, 200), (40, 200, 40))}
for name, (size, fill) in COVERS.items():
    (ROMS / (name + ".nes")).write_bytes(b"rom")
    Image.new("RGB", size, fill).save(ROMS / "Imgs" / (name + ".png"))
(ROMS / "D without a cover and with a title long enough to run on past any pane.nes"
 ).write_bytes(b"rom")
KEYS = ("", "D", "DD", "DDD")


def style(value):
    STYLE.unlink(missing_ok=True)
    if value is not None:
        STYLE.write_text(json.dumps(value))


def shot(keys=""):
    target = OUT / "shot.bmp"
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(ONION_THEME),
               "--system", "NES", "--elapsed", "0", "--snapshot", str(target)]
    if keys:
        command += ["--input", keys]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB")


def has(image, fill):
    return any(image.getpixel((x, y)) == fill for x in range(0, 640, 2) for y in range(60, 420, 2))


# Favorites on the first and last games, so their marks are drawn too.
(CONFIG / "keymap.json").write_text(json.dumps({"mainui_button_y": "fav"}))
shot("Y")
shot("DDDY")
assert len((SD / "Roms/favourite.json").read_text().splitlines()) == 2

# Missing or true: as always, covers and all.
style(None)
before = {keys: shot(keys).tobytes() for keys in KEYS}
style({"enabled": True})
for keys in KEYS:
    assert shot(keys).tobytes() == before[keys], keys
assert has(Image.frombytes("RGB", (640, 480), before[""]), COVERS["A landscape"][1])

# What false must look like: the same list without covers, the marks at the
# right edge as .romListDynamicFavPos puts them where no cover shows.
style(None)
shutil.move(ROMS / "Imgs", OUT / "Imgs")
DYNAMIC.write_text("")
bare = {keys: shot(keys).tobytes() for keys in KEYS}
DYNAMIC.unlink()
shutil.move(OUT / "Imgs", ROMS / "Imgs")

# False, whatever else is set, with .romListDynamicFavPos or without it.
EVERYTHING = {"enabled": False, "width": 320, "style": "rounded", "opacity": 100,
              "padding": 16, "valign": "top", "selectedontop": True, "clipselection": True}
for dynamic in (False, True):
    if dynamic:
        DYNAMIC.write_text("")
    for value in ({"enabled": False}, EVERYTHING):
        style(value)
        for keys in KEYS:
            assert shot(keys).tobytes() == bare[keys], (dynamic, value, keys)
    DYNAMIC.unlink(missing_ok=True)

# Game Info still shows the cover, from the same cache; back in the list,
# none is drawn.
style({"enabled": False})
assert has(shot("DDR"), COVERS["C small"][1])
assert shot("DDRB").tobytes() == bare["DD"]

# On again: as before, the marks clear of the covers again.
style({"enabled": True})
for keys in KEYS:
    assert shot(keys).tobytes() == before[keys], keys
assert before[""] != bare[""]
print("preview.json's enabled false shows lists without covers; missing or true, as always")
