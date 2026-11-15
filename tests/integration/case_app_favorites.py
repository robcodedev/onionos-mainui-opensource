# SPDX-License-Identifier: GPL-3.0-only
"""In Apps, X or Y with "fav" as its shortcut (keymap.json) adds the selected
app to Favorites or removes it, as the context menu does, and an app that is
a Favorite shows the theme's Favorite mark at its row's right, where no
row's text reaches. Other rows' text ends 30 px from the right. With a
description, the title sits 30 px above it. Game List Options, no shortcut,
or keymon's do nothing there, as before: X stays B."""
import json
from pathlib import Path
import subprocess
import tempfile
from PIL import Image, ImageChops
from env import BUILD, ONION_THEME, require_onion_theme, unlink_if_exists  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="app-favorites-", dir=BUILD))
SD = OUT / "sd"
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / "Roms").mkdir()
KEYMAP = SD / ".tmp_update/config/keymap.json"
FAVORITES = SD / "Roms/favourite.json"
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps({"menu": dict(apps=True)}))
# Apps lists the folders in the order the SD card gives them.
for folder, label in (("Alpha", "Alpha Tool"), ("Bravo", "Bravo Tool"),
                      ("Long", "Charlie Long " + "Wide Label " * 6)):
    (SD / "App" / folder).mkdir(parents=True)
    (SD / "App" / folder / "config.json").write_text(json.dumps(dict(label=label,
                                                                     launch="launch.sh")))
MARK = Image.open(ONION_THEME / "skin/ic-favorite-mark.png")
STAR = (640 - 20 - MARK.width, 62, 620, 152)  # the first row's mark


def run(actions, sd=SD):
    shot = OUT / "shot.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(sd), "--theme", str(ONION_THEME),
                    "--input", actions, "--snapshot", str(shot)],
                   cwd=ROOT, check=True, timeout=30, capture_output=True)
    unlink_if_exists(sd / "appconfigs/romwinidx.json")
    return Image.open(shot).convert("RGB")


def favorites():
    if not FAVORITES.exists():
        return []
    return [json.loads(line)["label"] for line in FAVORITES.read_text().splitlines()
            if line.strip()]


def shortcuts(x=None, y=None):
    keymap = {}
    if x is not None:
        keymap["mainui_button_x"] = x
    if y is not None:
        keymap["mainui_button_y"] = y
    KEYMAP.write_text(json.dumps(keymap))


apps = run("E")
plain = apps.crop(STAR).tobytes()


def lane(image, n, left, right):
    return image.crop((left, 62 + 90 * n, right, 152 + 90 * n)).tobytes()


# The rows not selected, in two runs: the long label is on one of them
# whatever order the SD card gives. No row's text, the long label's either,
# reaches past 610; before it, the long label shows on its row alone.
down = run("ED")
unselected = [(apps, 1), (apps, 2), (down, 0), (down, 2)]
assert len({lane(image, n, 610, 640) for image, n in unselected}) == 1
assert len({lane(image, n, STAR[0], 610) for image, n in unselected}) == 2

# Game List Options, no shortcut and keymon's: nothing on Y, X is B.
for value in ("glo", None, "app:Search"):
    shortcuts(x=value, y=value)
    assert run("EY").tobytes() == apps.tobytes() and favorites() == [], value
shortcuts()
assert run("EX").tobytes() == run("EB").tobytes()

# "fav" on Y adds the first app, and the mark shows on its row, also when
# Apps opens again; again on Y removes it.
shortcuts(y="fav")
marked = run("EY")
assert len(favorites()) == 1, favorites()
first = favorites()[0]
assert marked.crop(STAR).tobytes() != plain
assert run("E").crop(STAR).tobytes() == marked.crop(STAR).tobytes()
assert run("EY").crop(STAR).tobytes() == plain and favorites() == []
# On X too, here on the second app.
shortcuts(x="fav")
run("EDX")
assert len(favorites()) == 1 and favorites()[0] != first, favorites()
assert run("E").crop(STAR).tobytes() == plain
# With every app a Favorite, no row's text, the long label's either, reaches
# 6 px before the mark.
FAVORITES.unlink()
for actions in ("EX", "EDX", "EDDX"):
    run(actions)
assert len(favorites()) == 3, favorites()
marked_all = [(run("E"), 1), (run("E"), 2), (run("ED"), 0), (run("ED"), 2)]
assert len({lane(image, n, STAR[0] - 6, STAR[0]) for image, n in marked_all}) == 1
FAVORITES.unlink()

# The title 30 px above its description: the same text in both, so the two
# differences start 30 px apart.
SPACED = OUT / "spaced"
(SPACED / "Roms").mkdir(parents=True)
(SPACED / ".tmp_update/config").mkdir(parents=True)
(SPACED / ".tmp_update/config/main-menu.json").write_text(json.dumps({"menu": dict(apps=True)}))
(SPACED / "App/Delta").mkdir(parents=True)


def spaced(label, description):
    (SPACED / "App/Delta/config.json").write_text(json.dumps(dict(
        label=label, description=description, launch="launch.sh")))
    return run("E", SPACED)


def top(a, b):
    box = ImageChops.difference(a, b).getbbox()
    assert box, "no difference"
    return box[1]


both = spaced("Delta Tool", "Delta Tool")
title = top(both, spaced(".", "Delta Tool"))
description = top(both, spaced("Delta Tool", " "))
assert description - title == 30, (title, description)
print("X and Y with fav add and remove apps in Apps, and Favorites are marked there")
