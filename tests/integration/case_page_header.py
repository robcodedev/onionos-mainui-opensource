# SPDX-License-Identifier: GPL-3.0-only
"""title.align "left": the page's 20x20 picture on its 32x32 badge at x 16,
y 14, the parent page in the title font at 70% of its size, on the title's
baseline, and a drawn chevron, in list.valuecolor or the title color, then
the title 22 px after the parent; nothing past the
status icons. Missing, wrong-sized or hidden pictures leave the text at
x 20, the profile's skin wins, and title.size 0 hides it all. "center",
missing or invalid keeps the centred title."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="page-header-", dir=BUILD))
SD = OUT / "sd"
LONG = "A folder whose name is far too long for the header of any page"
for folder in ("Emu/FC", "Roms/FC/Sub", f"Roms/FC/{LONG}", ".tmp_update/config"):
    (SD / folder).mkdir(parents=True)
(SD / "Emu/FC/config.json").write_text(json.dumps(dict(
    label="NES", rompath="../../Roms/FC", extlist="nes")))
(SD / "Roms/FC/Sub/inner.nes").write_bytes(b"rom")
(SD / f"Roms/FC/{LONG}/inner.nes").write_bytes(b"rom")
(SD / "Roms/FC/game.nes").write_bytes(b"rom")
MENU = SD / ".tmp_update/config/main-menu.json"
PROFILE = SD / "Saves/CurrentProfile/theme"
THEME = OUT / "theme"
TITLE, PARENT, BADGE, ICON, OTHER = (0, 255, 255), (255, 0, 255), (200, 30, 40), (250, 250, 10), \
    (10, 120, 250)
BASE = json.loads((ONION_THEME / "config.json").read_text())


def make_theme(title=None, badge=(32, 32), icon=(20, 20), hint_size=20, value=True):
    if THEME.exists():
        shutil.rmtree(THEME)
    (THEME / "skin/header").mkdir(parents=True)
    config = json.loads(json.dumps(BASE))
    config["title"].update(color="#00FFFF", **(title or {}))
    # The hint font plays no part: its color and size are not the parent's.
    config["hint"]["color"] = "#00FF00"
    config["hint"]["size"] = hint_size
    if value:
        config["list"]["valuecolor"] = "#FF00FF"
    config["list"]["color"] = "#FFFFFF"
    # The battery's percentage would otherwise be in the hint color.
    config.setdefault("batteryPercentage", {})["color"] = "#FFFFFF"
    (THEME / "config.json").write_text(json.dumps(config))
    if badge:
        Image.new("RGB", badge, BADGE).save(THEME / "skin/header-badge.png")
    if icon:
        for name in ("settings", "display", "wifi", "about", "language", "apps", "favorites",
                     "recents", "games", "expert", "search"):
            Image.new("RGB", icon, ICON).save(THEME / f"skin/header/{name}.png")


def header(actions, menu, extra=()):
    MENU.write_text(json.dumps({"menu": menu, "settings": ["display", "language", "about"]}))
    # Each shot starts at the top of the list, not where the last one left it.
    (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    target = OUT / "shot.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(THEME),
                    "--fallback", str(ONION_THEME), "--input", actions, "--snapshot", str(target),
                    *extra], cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB").crop((0, 0, 640, 60))


def xs(image, color):
    return [x for x in range(640) for y in range(60) if image.getpixel((x, y)) == color]


SETTINGS = {"settings": True}
GAMES = {"games": True}

# Centred, as before, for "center", a missing or an invalid value.
make_theme()
centred = header("E", SETTINGS).tobytes()
for align in ("center", "right", 3):
    make_theme({"align": align})
    assert header("E", SETTINGS).tobytes() == centred, align
make_theme({"align": "left"})
assert header("E", SETTINGS).tobytes() != centred

# Settings: badge, picture, then the title from x 60.
shot = header("E", SETTINGS)
assert shot.getpixel((16, 14)) == BADGE and shot.getpixel((47, 45)) == BADGE
assert shot.getpixel((15, 14)) != BADGE and shot.getpixel((48, 45)) != BADGE
assert shot.getpixel((22, 20)) == ICON and shot.getpixel((41, 39)) == ICON
assert shot.getpixel((21, 20)) == BADGE and shot.getpixel((42, 39)) == BADGE
assert min(xs(shot, TITLE)) >= 60 and not xs(shot, PARENT)
# Display: "Settings" and a chevron in list.valuecolor, then the title.
shot = header("EE", SETTINGS)
assert xs(shot, PARENT) and min(xs(shot, PARENT)) >= 60
assert min(xs(shot, TITLE)) > max(xs(shot, PARENT)) + 8 - 1
# The parent is smaller than the title, and on its baseline (both words
# reach below it, Settings' g and Display's p and y, by their size).
parent_rows = [y for y in range(60) for x in range(640) if shot.getpixel((x, y)) == PARENT]
title_rows = [y for y in range(60) for x in range(640) if shot.getpixel((x, y)) == TITLE]
assert max(parent_rows) - min(parent_rows) < max(title_rows) - min(title_rows)
assert min(parent_rows) > min(title_rows) and abs(max(parent_rows) - max(title_rows)) <= 3
# The separator is a drawn chevron in the parent's color, 6 x 10 px, its
# tip 13 px after the parent's word; the title starts 22 px after the word.
gaps = [x for x in range(min(xs(shot, PARENT)), min(xs(shot, TITLE)))
        if not any(shot.getpixel((x, y)) == PARENT for y in range(60))]
marks = [x for x in range(max(gaps) - 20, max(gaps)) if any(shot.getpixel((x, y)) == PARENT
                                                              for y in range(60))]
mark_rows = [y for y in range(60) for x in marks if shot.getpixel((x, y)) == PARENT]
assert max(marks) - min(marks) + 1 == 6 and max(mark_rows) - min(mark_rows) + 1 == 10, \
    (marks, mark_rows)
# Drawn, not a glyph: its tip column is a solid 2 px square pair.
tip = max(marks)
assert [y for y in range(60) if shot.getpixel((tip, y)) == PARENT] == \
    list(range(min(mark_rows) + 4, min(mark_rows) + 6))
assert 8 <= min(xs(shot, TITLE)) - tip - 1 <= 11
# Whatever the hint size, even 0, the header is the same.
for size in (40, 0):
    make_theme({"align": "left"}, hint_size=size)
    assert header("EE", SETTINGS).tobytes() == shot.tobytes(), size
# Without list.valuecolor, the parent is in the title color.
title_start = min(xs(shot, TITLE))
make_theme({"align": "left"}, value=False)
plain = header("EE", SETTINGS)
assert not xs(plain, PARENT) and min(xs(plain, TITLE)) < title_start - 20
make_theme({"align": "left"})
# Change language and About device have their parent too.
assert xs(header("EDE", SETTINGS), PARENT) and xs(header("EDDE", SETTINGS), PARENT)

# Settings' and Change language's rows start at y 62 with the left header,
# as the other Settings pages do, and at y 60 centred. Change language
# selects the current language, so only its row's offset is known.
SELECTION = (30, 200, 90)


def selection_top(actions):
    Image.new("RGB", (640, 60), SELECTION).save(THEME / "skin/bg-list-s.png")
    header(actions, SETTINGS)
    with Image.open(OUT / "shot.bmp") as image:
        shot = image.convert("RGB")
        return min(y for y in range(60, 420) if shot.getpixel((320, y)) == SELECTION)


assert selection_top("E") == 62 and selection_top("EDE") % 60 == 2
make_theme()
assert selection_top("E") == 60 and selection_top("EDE") % 60 == 0
make_theme({"align": "left"})

# A console's list: no picture; its folder adds the console as parent.
shot = header("EE", GAMES)
assert not xs(shot, BADGE) and not xs(shot, PARENT) and 20 <= min(xs(shot, TITLE)) < 30
folder = header("EEDE", GAMES)
assert xs(folder, PARENT) and 20 <= min(xs(folder, PARENT)) < 30
# Search results: Search's picture and their title, with no parent.
results = header("EESUUET", GAMES, ("--text", "Sub"))
assert results.getpixel((22, 20)) == ICON and results.getpixel((17, 15)) == BADGE
assert not xs(results, PARENT) and min(xs(results, TITLE)) >= 60
# A title too long for the header: no parent, and it stops 8 px before the
# battery, whose leftmost pixel the same screen without a title shows.
long_title = header("EEE", GAMES)
assert not xs(long_title, PARENT)
make_theme({"align": "left", "size": 0})
assert not xs(header("EEE", GAMES), TITLE)
no_battery = header("EEE", GAMES, ("--battery", "-1"))
with_battery = header("EEE", GAMES)
status = min(x for x in range(640) for y in range(60)
             if no_battery.getpixel((x, y)) != with_battery.getpixel((x, y)))
# It ends in "...", 5 px clear of that, not cut off mid-letter: its last
# columns are the dots, low on the line.
right = max(xs(long_title, TITLE))
assert right < status - 8 - 5, (right, status)
assert all(y >= 30 for x in range(right - 3, right + 1) for y in range(60)
           if long_title.getpixel((x, y)) == TITLE)
# title.size 0: no title, parent or picture.
shot = header("EE", SETTINGS)
assert not xs(shot, TITLE) and not xs(shot, PARENT) and not xs(shot, BADGE) and not xs(shot, ICON)

# Without its badge the picture stands alone; without the picture, or with
# one of another size, neither shows and the title starts at x 20.
make_theme({"align": "left"}, badge=None)
shot = header("E", SETTINGS)
assert shot.getpixel((22, 20)) == ICON and not xs(shot, BADGE) and min(xs(shot, TITLE)) >= 60
for badge, icon in (((32, 32), None), ((32, 32), (24, 24)), ((30, 30), (20, 20))):
    make_theme({"align": "left"}, badge=badge, icon=icon)
    shot = header("E", SETTINGS)
    if icon == (20, 20):
        # A badge of another size is left out; the picture still shows.
        assert shot.getpixel((22, 20)) == ICON and not xs(shot, BADGE)
    else:
        assert not xs(shot, BADGE) and not xs(shot, ICON) and min(xs(shot, TITLE)) < 30

# Favorites: its picture, and in a folder its name with Favorites above it.
make_theme({"align": "left"})
ROM = "/mnt/SDCARD/Roms/FC/game.nes"
(SD / "Roms/favourite.json").write_text(json.dumps(dict(label="Game", rompath=ROM, type=5)) + "\n")
(SD / "Roms/favourite-folders.json").write_text("".join(json.dumps(row) + "\n" for row in (
    dict(schema=1, generation=0), dict(kind="folder", id="f1", parent="", name="Shelf", order=0),
    dict(kind="item", key=ROM, type=5, folder="f1", order=0))))
root = header("E", {"favorites": True})
assert root.getpixel((22, 20)) == ICON and not xs(root, PARENT) and min(xs(root, TITLE)) >= 60
inside = header("EE", {"favorites": True})
assert inside.getpixel((22, 20)) == ICON and xs(inside, PARENT)
assert min(xs(inside, PARENT)) >= 60 and min(xs(inside, TITLE)) > max(xs(inside, PARENT))

# A console's own 32x32 picture, without the badge: Emu/FC's is
# skin/header/consoles/fc.png, in its list and its folders. Expert's are in
# consoles/expert, as RApp's folder names can be Emu's: RApp/FC is another.
CONSOLE, EXPERT = (40, 200, 90), (90, 40, 200)
(SD / "RApp/FC").mkdir(parents=True)
(SD / "RApp/FC/config.json").write_text(json.dumps(dict(
    label="FC core", rompath="../../Roms/FC", launch="launch.sh", extlist="nes")))
make_theme({"align": "left"})
(THEME / "skin/header/consoles/expert").mkdir(parents=True)
Image.new("RGB", (32, 32), CONSOLE).save(THEME / "skin/header/consoles/fc.png")
for actions in ("EE", "EEDE"):
    shot = header(actions, GAMES)
    assert shot.getpixel((16, 14)) == CONSOLE and shot.getpixel((47, 45)) == CONSOLE, actions
    assert shot.getpixel((15, 14)) != CONSOLE and shot.getpixel((48, 45)) != CONSOLE
    assert not xs(shot, BADGE) and min(xs(shot, TITLE)) >= 60
EXPERT_MENU = {"expert": True}
shot = header("EE", EXPERT_MENU)
assert not xs(shot, CONSOLE) and 20 <= min(xs(shot, TITLE)) < 30
Image.new("RGB", (32, 32), EXPERT).save(THEME / "skin/header/consoles/expert/fc.png")
assert header("EE", EXPERT_MENU).getpixel((16, 14)) == EXPERT
# Another size is not used, and the list shows no picture.
Image.new("RGB", (30, 30), CONSOLE).save(THEME / "skin/header/consoles/fc.png")
shot = header("EE", GAMES)
assert not xs(shot, CONSOLE) and 20 <= min(xs(shot, TITLE)) < 30

# The Games and Expert consoles, as a grid, a carousel or a list, have the
# left header too, with games.png or expert.png; centred, they are as before.
VIEW = SD / ".tmp_update/config/console-view.json"
for view in ("grid", "carousel", "list"):
    for menu in (GAMES, EXPERT_MENU):
        VIEW.write_text(json.dumps({section: view for section in menu}))
        make_theme({"align": "left"})
        shot = header("E", menu)
        assert shot.getpixel((22, 20)) == ICON and shot.getpixel((16, 14)) == BADGE, (view, menu)
        assert min(xs(shot, TITLE)) >= 60 and not xs(shot, PARENT), (view, menu)
        make_theme()
        centred = header("E", menu).tobytes()
        make_theme({"align": "center"})
        assert header("E", menu).tobytes() == centred and not xs(header("E", menu), ICON)
VIEW.unlink()

# The profile's skin comes first, and its config.json can set the key.
make_theme()
(PROFILE / "skin/header").mkdir(parents=True)
Image.new("RGB", (20, 20), OTHER).save(PROFILE / "skin/header/settings.png")
(PROFILE / "config.json").write_text(json.dumps({"title": {"align": "left"}}))
shot = header("E", SETTINGS)
assert shot.getpixel((22, 20)) == OTHER, shot.getpixel((22, 20))
shutil.rmtree(SD / "Saves")
print("Left-aligned headers: pictures, parents, clipping and fallbacks")
