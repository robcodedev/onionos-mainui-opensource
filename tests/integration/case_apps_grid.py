# SPDX-License-Identifier: GPL-3.0-only
"""Apps as a grid, with "apps": "grid" in console-view.json, laid out as
the Games grid: eight apps a page, four columns and two rows of 155x170
cells from (10, 75), and the page counter in the footer. The theme's Games
grid tiles are placed as there, the apps' icons at their own size centred
25 px above the middle, never above the cell for that, cut to the cell, and each name under its icon in
the grid font and colors, cut at the cell's edges; the selected app shows
its selected icon, else its icon. Anything but "grid" keeps the list. The
grid moves as the Games grid does, A launches what is selected, and a
return finds the app launched, whichever way Apps are shown now. The
selected app's long name scrolls within its cell, as a long title does in
a list, and only that part of the cell is redrawn."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import time
from PIL import Image, ImageChops
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="apps-grid-", dir=BUILD))
SD = OUT / "sd"
CONFIG = SD / ".tmp_update/config"
HANDOFF = OUT / "handoff"
CONFIG.mkdir(parents=True)
(CONFIG / "main-menu.json").write_text(json.dumps({"menu": {"apps": True}}))
VIEW = CONFIG / "console-view.json"
SCROLL = CONFIG / ".romListTitleScroll"
CELL, HEIGHT = 155, 170
ABOVE = 110  # a cell's rows above its name's strip


def cell(n):
    """The top left of cell n of a page."""
    return 10 + n % 4 * CELL, 75 + n // 4 * HEIGHT


def half(value):
    """C's division by 2, towards zero."""
    return int(value / 2)


def icon_box(n, size):
    """Where an icon of size is drawn in cell n."""
    x, y = cell(n)
    left, top = x + half(CELL - size[0]), y + half(HEIGHT - size[1]) - 10
    # 15 px higher than a console's picture, but never above the cell's top
    # for that.
    top -= max(0, min(15, top - y))
    return left, top, left + size[0], top + size[1]


def visible(n, size, top_cut=0):
    """The icon's pixels seen in cell n above its name, less top_cut rows."""
    left, top, right, bottom = icon_box(n, size)
    x, y = cell(n)
    top += top_cut
    width = max(0, min(right, x + CELL) - max(left, x))
    height = max(0, min(bottom, y + ABOVE) - max(top, y))
    return width * height


def color(i):
    return (40 + i * 7 % 200, 255 - i * 5 % 200, 90 + i * 3 % 150)


def square(path, size, fill, alpha_half=False):
    image = Image.new("RGBA", size, fill + (255,))
    if alpha_half:
        image.paste((0, 0, 0, 0), (0, 0, size[0], size[1] // 2))
    image.save(path)


def apps(count, sizes=None, extra=None):
    """count apps, App 00 first, each a square icon of its own color, 64 px
    unless sizes says otherwise; extra adds to an app's config.json."""
    shutil.rmtree(SD / "App", ignore_errors=True)
    for i in range(count):
        folder = SD / "App" / f"app{i:02}"
        folder.mkdir(parents=True)
        square(folder / "icon.png", (sizes or {}).get(i, (64, 64)), color(i))
        config = dict(label=f"App {i:02}", launch="launch.sh", icon="icon.png")
        config.update((extra or {}).get(i, {}))
        (folder / "config.json").write_text(json.dumps(config))


def shot(actions, elapsed=None, handoff=False, theme=ONION_THEME):
    target = OUT / "shot.bmp"
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(theme),
               "--input", actions, "--snapshot", str(target)]
    if theme != ONION_THEME:
        command += ["--fallback", str(ONION_THEME)]
    if elapsed is not None:
        command += ["--elapsed", str(elapsed)]
    if handoff:
        command += ["--handoff-dir", str(HANDOFF)]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB")


def launched(actions):
    """The app A launches after actions in Apps, from a fresh start."""
    shutil.rmtree(HANDOFF, ignore_errors=True)
    HANDOFF.mkdir()
    shot("E" + actions + "A", handoff=True)
    command = (HANDOFF / "cmd_to_run.sh").read_text()
    return next(f"app{i:02}" for i in range(40) if f"/App/app{i:02}/launch.sh" in command)


def count(image, fill, box=(0, 0, 640, 480)):
    region = image.crop(box)
    data = region.tobytes()
    return sum(1 for i in range(0, len(data), 3) if tuple(data[i:i + 3]) == fill)


def region(image, box):
    return image.crop(box).tobytes()


# A theme with the grid's names in green, the selected one in red.
STYLED = OUT / "styled"
STYLED.mkdir()
config = json.loads((ONION_THEME / "config.json").read_text())
config.setdefault("grid", {}).update(color="#00FF00", selectedcolor="#FF0000")
(STYLED / "config.json").write_text(json.dumps(config))
GREEN, RED = (0, 255, 0), (255, 0, 0)


# Anything but exactly "grid" is the list, as with no file at all.
apps(9)
listed = shot("E").tobytes()
for value in ("list", "carousel", "Grid", "", 1, True, None, ["grid"], {}):
    VIEW.write_text(json.dumps({"apps": value, "games": "grid"}))
    assert shot("E").tobytes() == listed, value
VIEW.write_text("{not json")
assert shot("E").tobytes() == listed
VIEW.write_text(json.dumps({"apps": "grid", "games": "list", "expert": "carousel"}))
grid = shot("E")
assert grid.tobytes() != listed

# Layout: each app's icon where the Games grid puts a console's, at its own
# size; the cells of a short last page empty. The selected tile is the
# theme's, 2 px right and down of centre, as in the Games grid.
TILE = Image.open(ONION_THEME / "skin/bg-game-item-f.png").convert("RGBA")
for total in (1, 7, 8, 9, 30):
    apps(total)
    for page in range((total + 7) // 8):
        image = shot("E" + "2" * page)
        for n in range(8):
            i = page * 8 + n
            expected = 64 * 64 if i < total else 0
            assert count(image, color(i), icon_box(n, (64, 64))) == expected, (total, page, n)
apps(9)
plain = shot("ER")  # the second app selected: the first cell's tile is the normal one
selected = shot("E")
x, y = cell(0)
under = plain.crop((x, y, x + CELL, y + ABOVE)).convert("RGBA")
tx, ty = half(CELL - TILE.width) + 2, half(HEIGHT - TILE.height) + 2
under.alpha_composite(TILE, (tx, ty))
drawn = selected.crop((x, y, x + CELL, y + ABOVE))
icon = icon_box(0, (64, 64))
for py in range(ABOVE):
    for px in range(CELL):
        if icon[0] - x <= px < icon[2] - x and icon[1] - y <= py < icon[3] - y:
            continue  # the icon, drawn over the tile
        expected, actual = under.getpixel((px, py))[:3], drawn.getpixel((px, py))
        assert max(abs(a - b) for a, b in zip(expected, actual)) <= 8, (px, py, expected, actual)
# Nothing of a cell drawn outside it: below the grid is the background.
assert region(selected, (0, 415, 640, 420)) == region(plain, (0, 415, 640, 420))

# A 70x70 icon, as most apps have: centred 25 px above the cell's middle,
# its top 25 px into the cell.
apps(1, {0: (70, 70)})
x, y = cell(0)
image = shot("E")
assert icon_box(0, (70, 70))[1] == y + 25
assert count(image, color(0), (x, y, x + CELL, y + 25)) == 0
assert count(image, color(0), (x, y + 25, x + CELL, y + 95)) == 70 * 70

# Icons at their own size: smaller ones whole, larger ones cut to the cell,
# transparency kept; a tall one goes up only as far as the cell's top.
sizes = {0: (100, 100), 1: (180, 180), 2: (200, 100), 3: (60, 120), 4: (155, 155),
         6: (60, 150)}
apps(7, sizes)
square(SD / "App/app05/icon.png", (80, 80), color(5), alpha_half=True)
# 60x120 would start 15 px into the cell, so goes up 15; 60x150 starts at
# its top already, so stays.
assert icon_box(3, (60, 120))[1] == cell(3)[1] and icon_box(6, (60, 150))[1] == cell(6)[1]
sizes[5] = (80, 80)
image = shot("EDRR")  # the last app selected: the others show their icons
for i, size in sizes.items():
    x, y = cell(i)
    pixels = visible(i, size, 40 if i == 5 else 0)
    assert pixels and count(image, color(i), (x, y, x + CELL, y + ABOVE)) == pixels, (i, pixels)
    # Nothing outside its cell; its name may cover some of it below.
    assert count(image, color(i), (0, 0, 640, y)) == 0, ("above its cell", i)
    assert count(image, color(i), (0, y, x, 480)) == 0, ("left of its cell", i)
    assert count(image, color(i), (x + CELL, y, 640, 480)) == 0, ("right of its cell", i)
    assert count(image, color(i), (x, y + HEIGHT, x + CELL, 480)) == 0, ("below its cell", i)

# The selected icon: shown only when selected; a missing or broken one, or
# the icon's own path, shows the icon.
SELECTED = (250, 5, 250)
apps(4, extra={i: {"iconsel": "selected.png"} for i in range(4)})
square(SD / "App/app00/selected.png", (64, 64), SELECTED)
(SD / "App/app02/selected.png").write_bytes(b"not a picture")
(SD / "App/app03/config.json").write_text(json.dumps(dict(
    label="App 03", launch="launch.sh", icon="icon.png", iconsel="icon.png")))
first = shot("E")
assert count(first, SELECTED) == 64 * 64 and count(first, color(0)) == 0
second = shot("ER")
assert count(second, SELECTED) == 0 and count(second, color(0)) == 64 * 64
for keys, i in (("ERR", 1), ("ERRR", 2), ("ERRRR", 3)):
    assert count(shot(keys), color(i)) == 64 * 64, i

# No icon, a missing or broken one, or one too large to keep: the app is
# still shown, selected and launched.
apps(4)
(SD / "App/app00/icon.png").unlink()
(SD / "App/app01/icon.png").write_bytes(b"\x89PNG broken")
Image.new("RGB", (3200, 3200), color(2)).save(SD / "App/app02/icon.png")
(SD / "App/app03/config.json").write_text(json.dumps(dict(label="App 03",
                                                          launch="launch.sh")))
image = shot("ER")
assert all(count(image, color(i)) == 0 for i in range(4))
assert [launched("R" * i) for i in range(4)] == ["app00", "app01", "app02", "app03"]
# Each still shows its name under where its icon would be.
named = shot("ER", theme=STYLED)
for n, fill in ((0, GREEN), (1, RED), (2, GREEN), (3, GREEN)):
    x, y = cell(n)
    assert count(named, fill, (x, y + ABOVE, x + CELL, y + HEIGHT)) > 0, n

# Navigation, as the Games grid's: Right and Left wrap over the apps, Up
# and Down keep their column, onto the next or previous page too, and stay
# put with no app there; L1/R1 and L2/R2 move a page, stopping at the first
# and last app.
apps(19)
assert launched("") == "app00"
# The press that opens Apps from Home, held, never launches the first app
# once they are read (+A repeats it), in the grid and the list, with A or,
# with .swapab, B; a new press does.
FLAG = SD / ".tmp_update/config/.swapab"


def held(keys):
    shutil.rmtree(HANDOFF, ignore_errors=True)
    HANDOFF.mkdir()
    shot(keys, handoff=True)
    return (HANDOFF / "cmd_to_run.sh").exists()


for view in ("grid", "list"):
    VIEW.write_text(json.dumps({"apps": view}))
    for confirm in ("A", "B"):
        if confirm == "B":
            FLAG.write_text("")
        assert not held(confirm + ("+" + confirm) * 3), (view, confirm)
        assert held(confirm + "-" + confirm + confirm), (view, confirm)
        FLAG.unlink(missing_ok=True)
VIEW.write_text(json.dumps({"apps": "grid"}))
assert launched("RRRR") == "app04"
assert launched("L") == "app18"
assert launched("D") == "app04"
assert launched("DD") == "app08" and launched("U") == "app00"
assert launched("2") == "app08" and launched("4") == "app08"
assert launched("22") == "app16" and launched("44") == "app16"
assert launched("222") == "app18"  # the last page has no fourth row: the last app
assert launched("21") == "app00" and launched("43") == "app00"
assert launched("1") == "app00"
assert launched("222D") == "app18"
# With the Games grid's "navigation": "stock" and "wrap": false.
VIEW.write_text(json.dumps({"apps": "grid", "grid": {"navigation": "stock", "wrap": False}}))
assert launched("RRRR") == "app08"  # Right at a row's end: the next page's same row
assert launched("L") == "app00"  # no wrapping
assert launched("DD") == "app04"  # Up and Down stay on the page, stopping at its ends
VIEW.write_text(json.dumps({"apps": "grid"}))

# The footer counts pages: 1/2 for 9 to 16 apps, and 2/2 on the second.
apps(9)
FOOTER = (440, 420, 640, 480)
nine = region(shot("E"), FOOTER)
apps(16)
assert region(shot("E"), FOOTER) == nine
assert region(shot("E2"), FOOTER) != nine
apps(8)
assert region(shot("E"), FOOTER) != nine

# No apps: the theme's empty picture, and no counter, as in the list: the
# whole screen the same.
apps(0)
(SD / "App").mkdir()
empty = shot("E")
VIEW.write_text(json.dumps({"apps": "list"}))
assert shot("E") == empty
VIEW.write_text(json.dumps({"apps": "grid"}))

# Names: in the grid's colors, the selected one in grid.selectedcolor;
# grid1x4 at 0 hides them. A long one is cut at its cell's edges; the
# selected one scrolls within its cell with .romListTitleScroll, nothing
# else moving; off, it stays still. Names keep 10 px from the cell's sides.
apps(3, extra={0: {"label": "App 00, an application with a name much too long for its cell"}})
styled = shot("ER", theme=STYLED)
for n, fill, other in ((0, GREEN, RED), (1, RED, GREEN), (2, GREEN, RED)):
    x, y = cell(n)
    strip = (x, y + ABOVE, x + CELL, y + HEIGHT)
    assert count(styled, fill, strip) > 0 and count(styled, other, strip) == 0, n
# Short names centred under their cells; nothing of a long one outside its cell.
x, y = cell(1)
ink = [px for px in range(x, x + CELL) for py in range(y + ABOVE, y + HEIGHT)
       if styled.getpixel((px, py)) == RED]
assert abs((min(ink) + max(ink) + 1) / 2 - (x + CELL / 2)) <= 4, (min(ink), max(ink))
# A long one, not selected, keeps 10 px from its cell's sides, showing its
# start: its first letter where the lane begins.
x, y = cell(0)
ink = [px for px in range(0, x + CELL + 2) for py in range(y + ABOVE, y + HEIGHT)
       if styled.getpixel((px, py)) == GREEN]
assert x + 10 <= min(ink) <= x + 14 and max(ink) < x + CELL - 10, (x, min(ink), max(ink))
config["grid"]["grid1x4"] = 0
(STYLED / "config.json").write_text(json.dumps(config))
hidden = shot("ER", theme=STYLED)
assert count(hidden, GREEN) == 0 and count(hidden, RED) == 0
x, y = cell(0)
STRIP = (x, y + ABOVE, x + CELL, y + HEIGHT)
for setting in ("100,200", "100,200,bounce"):
    SCROLL.write_text(setting)
    still, moved = shot("E", 50), shot("E", 1500)
    assert region(still, STRIP) != region(moved, STRIP), setting
    assert region(still, (0, 0, 640, STRIP[1])) == region(moved, (0, 0, 640, STRIP[1]))
    assert region(still, (0, STRIP[3], 640, 480)) == region(moved, (0, STRIP[3], 640, 480))
    assert region(still, (STRIP[2], 0, 640, 480)) == region(moved, (STRIP[2], 0, 640, 480))
    assert shot("ER", 50).tobytes() == shot("ER", 1500).tobytes(), setting
SCROLL.unlink()
assert shot("E", 50).tobytes() == shot("E", 1500).tobytes()

# Live, reopened on Apps, at the first app: a scrolling name's frames redraw
# only its part of the cell, each equal to a full frame
# (MAINUI_VERIFY_PARTIAL aborts otherwise).
shutil.rmtree(HANDOFF, ignore_errors=True)
HANDOFF.mkdir()
shot("E", handoff=True)
for setting in ("100,200", "100,200,bounce"):
    SCROLL.write_text(setting)
    env = dict(os.environ, MAINUI_VERIFY_PARTIAL="1")
    process = subprocess.Popen([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                                str(ONION_THEME), "--handoff-dir", str(HANDOFF)], cwd=ROOT,
                               env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE,
                               text=True)
    time.sleep(2.0)
    alive = process.poll() is None
    process.terminate()
    _, errors = process.communicate(timeout=10)
    assert alive, errors
    assert "differs" not in errors, errors
    assert "an Apps name frame matches" in errors, errors
SCROLL.unlink()

# Favorites: X and Y with "fav" add the selected app, or remove it, as in
# the list; a Favorite's cell shows the theme's mark, at its own size, 12 px
# from the cell's right and 10 px from its top, and nothing else changes.
apps(9)
(SD / "Roms").mkdir(exist_ok=True)
FAVORITES = SD / "Roms/favourite.json"
KEYMAP = CONFIG / "keymap.json"
MARK = Image.open(ONION_THEME / "skin/ic-favorite-mark.png")


def favorites():
    if not FAVORITES.exists():
        return []
    return [json.loads(line)["label"] for line in FAVORITES.read_text().splitlines()
            if line.strip()]


KEYMAP.write_text(json.dumps({"mainui_button_y": "fav", "mainui_button_x": "fav"}))
for keys, n in (("RY", 1), ("DRX", 5)):
    before = shot("E" + keys[:-1])
    after = shot("E" + keys)
    assert favorites() == [f"App {n:02}"], favorites()
    x, y = cell(n)
    box = (x + CELL - 12 - MARK.width, y + 10, x + CELL - 12, y + 10 + MARK.height)
    changed = ImageChops.difference(before, after).getbbox()
    assert changed and changed[0] >= box[0] and changed[1] >= box[1] and \
        changed[2] <= box[2] and changed[3] <= box[3], (changed, box)
    assert shot("E" + keys[:-1]).tobytes() == after.tobytes()  # kept, opened again
    shot("E" + keys)
    assert favorites() == [] and shot("E" + keys[:-1]).tobytes() == before.tobytes()
KEYMAP.unlink()
# Every app a Favorite: each cell of either page shows the mark, its icon
# still whole.
plain = [shot("E"), shot("E2")]
KEYMAP.write_text(json.dumps({"mainui_button_y": "fav"}))
for keys in ("", "R", "RR", "RRR", "D", "DR", "DRR", "DRRR", "2"):
    shot("E" + keys + "Y")
assert len(favorites()) == 9, favorites()
for page, image in enumerate((shot("E"), shot("E2"))):
    for n in range(8 if page == 0 else 1):
        x, y = cell(n)
        box = (x + CELL - 12 - MARK.width, y + 10, x + CELL - 12, y + 10 + MARK.height)
        assert region(image, box) != region(plain[page], box), (page, n)
        assert count(image, color(page * 8 + n), (x, y, x + CELL, y + CELL)) == 64 * 64
FAVORITES.unlink()
KEYMAP.unlink()

# A return finds the app launched, on its page in the grid; and after a
# change between the list and the grid, in the other.
apps(30)
for before, after in (("grid", "grid"), ("grid", "list"), ("list", "grid")):
    VIEW.write_text(json.dumps({"apps": before}))
    keys = "222R" if before == "grid" else "D" * 25
    assert launched(keys) == "app25", (before, after)
    (HANDOFF / "cmd_to_run.sh").unlink()
    VIEW.write_text(json.dumps({"apps": after}))
    saved = OUT / "saved"
    shutil.rmtree(saved, ignore_errors=True)
    shutil.copytree(HANDOFF, saved)
    returned = shot("", handoff=True)
    # In the grid, its page; a list keeps the window it is given, as for
    # any return, so only the app selected, launched below, is checked.
    if after == "grid":
        assert returned.tobytes() == shot("E222R").tobytes(), before
    shutil.rmtree(HANDOFF)
    shutil.copytree(saved, HANDOFF)
    shot("A", handoff=True)
    assert "/App/app25/launch.sh" in (HANDOFF / "cmd_to_run.sh").read_text(), (before, after)
VIEW.write_text(json.dumps({"apps": "grid"}))
# 33 apps: Down from any of page 4's bottom row (29 to 32) takes app 33, alone
# on page 5, its page counter 5/5, as Right there does; Down again stays,
# and Up goes back to the first column of page 4's bottom row.
apps(33)
last = shot("E" + "R" * 32)
for column in range(4):
    keys = "D" * 7 + "R" * column + "D"
    assert shot("E" + keys) == last, column
    assert shot("E" + keys + "D") == last, column
    assert launched(keys) == "app32" and launched(keys + "D") == "app32", column
assert launched("D" * 7 + "RRRDU") == "app28"
print("Apps as a 4x2 grid, drawn at their own size, moved and returned to as the grid")
