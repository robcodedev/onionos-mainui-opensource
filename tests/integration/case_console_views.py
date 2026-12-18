# SPDX-License-Identifier: GPL-3.0-only
"""Games and Expert can show their consoles as a carousel or a list instead of
the grid, from .tmp_update/config/console-view.json. The carousel: the
selected console centred on a plain selection with its name beneath, its
neighbours either side, in the grid's order, the theme's icons as cells of
the grid or the thumbnails of a "thumbs" folder on a plain selection. The list: as a game
list, each console a folder with its name trimmed, its thumbnail as its
cover, its number of games as the counter. Left and Right move,
wrapping round; A opens the console and B goes back, as in the grid. Without
the file, with a file that is not a JSON object, or with any value but
"carousel", the grid is drawn exactly as before."""
import errno
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import tempfile
import time
from PIL import Image, ImageChops
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="console-carousel-", dir=BUILD))
SD = OUT / "sd"
CONFIG = OUT / "config"
CONFIG.mkdir()
ICONS = OUT / "icons"
ICONS.mkdir()
# Five consoles, each with its own colours: normal and selected icons.
CONSOLES = [("00A", "Alpha"), ("01B", "Bravo"), ("02C", "Charlie"), ("03D", "Delta"),
            ("04E", "Echo")]
NORMAL = [(200, 40, 40), (40, 200, 40), (40, 40, 200), (200, 200, 40), (40, 200, 200)]
SELECTED = [(250, 90, 90), (90, 250, 90), (90, 90, 250), (250, 250, 90), (90, 250, 250)]
for i, (folder, label) in enumerate(CONSOLES):
    (SD / "Emu" / folder).mkdir(parents=True)
    (SD / "Roms" / folder).mkdir(parents=True)
    Image.new("RGB", (80, 60), NORMAL[i]).save(ICONS / f"{folder}.png")
    Image.new("RGB", (80, 60), SELECTED[i]).save(ICONS / f"{folder}-sel.png")
    (SD / "Emu" / folder / "config.json").write_text(json.dumps(dict(
        label=label, rompath=f"../../Roms/{folder}", extlist="nes",
        icon=str(ICONS / f"{folder}.png"), iconsel=str(ICONS / f"{folder}-sel.png"))))
SETTING = CONFIG / "console-view.json"


def capture(actions="", start="--systems", setting=None):
    SETTING.unlink(missing_ok=True)
    if setting is not None:
        SETTING.write_text(setting)
    target = OUT / "shot.bmp"
    command = [os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev")), "--sd-root",
               str(SD), "--theme", str(ONION_THEME), "--config-dir", str(CONFIG), "--snapshot",
               str(target)] + ([start] if start else [])
    if actions:
        command += ["--input", actions]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    return Image.open(target).convert("RGB")


def bytes_of(image):
    return image.tobytes()


# The grid, unchanged without the file and with anything but "carousel".
grid = capture()
for setting in ('{"games": "grid"}', '{"expert": "carousel"}', '{"games": "Carousel"}',
                '{"games": 1}', "not json", '["carousel"]'):
    assert bytes_of(capture(setting=setting)) == bytes_of(grid), setting
assert bytes_of(capture("R", setting='{"expert": "carousel"}')) == bytes_of(capture("R"))

# Most checks read pictures by their exact colours, so neighbours at full
# opacity and no wrapping; the defaults are checked on their own below.
BASE = '"opacity_unselected": 1, "wrap": false'
CAROUSEL = '{"games": "carousel", "carousel": {%s}}' % BASE
CENTRE = (320, 212)


def colour_at(image, x):
    return image.getpixel((x, CENTRE[1]))


def neighbours(image):
    """The colours of the icons left and right of the centre, as far as shown."""
    found = []
    for x in range(0, 640, 2):
        colour = colour_at(image, x)
        if (colour in NORMAL or colour in SELECTED) and (not found or found[-1][1] != colour):
            found.append((x, colour))
    return found


first = capture(setting=CAROUSEL)
assert bytes_of(first) != bytes_of(grid)
# The first console, selected, centred; the second on its right; nothing left.
assert colour_at(first, 320) == SELECTED[0], colour_at(first, 320)
row = neighbours(first)
assert [colour for _, colour in row] == [SELECTED[0], NORMAL[1], NORMAL[2]], row
# Right: the second centred, the first on its left, the third and fourth right.
second = capture("R", setting=CAROUSEL)
assert colour_at(second, 320) == SELECTED[1]
assert [colour for _, colour in neighbours(second)] == [NORMAL[0], SELECTED[1], NORMAL[2],
                                                         NORMAL[3]], neighbours(second)
# The neighbours' cells, tile and icon, at scale_unselected, 0.7 by default:
# side by side, the selected 155 px cell in the middle, each neighbour 108
# px, its 80x60 icon 56x42. With 1, spaced evenly at the grid's size.


def middles(image, colours):
    found = []
    for colour in colours:
        xs = [x for x in range(640) if image.getpixel((x, CENTRE[1])) == colour]
        found.append(((xs[0] + xs[-1]) / 2, xs[-1] - xs[0] + 1))
    return found


row = middles(second, [NORMAL[0], SELECTED[1], NORMAL[2], NORMAL[3]])
assert [width for _, width in row] == [56, 80, 56, 56], row
assert abs(row[1][0] - 320) <= 1 and abs(row[1][0] - row[0][0] - (155 + 108) / 2) <= 2, row
assert abs(row[2][0] - row[1][0] - (155 + 108) / 2) <= 2 and abs(row[3][0] - row[2][0] - 108) <= 2
icon_rows = [y for y in range(60, 420) if second.getpixel((int(row[0][0]), y)) == NORMAL[0]]
assert len(icon_rows) == 42, len(icon_rows)
FULL = '{"games": "carousel", "carousel": {"scale_unselected": 1, %s}}' % BASE
row = middles(capture("R", setting=FULL), [NORMAL[0], SELECTED[1], NORMAL[2], NORMAL[3]])
assert [width for _, width in row[:3]] == [80, 80, 80], row  # the fourth cut by the edge
assert all(abs(b[0] - a[0] - 155) <= 2 for a, b in zip(row[:3], row[1:3])), row
# The neighbours' tiles shrink with them: with a theme whose unselected tile
# (154x170) is solid, 107 px wide beside the selected one, 154 at full size.
TILE = (70, 70, 160)
tiled_theme = OUT / "tiled-theme"
(tiled_theme / "skin").mkdir(parents=True)
for item in ONION_THEME.iterdir():
    if item.name != "skin":
        (tiled_theme / item.name).symlink_to(item)
for item in (ONION_THEME / "skin").iterdir():
    if item.name != "bg-game-item-n.png":
        (tiled_theme / "skin" / item.name).symlink_to(item)
Image.new("RGB", (154, 170), TILE).save(tiled_theme / "skin/bg-game-item-n.png")


def tile_width(setting):
    command = [os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev")), "--sd-root",
               str(SD), "--theme", str(tiled_theme), "--config-dir", str(CONFIG), "--systems",
               "--input", "R", "--snapshot", str(OUT / "tiled.bmp")]
    SETTING.write_text(setting)
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    image = Image.open(OUT / "tiled.bmp").convert("RGB")
    return len([x for x in range(0, 245) if image.getpixel((x, 175)) == TILE])


assert tile_width(CAROUSEL) == 107 and tile_width(FULL) == 154, (tile_width(CAROUSEL),
                                                                 tile_width(FULL))
# Left from the first wraps to the last, as in the grid, by default; with
# "wrap": false Left on the first and Right on the last do nothing. Up and
# Down do nothing.
WRAPS = '{"games": "carousel", "carousel": {"opacity_unselected": 1}}'
assert colour_at(capture("L", setting=WRAPS), 320) == SELECTED[4]
assert colour_at(capture("L", setting=CAROUSEL), 320) == SELECTED[0]
assert colour_at(capture("RRRRRR", setting=CAROUSEL), 320) == SELECTED[4]
assert bytes_of(capture("UD", setting=CAROUSEL)) == bytes_of(first)
# The selected console's name beneath it: different for each console.
band = (230, 250, 410, 416)
assert second.crop(band).tobytes() != capture("RR", setting=CAROUSEL).crop(band).tobytes()
assert len(set(second.crop(band).getdata())) > 2
# A opens the console as in the grid, and B goes back from the carousel to
# the main menu, as from the grid.
assert bytes_of(capture("RA", setting=CAROUSEL)) == bytes_of(capture("RA"))
assert bytes_of(capture("B", setting=CAROUSEL)) == bytes_of(capture("B"))
# Going in from the main menu shows the carousel too.
assert bytes_of(capture("RE", start=None, setting=CAROUSEL)) == bytes_of(first)
# R1/L1 retain a grid page; R2/L2 move three positions, wrapping round, or
# stopping at the ends with "wrap": false.
assert colour_at(capture("2", setting=CAROUSEL), 320) == SELECTED[4]
assert colour_at(capture("4", setting=CAROUSEL), 320) == SELECTED[3]
assert colour_at(capture("1", setting=CAROUSEL), 320) == SELECTED[0]
assert colour_at(capture("3", setting=WRAPS), 320) == SELECTED[2]
assert colour_at(capture("3", setting=CAROUSEL), 320) == SELECTED[0]
assert colour_at(capture("44", setting=CAROUSEL), 320) == SELECTED[4]
# The number of games beneath the name, "(n)", only once the console has a
# ROM list cache: none drawn before Alpha's is built by opening it.
NAME = (230, 250, 410, 416)
before = capture(setting=CAROUSEL).crop(NAME)
for game in ("One", "Two", "Three"):
    (SD / "Roms/00A" / f"{game}.nes").write_bytes(b"rom")
(SD / "Roms/00A/Sub").mkdir()
(SD / "Roms/00A/Sub/Four.nes").write_bytes(b"rom")
subprocess.run([os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev")), "--sd-root",
                str(SD), "--theme", str(ONION_THEME), "--config-dir", str(CONFIG), "--system",
                "Alpha", "--snapshot", str(OUT / "alpha.bmp")], cwd=ROOT, check=True, timeout=30,
               capture_output=True)
assert any((SD / "Roms/00A").glob("*_cache6.db"))
after = capture(setting=CAROUSEL).crop(NAME)
assert after.tobytes() != before.tobytes()
# Two lines now, the name and the count beneath it.


def lines(image):
    rows = [y for y in range(image.height)
            if any(sum(image.getpixel((x, y))) > 300 for x in range(image.width))]
    return sum(1 for a, b in zip([-2] + rows, rows) if b != a + 1)
assert lines(before) == 1 and lines(after) == 2, (lines(before), lines(after))

# Thumbnails: a folder of <emu folder>.png in lowercase, given in the file.
# In the carousel they replace the icons, larger ones scaled down to fit
# 560x260 and smaller ones as they are, with no theme image behind: a plain
# selection.
THUMBS = SD / "Thumbs"
THUMBS.mkdir()
THUMB = [(240, 120, 20), (20, 120, 240), (120, 20, 240), (240, 20, 120)]
Image.new("RGB", (120, 90), THUMB[0]).save(THUMBS / "00a.png")
Image.new("RGB", (60, 400), THUMB[1]).save(THUMBS / "01b.png")  # tall
Image.new("RGB", (420, 70), THUMB[2]).save(THUMBS / "02c.png")  # wide
# 03D has none: its icon shows.
WITH = '{"games": "carousel", "thumbs": "/mnt/SDCARD/Thumbs", "carousel": {%s}}' % BASE
thumbed = capture(setting=WITH)
assert colour_at(thumbed, 320) == THUMB[0], colour_at(thumbed, 320)
tall = capture("R", setting=WITH)
column = [y for y in range(60, 420) if tall.getpixel((320, y)) == THUMB[1]]
# The stock theme's 31 px name and count lines fit beneath it with the row
# 9 px above its 212 px default middle.
assert len(column) == 260 and abs((column[0] + column[-1]) / 2 - 203) <= 1, (len(column))
row = [x for x in range(640) if tall.getpixel((x, 212)) == THUMB[1]]
assert abs(len(row) - 39) <= 1, len(row)  # 60x400 scaled by 0.65
wide = capture("RR", setting=WITH)
row = [x for x in range(640) if wide.getpixel((x, 212)) == THUMB[2]]
assert len(row) == 420, len(row)  # 420x70 fits: never enlarged
assert colour_at(capture("RRR", setting=WITH), 320) == SELECTED[3]
# The selection: lighter than the background around it, no theme image.
background = thumbed.getpixel((320 - 174 - 20, 212))
pad = thumbed.getpixel((320 - 60 - 6, 212))  # 120x90 as it is
assert sum(pad) > sum(background) + 15, (pad, background)  # about 12%
assert colour_at(capture(setting=WITH.replace("/mnt/SDCARD/Thumbs", "Thumbs")), 320) == THUMB[0]
# "selection": a colour, "#RRGGBB" opaque; false or "" none.
GREEN = ('{"games": "carousel", "thumbs": "/mnt/SDCARD/Thumbs", "carousel": {"selection": %s, '
         + BASE + '}}')
assert capture(setting=GREEN % '"#00ff00"').getpixel((320 - 60 - 6, 212)) == (0, 255, 0)
for none in ("false", '""'):
    assert capture(setting=GREEN % none).getpixel((320 - 60 - 6, 212)) == background, none
# A console without a thumbnail is a cell of the grid: the theme's tile
# behind its icon and name, and with "selection": false none.
CELL = (320 - 64, 228 - 76)  # in the tile, beside the icon
tiled = capture("RRR", setting=WITH).getpixel(CELL)
bare_cell = capture("RRR", setting=GREEN % "false").getpixel(CELL)
assert tiled != bare_cell and bare_cell == background, (tiled, bare_cell)
# Neighbours' thumbnails at scale_unselected, 0.7 by default: Bravo's 39x260
# is 27x182 beside Alpha, gap pixels (40) from Alpha's 120 wide thumbnail.


def spans(image, colour, y=212):
    xs = [x for x in range(640) if image.getpixel((x, y)) == colour]
    return xs[0], xs[-1]


def column_of(image, colour, x):
    return len([y for y in range(60, 420) if image.getpixel((x, y)) == colour])


left_edge, right_edge = spans(thumbed, THUMB[1])
assert abs(left_edge - (380 + 40)) <= 1 and abs(column_of(thumbed, THUMB[1], left_edge + 10) - 182) <= 1
# The keys given come first: the first of two equal keys counts.
CAROUSEL_WITH = ('{"games": "carousel", "thumbs": "/mnt/SDCARD/Thumbs", "carousel": {%s, '
                 + BASE + '}}')
full = capture(setting=CAROUSEL_WITH % '"scale_unselected": 1, "gap": 0')
left_edge, _ = spans(full, THUMB[1])
assert abs(left_edge - 380) <= 1 and column_of(full, THUMB[1], left_edge + 10) == 260
# "wrap": Echo, the last console, left of Alpha, the first, as a cell.
assert thumbed.getpixel((143, 212)) != NORMAL[4]
assert capture(setting=CAROUSEL_WITH % '"wrap": true').getpixel((143, 212)) == NORMAL[4]
# "selection_padding" and "offset_y" move the plain selection and the row.
padded = capture(setting=CAROUSEL_WITH % '"selection_padding": 4')
assert padded.getpixel((320 - 60 - 6, 212)) == background
assert padded.getpixel((320 - 60 - 3, 212)) == pad
lowered = capture(setting=CAROUSEL_WITH % '"offset_y": 20')
column = [y for y in range(60, 420) if lowered.getpixel((320, y)) == THUMB[0]]
assert abs((column[0] + column[-1]) / 2 - 223) <= 1, column[0]
# "animation": "slide": part way (--elapsed 20 ms of 180), Alpha still the
# large one and left of the middle; at its end, as without the slide.


def slid(elapsed, setting=None):
    SETTING.write_text(setting or CAROUSEL_WITH % '"animation": "slide"')
    target = OUT / "slid.bmp"
    subprocess.run([os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev")), "--sd-root",
                    str(SD), "--theme", str(ONION_THEME), "--config-dir", str(CONFIG), "--systems",
                    "--input", "R", "--elapsed", str(elapsed), "--snapshot", str(target)],
                   cwd=ROOT, check=True, timeout=30, capture_output=True)
    (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    return Image.open(target).convert("RGB")


moving = slid(20)
alpha_left, alpha_right = spans(moving, THUMB[0])
assert alpha_right - alpha_left + 1 == 120 and alpha_left < 260, (alpha_left, alpha_right)
assert bytes_of(slid(0)) == bytes_of(capture("R", setting=WITH))
# The name stays centred beneath the middle while the pictures slide, and
# changes to the new selection's halfway, with its size: before that as at
# the start, after it as at the end (no tiles, so only the name is drawn
# there).
NAMED = '{"games": "carousel", "carousel": {"selection": false, "animation": "slide", %s}}' % BASE


def named(elapsed):
    SETTING.write_text(NAMED)
    subprocess.run([os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev")), "--sd-root",
                    str(SD), "--theme", str(ONION_THEME), "--config-dir", str(CONFIG), "--systems",
                    "--input", "R", "--elapsed", str(elapsed), "--snapshot", str(OUT / "named.bmp")],
                   cwd=ROOT, check=True, timeout=30, capture_output=True)
    (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    return Image.open(OUT / "named.bmp").convert("RGB")


NAME_BAND = (200, 255, 440, 300)
part_way, past_half, ended = named(20), named(90), named(0)
assert bytes_of(part_way) != bytes_of(ended) and bytes_of(past_half) != bytes_of(ended)
started = capture(setting=NAMED).crop(NAME_BAND).tobytes()
assert started != ended.crop(NAME_BAND).tobytes()
assert part_way.crop(NAME_BAND).tobytes() == started
assert past_half.crop(NAME_BAND).tobytes() == ended.crop(NAME_BAND).tobytes()
# "labels": false and "count": false: no lines beneath, the picture up to
# 300 tall and centred in the band.
BARE = ('{"games": "carousel", "thumbs": "/mnt/SDCARD/Thumbs", "count": false, '
        '"carousel": {"labels": false, ' + BASE + '}}')
bare = capture("R", setting=BARE)
column = [y for y in range(60, 420) if bare.getpixel((320, y)) == THUMB[1]]
assert len(column) == 300 and abs((column[0] + column[-1]) / 2 - 240) <= 1, len(column)
BELOW = (230, 260, 410, 416)  # below the 80x60 icon, in the cell centred at 240
assert lines(capture(setting=BARE.replace("/mnt/SDCARD/Thumbs", "none")).crop(BELOW)) == 0
# Only the count: one line, Alpha's games, beneath the cell.
alone = capture(setting='{"games": "carousel", "carousel": {"labels": false, %s}}' % BASE)
assert lines(alone.crop((230, 260, 410, 416))) == 1

# "list": the consoles as a game list, with the folder icon, the theme's
# rows and row count, and the console's thumbnail as its cover.
LIST = '{"games": "list", "thumbs": "/mnt/SDCARD/Thumbs"}'
listed = capture(setting=LIST)
assert bytes_of(listed) != bytes_of(grid)
EDGE = 640 - Image.open(ONION_THEME / "skin/preview-bg.png").width
assert listed.getpixel((EDGE + 125, 240)) == THUMB[0]
assert capture("D", setting=LIST).getpixel((EDGE + 125, 240)) != THUMB[0]
assert capture("DDD", setting=LIST).getpixel((EDGE + 125, 240)) not in THUMB  # no thumbnail
# Up and Down move and wrap; A opens the console and B goes back, as in the grid.
assert bytes_of(capture("DDDDD", setting=LIST)) == bytes_of(listed)
assert bytes_of(capture("U", setting=LIST)) == bytes_of(capture("DDDD", setting=LIST))
assert bytes_of(capture("DA", setting=LIST)) == bytes_of(capture("RA"))
assert bytes_of(capture("B", setting=LIST)) == bytes_of(capture("B"))
# The counter: the selected console's games, "(3)" for Alpha's cache, as
# a folder's, and nothing for Charlie and Delta, which have none (Bravo,
# opened above, has one).
COUNTER = (500, 430, 640, 470)
counters = [capture("D" * n, setting=LIST).crop(COUNTER).tobytes() for n in (0, 1, 2, 3)]
assert counters[0] != counters[2] and counters[1] != counters[2] and counters[2] == counters[3]
# "count": false: none for Alpha either.
hidden = capture(setting=LIST[:-1] + ', "count": false}').crop(COUNTER).tobytes()
assert hidden == counters[2]
# "list": {"folder_icon": false}: no folder icon, the name at the margin.
ICON = (0, 60, 70, 120)
plain_row = capture(setting=LIST[:-1] + ', "list": {"folder_icon": false}}')
assert plain_row.crop(ICON).tobytes() != listed.crop(ICON).tobytes()
assert len(set(plain_row.crop((0, 60, 15, 120)).getdata())) <= 2
# Names without leading and trailing spaces.
ROW0 = (0, 60, 640, 120)
plain = capture(setting=LIST).crop(ROW0).tobytes()
config = json.loads((SD / "Emu/00A/config.json").read_text())
(SD / "Emu/00A/config.json").write_text(json.dumps(dict(config, label="   Alpha  ")))
assert capture(setting=LIST).crop(ROW0).tobytes() == plain
(SD / "Emu/00A/config.json").write_text(json.dumps(config))
# Without thumbnails no cover is drawn; the grid of Expert is not affected.
assert capture(setting='{"games": "list"}').getpixel((EDGE + 125, 240)) not in THUMB
assert bytes_of(capture(setting='{"expert": "list"}')) == bytes_of(grid)
# A long name scrolls when titles scroll (.romListTitleScroll), as in lists.
(SD / "Emu/04E/config.json").write_text(json.dumps(dict(
    label="Echo " + "Long Console Name " * 4, rompath="../../Roms/04E", extlist="nes",
    icon=str(ICONS / "04E.png"))))
(CONFIG / ".romListTitleScroll").write_text("10,200")
ROW = (0, 60 + 4 * 60, 640, 60 + 5 * 60)
still = capture("DDDD", setting=LIST).crop(ROW).tobytes()
subprocess.run([os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev")), "--sd-root",
                str(SD), "--theme", str(ONION_THEME), "--config-dir", str(CONFIG), "--systems",
                "--elapsed", "2000", "--input", "DDDD", "--snapshot", str(OUT / "moved.bmp")],
               cwd=ROOT, check=True, timeout=30, capture_output=True)
assert Image.open(OUT / "moved.bmp").convert("RGB").crop(ROW).tobytes() != still
# Live, scrolling there: every partial frame equals a full frame.
(SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
SETTING.write_text(LIST)
env = dict(os.environ, MAINUI_VERIFY_PARTIAL="1")
process = subprocess.Popen([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                            str(ONION_THEME), "--config-dir", str(CONFIG), "--systems"], cwd=ROOT,
                           env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
time.sleep(2)
alive = process.poll() is None
process.kill()
_, errors = process.communicate(timeout=10)
assert alive and "differs" not in errors, errors
# "grid": with ten consoles, Right on the first page's top right goes to the
# next page's top left with "navigation": "stock", and on along the row
# without; "wrap": false stops Left on the first console.
for i, (folder, label) in enumerate([("05F", "Foxtrot"), ("06G", "Golf"), ("07H", "Hotel"),
                                      ("08I", "India"), ("09J", "Juliett")]):
    (SD / "Emu" / folder).mkdir(parents=True)
    (SD / "Roms" / folder).mkdir(parents=True)
    (SD / "Emu" / folder / "config.json").write_text(json.dumps(dict(
        label=label, rompath=f"../../Roms/{folder}", extlist="nes",
        icon=str(ICONS / "00A.png"))))
STOCK = '{"grid": {"navigation": "stock"}}'
assert bytes_of(capture("RRRR", setting=STOCK)) == bytes_of(capture("RRRRRRRR"))
assert bytes_of(capture("RRRR")) != bytes_of(capture("RRRRRRRR"))
assert bytes_of(capture("RRRRL", setting=STOCK)) == bytes_of(capture("RRR"))
assert bytes_of(capture("L", setting='{"grid": {"wrap": false}}')) == bytes_of(capture())
assert bytes_of(capture("L")) != bytes_of(capture())
# Down from the first page's bottom row, Hotel (7) with nothing below on the
# second page's short row, takes its last console, Juliett (10), with wrap
# or without; Down there stays. Stock's Down stays within the page: at its
# bottom without wrap.
for wrap in ("", '{"grid": {"wrap": false}}'):
    setting = wrap or None
    juliett = bytes_of(capture("R" * 9, setting=setting))
    assert bytes_of(capture("R" * 6 + "D", setting=setting)) == juliett, wrap
    assert bytes_of(capture("R" * 6 + "DD", setting=setting)) == juliett, wrap
STILL = '{"grid": {"navigation": "stock", "wrap": false}}'
assert bytes_of(capture("R" * 6 + "D", setting=STILL)) == bytes_of(capture("R" * 6, setting=STILL))
print("the number of games shows beneath the name once the console has a cache; consoles "
      "list as a game list, with thumbnails there and in the carousel")
print("consoles show as a carousel with console-view.json, and as the grid otherwise")

# If the specific thumbnail is missing, both carousel and list show the
# shared default. Without it, carousel shows the per-console theme icon.
DEFAULT = (17, 209, 73)
Image.new("RGB", (110, 80), DEFAULT).save(THUMBS / "_default.png")
assert colour_at(capture("RRR", setting=WITH), 320) == DEFAULT
assert capture("DDD", setting=LIST).getpixel((EDGE + 125, 240)) == DEFAULT
# "list": {"thumbs": false}: no cover for any console in the list, neither
# its thumbnail, _default.png nor its theme icon; the carousel keeps them.
NO_COVERS = '{"games": "list", "thumbs": "/mnt/SDCARD/Thumbs", "list": {"thumbs": false}}'
for actions in ("", "DDD"):
    covered = capture(actions, setting=LIST).getpixel((EDGE + 125, 240))
    bare_cover = capture(actions, setting=NO_COVERS).getpixel((EDGE + 125, 240))
    assert covered in (THUMB[0], DEFAULT) and bare_cover not in THUMB + [DEFAULT], actions
assert (bytes_of(capture(setting=NO_COVERS))
        == bytes_of(capture(setting=NO_COVERS.replace("/mnt/SDCARD/Thumbs", "none"))))
# preview.json's "enabled": false: the list as without its covers; the
# carousel and the grid keep theirs.
(CONFIG / "preview.json").write_text('{"enabled": false}')
for actions in ("", "DDD"):
    assert (bytes_of(capture(actions, setting=LIST))
            == bytes_of(capture(actions, setting=NO_COVERS))), actions
off = (bytes_of(capture("RRR", setting=WITH)), bytes_of(capture()))
(CONFIG / "preview.json").unlink()
assert off == (bytes_of(capture("RRR", setting=WITH)), bytes_of(capture()))
NO_LIST_COVERS = WITH[:-1] + ', "list": {"thumbs": false}}'
assert colour_at(capture(setting=NO_LIST_COVERS), 320) == THUMB[0]
(THUMBS / "_default.png").unlink()
assert colour_at(capture("RRR", setting=WITH), 320) == SELECTED[3]
assert capture("DDD", setting=LIST).getpixel((EDGE + 125, 240)) == NORMAL[3]
assert capture("DDD", setting=NO_COVERS).getpixel((EDGE + 125, 240)) != NORMAL[3]

# The defaults: neighbours at 50% opacity, and the row round the ends. Bravo's
# thumbnail right of Alpha is blended with the background; the last console,
# Juliett, shows left of Alpha.
DEFAULTS = '{"games": "carousel", "thumbs": "/mnt/SDCARD/Thumbs"}'
default_row = capture(setting=DEFAULTS)
faded = default_row.getpixel((430, 212))  # Bravo's 27 px wide copy from x = 420
want = tuple(round(0.5 * c + 0.5 * b) for c, b in zip(THUMB[1], background))
assert all(abs(a - b) <= 3 for a, b in zip(faded, want)), (faded, want)
assert default_row.crop((0, 100, 200, 380)).tobytes() != thumbed.crop((0, 100, 200, 380)).tobytes()
# "opacity_unselected": 0 draws no neighbour pictures.
hidden = capture(setting=DEFAULTS[:-1] + ', "carousel": {"opacity_unselected": 0}}')
assert hidden.getpixel((430, 212)) == background


def run(sd, setting, actions="", elapsed=None, theme=ONION_THEME):
    (sd / ".tmp_update/config").mkdir(parents=True, exist_ok=True)
    (sd / ".tmp_update/config/console-view.json").write_text(setting)
    target = OUT / "run.bmp"
    command = [os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev")), "--sd-root",
               str(sd), "--theme", str(theme), "--config-dir", str(sd / ".tmp_update/config"),
               "--systems", "--snapshot", str(target)]
    command += ["--input", actions] if actions else []
    command += ["--elapsed", str(elapsed)] if elapsed is not None else []
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    (sd / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    return Image.open(target).convert("RGB")


# One, two and three consoles round the ends: each picture at most once.
SHORT = [(230, 60, 60), (60, 200, 60), (60, 60, 230)]
ONCE = '{"games": "carousel", "thumbs": "/mnt/SDCARD/Thumbs", "carousel": {%s}}'
for count in (1, 2, 3):
    short = OUT / f"short{count}"
    for i in range(count):
        (short / "Emu" / f"S{i}").mkdir(parents=True)
        (short / "Roms" / f"S{i}").mkdir(parents=True)
        (short / "Emu" / f"S{i}" / "config.json").write_text(json.dumps(dict(
            label=f"Short {i}", rompath=f"../../Roms/S{i}", extlist="nes")))
        (short / "Thumbs").mkdir(exist_ok=True)
        Image.new("RGB", (100, 140), SHORT[i]).save(short / "Thumbs" / f"s{i}.png")
    for actions in ("", "R", "L"):
        image = run(short, ONCE % '"opacity_unselected": 1', actions)
        for colour in SHORT[:count]:
            xs = [x for x in range(640) if image.getpixel((x, 212)) == colour]
            assert xs and xs[-1] - xs[0] + 1 == len(xs), (count, actions, colour)
# Two consoles sliding: Right brings the other in from the right while the
# first leaves to the left, Left the other way round, never across.
two = OUT / "short2"
SLIDE = ONCE % '"opacity_unselected": 1, "animation": "slide"'
for actions, incoming in (("R", 1), ("L", -1)):
    image = run(two, SLIDE, actions, elapsed=40)
    new = [x for x in range(640) if image.getpixel((x, 212)) == SHORT[1]]
    old = [x for x in range(640) if image.getpixel((x, 212)) == SHORT[0]]
    new_middle, old_middle = sum(new) / len(new), sum(old) / len(old)
    assert (new_middle - 320) * incoming > 0 and (old_middle - 320) * incoming < 0, actions
assert run(two, ONCE % '"wrap": false').getpixel((100, 212)) != SHORT[1]
# A theme with a large grid font: the name and count stay above the footer,
# the picture made smaller to fit.
big = OUT / "big-theme"
big.mkdir()
for item in ONION_THEME.iterdir():
    if item.name != "config.json":
        (big / item.name).symlink_to(item)
theme_config = json.loads((ONION_THEME / "config.json").read_text())
theme_config["grid"]["grid1x4"] = 44
(big / "config.json").write_text(json.dumps(theme_config))
tall_text = run(SD, CAROUSEL_WITH % '"scale_unselected": 1', "R", theme=big)
column = [y for y in range(60, 420) if tall_text.getpixel((320, y)) == THUMB[1]]
assert len(column) < 260, len(column)
bare_text = run(SD, BARE, "R", theme=big)
assert tall_text.crop((200, 417, 440, 425)).tobytes() == bare_text.crop((200, 417, 440, 425)).tobytes()
print("neighbours fade and the row goes round its ends by default, each console once, "
      "sliding the way it moves; the lines fit the theme's font")

# A theme's own console pictures: Themes/<theme>/consoles/<emu folder>.png,
# each tried before the thumbs folder's, then its _default.png before the
# thumbs folder's, then the icon, in the carousel and the list alike. A
# theme without the folder is as before; the grid never uses it.
assert not (ONION_THEME / "consoles").exists()
pictured = OUT / "pictured-theme"
pictured.mkdir()
for item in ONION_THEME.iterdir():
    (pictured / item.name).symlink_to(item)
(pictured / "consoles").mkdir()
OWN, OWN_DEFAULT = (11, 222, 33), (222, 11, 133)
Image.new("RGB", (120, 90), OWN).save(pictured / "consoles/01b.png")
Image.new("RGB", (120, 90), OWN_DEFAULT).save(pictured / "consoles/_default.png")
(THUMBS / "_default.png").unlink(missing_ok=True)
LISTED = (EDGE + 125, 240)
for picture in ("carousel", "list"):
    setting = WITH if picture == "carousel" else LIST
    move = "R" if picture == "carousel" else "D"

    def shown(actions, setting=setting):
        image = run(SD, setting, actions, theme=pictured)
        return colour_at(image, 320) if picture == "carousel" else image.getpixel(LISTED)

    assert shown("") == THUMB[0], picture  # none of the theme's: the thumbs folder's
    assert shown(move) == OWN, picture  # the theme's, over the thumbs folder's
    assert shown(move * 3) == OWN_DEFAULT, picture  # neither: the theme's _default.png
    Image.new("RGB", (110, 80), DEFAULT).save(THUMBS / "_default.png")
    assert shown(move * 3) == OWN_DEFAULT, picture  # before the thumbs folder's
    (THUMBS / "_default.png").unlink()
    # Without a thumbs folder, the theme's alone.
    bare = '{"games": "%s"}' % picture
    assert shown(move, bare) == OWN and shown("", bare) == OWN_DEFAULT, picture
    # An unreadable picture of the theme's is passed over.
    (pictured / "consoles/01b.png").write_bytes(b"not a picture")
    assert shown(move) == THUMB[1], picture
    Image.new("RGB", (120, 90), OWN).save(pictured / "consoles/01b.png")
# Without any of the theme's pictures but its folder: as before.
(pictured / "consoles/01b.png").unlink()
(pictured / "consoles/_default.png").unlink()
assert bytes_of(run(SD, WITH, "R", theme=pictured)) == bytes_of(run(SD, WITH, "R"))
assert bytes_of(run(SD, LIST, "DDD", theme=pictured)) == bytes_of(run(SD, LIST, "DDD"))
# The grid is never affected.
Image.new("RGB", (120, 90), OWN).save(pictured / "consoles/01b.png")
assert bytes_of(run(SD, "{}", "R", theme=pictured)) == bytes_of(run(SD, "{}", "R"))
print("a theme's consoles folder gives the carousel's and the list's pictures, each "
      "falling back on its own")

# "scale": the selected picture at that part of its usual size, a
# neighbour's at scale_unselected of that; the name and count unscaled. At
# 1, as without it. Alpha's 120x90 is 90x67 at 0.75, and Bravo's 39x260 a
# 20x136 neighbour (29x195 at 0.7).
assert bytes_of(capture(setting=CAROUSEL_WITH % '"scale": 1, "gap": 40')) == bytes_of(
    capture(setting=CAROUSEL_WITH % '"gap": 40'))
smaller = capture(setting=CAROUSEL_WITH % '"scale": 0.75')
alpha_left, alpha_right = spans(smaller, THUMB[0])
assert alpha_right - alpha_left + 1 == 90 and column_of(smaller, THUMB[0], 320) == 67, (
    alpha_left, alpha_right, column_of(smaller, THUMB[0], 320))
bravo_left, bravo_right = spans(smaller, THUMB[1])
assert bravo_right - bravo_left + 1 == 20, (bravo_left, bravo_right)
assert column_of(smaller, THUMB[1], bravo_left + 5) == 136
assert abs(bravo_left - (alpha_right + 1 + 40)) <= 1, (alpha_right, bravo_left)  # gap kept
assert smaller.getpixel((0, 0)) == thumbed.getpixel((0, 0))
# Below 0.5 is 0.5: Alpha 60x45.
least = capture(setting=CAROUSEL_WITH % '"scale": 0.1')
alpha_left, alpha_right = spans(least, THUMB[0])
assert alpha_right - alpha_left + 1 == 60 and column_of(least, THUMB[0], 320) == 45
# Sliding, the selected keeps its size: part way Alpha is still the large
# one, 90 wide.
moving = slid(20, CAROUSEL_WITH % '"animation": "slide", "scale": 0.75')
alpha_left, alpha_right = spans(moving, THUMB[0])
assert alpha_right - alpha_left + 1 == 90 and alpha_left < 260, (alpha_left, alpha_right)
# Theme icons: the selected 80x60 icon 60 wide at 0.75 in a 116 px cell,
# neighbours 42 wide in 80 px cells (52%), side by side as before.
SCALED = '{"games": "carousel", "carousel": {"scale": 0.75, %s}}' % BASE
row = middles(capture("R", setting=SCALED), [NORMAL[0], SELECTED[1], NORMAL[2], NORMAL[3]])
assert [width for _, width in row] == [42, 60, 42, 42], row
assert abs(row[1][0] - 320) <= 1 and abs(row[1][0] - row[0][0] - (116 + 80) / 2) <= 2, row
assert abs(row[3][0] - row[2][0] - 80) <= 2, row
# Their tiles too: the neighbours' 154x170 tile 80 px wide.


def tile_runs(setting, y=190):  # in the tiles, above the icons
    command = [os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev")), "--sd-root",
               str(SD), "--theme", str(tiled_theme), "--config-dir", str(CONFIG), "--systems",
               "--input", "R", "--snapshot", str(OUT / "tiled.bmp")]
    SETTING.write_text(setting)
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    image = Image.open(OUT / "tiled.bmp").convert("RGB")
    runs, start = [], None
    for x in range(641):
        on = x < 640 and image.getpixel((x, y)) == TILE
        if on and start is None:
            start = x
        if not on and start is not None:
            runs.append(x - start)
            start = None
    return runs


# Neighbours' 80 px cells are 80 apart, so two tiles side by side touch.
widths = tile_runs(SCALED)
assert widths and all(round(w / 80) and abs(w - 80 * round(w / 80)) <= 2 for w in widths), widths
assert all(abs(width - 107) <= 1 for width in tile_runs(CAROUSEL)), tile_runs(CAROUSEL)
# The selected's name, unscaled: in its tile at full size, as in the grid;
# beneath a smaller one, which has no room for it. The difference with no
# name is the name; without the name, the difference with no tile the tile.


def drawn(scale, more):  # without the count, which would move with them
    return capture("R", setting='{"games": "carousel", "count": false, '
                   '"carousel": {"scale": %s, %s, %s}}' % (scale, more, BASE))


for scale, inside in (("1", True), ("0.75", False), ("0.5", False)):
    plain, nameless = drawn(scale, '"labels": true'), drawn(scale, '"labels": false')
    name = ImageChops.difference(plain, nameless).getbbox()
    bare = drawn(scale, '"labels": false, "selection": false')
    tile = ImageChops.difference(nameless, bare).getbbox()
    assert name and tile, (scale, name, tile)
    assert (name[1] < tile[3]) == inside and name[3] <= 416, (scale, name, tile)
# Lowered by offset_y, a smaller cell's name and count still fit beneath its
# tile: the row goes up as far as they need. With a solid selected tile,
# no line is drawn over it.
SOLID = (200, 40, 90)
solid_theme = OUT / "solid-theme"
(solid_theme / "skin").mkdir(parents=True)
for item in ONION_THEME.iterdir():
    if item.name != "skin":
        (solid_theme / item.name).symlink_to(item)
for item in (ONION_THEME / "skin").iterdir():
    if item.name != "bg-game-item-f.png":
        (solid_theme / "skin" / item.name).symlink_to(item)
Image.new("RGB", (154, 170), SOLID).save(solid_theme / "skin/bg-game-item-f.png")
LOW = '{"games": "carousel", "carousel": {"scale": 0.99, "offset_y": 60, "labels": %s, %s}}'
LOW = '{"games": "carousel", "carousel": {"scale": 0.99, "offset_y": 60, %s}}' % BASE
low = run(SD, LOW, "R", theme=solid_theme)
solid = [(x, y) for y in range(60, 420) for x in range(640) if low.getpixel((x, y)) == SOLID]
left, right = min(x for x, _ in solid), max(x for x, _ in solid)
top, bottom = min(y for _, y in solid), max(y for _, y in solid)
# Its lower part, below the icon, wholly the tile: no line over it.
for y in range(bottom - 20, bottom + 1):
    assert all(low.getpixel((x, y)) == SOLID for x in range(left + 2, right - 1)), y
# The name and the count beneath it, above the footer.
backdrop = low.getpixel((320, bottom + 2))
text = [y for y in range(bottom + 1, 416) for x in range(left, right + 1)
        if low.getpixel((x, y)) != backdrop]
assert text and max(text) - min(text) > 30, (bottom, text[:1], text[-1:])
# Refresh all roms (Select, the first row) removes the consoles' caches: the
# counter is read again after it, so Alpha's shows nothing, as a later start
# does, not the count from before. Last, as the caches are gone.
capture("EB")  # Alpha's cache
assert capture(setting=LIST).crop(COUNTER).tobytes() == counters[0]
refreshed = capture("SE", setting=LIST).crop(COUNTER).tobytes()
assert refreshed != counters[0] and refreshed == capture(setting=LIST).crop(COUNTER).tobytes()
# The carousel's count beneath Alpha, the same way.
CAROUSEL_COUNT = (200, 300, 440, 416)
capture("EB")
counted = capture(setting='{"games": "carousel"}').crop(CAROUSEL_COUNT).tobytes()
refreshed = capture("SE", setting='{"games": "carousel"}').crop(CAROUSEL_COUNT).tobytes()
assert refreshed != counted
assert refreshed == capture(setting='{"games": "carousel"}').crop(CAROUSEL_COUNT).tobytes()
print("carousel.scale makes the selected picture smaller and its neighbours with it")

# "list": {"row_icon": "console"}: each listed console's own small picture,
# the theme's consoles/small/<name>.png, then <thumbs>/small/<name>.png, then
# each one's _default.png, drawn as it is in a slot as wide as the folder
# icon. Its own cards: forty consoles, Expert's two of RApp.
MINI = OUT / "pictures"
MINI_CONFIG = MINI / ".tmp_update/config"
MINI_CONFIG.mkdir(parents=True)
(MINI_CONFIG / "main-menu.json").write_text(json.dumps({"menu": {
    "games": True, "expert": True, "favorites": True, "settings": True}}))
(MINI / "Thumbs").mkdir()
WIDE, TALL, BROAD, BIG, HALF, OTHER = ((230, 40, 40), (40, 210, 40), (40, 40, 230),
                                       (220, 200, 30), (30, 200, 210), (200, 30, 200))


def mini_console(folder, label, root="Emu", **more):
    (MINI / root / folder).mkdir(parents=True, exist_ok=True)
    (MINI / "Roms" / folder).mkdir(parents=True, exist_ok=True)
    (MINI / root / folder / "config.json").write_text(json.dumps(dict(dict(
        label=label, rompath=f"../../Roms/{folder}", extlist="nes"), **more)))


for i in range(40):
    mini_console(f"M{i:02d}", f"Mini {i:02d}")
mini_console("M07", "Mini 07 " + "Long Console Name " * 4)
mini_console("M08", "Mini משחקים")  # right to left
for i in range(2):
    mini_console(f"R{i}", f"Expert {i}", root="RApp")


def pictured_theme(folder_size=None):
    """The stock theme with consoles/small pictures; with folder_size, a
    transparent folder icon that size, so "folder" lays the names out exactly
    where "console" does."""
    theme = OUT / f"pictured-{folder_size}"
    if theme.exists():
        return theme
    (theme / "skin").mkdir(parents=True)
    for item in ONION_THEME.iterdir():
        if item.name != "skin":
            (theme / item.name).symlink_to(item)
    for item in (ONION_THEME / "skin").iterdir():
        if item.name != "icon-folder.png" or not folder_size:
            (theme / "skin" / item.name).symlink_to(item)
    if folder_size:
        Image.new("RGBA", (folder_size, folder_size), (0, 0, 0, 0)).save(
            theme / "skin/icon-folder.png")
    small = theme / "consoles/small"
    small.mkdir(parents=True)
    Image.new("RGB", (40, 30), WIDE).save(small / "m00.png")
    Image.new("RGB", (30, 80), TALL).save(small / "m01.png")  # taller than a row: cut
    Image.new("RGB", (70, 20), BROAD).save(small / "m02.png")  # wider than the slot: cut
    (small / "m03.png").write_bytes(b"not a picture")  # broken: the folder icon
    # M04: only the large carousel picture and a thumbs one, never read here.
    Image.new("RGB", (120, 90), BIG).save(theme / "consoles/m04.png")
    Image.new("RGB", (120, 90), BIG).save(MINI / "Thumbs/m04.png")
    half = Image.new("RGBA", (40, 40), (0, 0, 0, 0))  # transparent on its left
    half.paste(Image.new("RGBA", (20, 40), HALF + (255,)), (20, 0))
    half.save(small / "m05.png")
    for i in range(9, 40):
        Image.new("RGB", (12, 12), OTHER).save(small / f"m{i:02d}.png")
    for i, colour in enumerate((WIDE, BROAD)):
        Image.new("RGB", (48, 48), colour).save(small / f"r{i}.png")
    return theme


def mini(row_icon, actions="", theme=None, rows=None, more="", start="--systems", thumbs=True):
    theme = theme or pictured_theme()
    (MINI_CONFIG / ".romListRows").unlink(missing_ok=True)
    if rows:
        (MINI_CONFIG / ".romListRows").write_text(str(rows))
    setting = '{"games": "list", "expert": "list"%s%s%s}' % (
        ', "thumbs": "/mnt/SDCARD/Thumbs"' if thumbs else "", more,
        "" if row_icon is None else ', "list": ' + row_icon)
    if start:
        return run(MINI, setting, actions, theme=theme)
    (MINI_CONFIG / "console-view.json").write_text(setting)  # from Home: Expert
    target = OUT / "run.bmp"
    subprocess.run([os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev")),
                    "--sd-root", str(MINI), "--theme", str(theme), "--config-dir",
                    str(MINI_CONFIG), "--snapshot", str(target), "--input", actions],
                   cwd=ROOT, check=True, timeout=30, capture_output=True)
    (MINI / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    return Image.open(target).convert("RGB")


def found(image, colour, right=80):
    """Where colour is in the rows' slot: (x, y, width, height)."""
    spots = [(x, y) for y in range(60, 420) for x in range(right)
             if image.getpixel((x, y)) == colour]
    if not spots:
        return None
    xs, ys = [x for x, _ in spots], [y for _, y in spots]
    return min(xs), min(ys), max(xs) - min(xs) + 1, max(ys) - min(ys) + 1


CONSOLE, FOLDER = '{"row_icon": "console"}', '{"row_icon": "folder"}'
pictured_rows = mini(CONSOLE)
folder_rows = mini(FOLDER)
# Six rows of 60 and the stock 60 px folder icon: a 60 px slot from x = 5,
# each picture as it is, centred, cut to the slot and the row.
assert found(pictured_rows, WIDE) == (15, 75, 40, 30), found(pictured_rows, WIDE)
assert found(pictured_rows, TALL) == (20, 120, 30, 60), found(pictured_rows, TALL)
assert found(pictured_rows, BROAD) == (5, 200, 60, 20), found(pictured_rows, BROAD)
assert found(pictured_rows, HALF) == (35, 370, 20, 40), found(pictured_rows, HALF)
assert found(pictured_rows, BIG) is None  # the large pictures are never read for a row
# The broken (M03) and the missing (M04): as with the folder icon. Where M05
# is transparent, the row shows through, as through a transparent folder icon.
for row, right in ((3, 65), (4, 65)):
    box = (5, 60 + 60 * row, right, 120 + 60 * row)
    assert pictured_rows.crop(box).tobytes() == folder_rows.crop(box).tobytes(), row
box = (5, 360, 35, 420)
assert (mini(CONSOLE, theme=pictured_theme(60)).crop(box).tobytes()
        == mini(FOLDER, theme=pictured_theme(60)).crop(box).tobytes())
for row in (3, 4):  # and the folder icon there
    box = (5, 60 + 60 * row, 65, 120 + 60 * row)
    assert ImageChops.difference(folder_rows.crop(box), Image.new("RGB", (60, 60))).getbbox()
# Everything but the slot as with folder icons: the names where they were.
box = ImageChops.difference(pictured_rows, folder_rows).getbbox()
assert box and box[0] >= 5 and box[2] <= 65, box
# RedOnion's way: a theme without a consoles folder, the pictures in the
# thumbs folder's small folder. Its own come after the theme's own and
# before either's _default.png; without a thumbs folder, the theme's alone.
(MINI / "Thumbs/small").mkdir()
Image.new("RGB", (40, 30), TALL).save(MINI / "Thumbs/small/m00.png")
Image.new("RGB", (36, 36), BIG).save(MINI / "Thumbs/small/m06.png")
thumbs_only = mini(CONSOLE, theme=ONION_THEME)
assert found(thumbs_only, TALL) == (15, 75, 40, 30), found(thumbs_only, TALL)
assert found(mini(CONSOLE), TALL) == found(pictured_rows, TALL)  # the theme's m00 first
assert found(mini(CONSOLE, "DDDDDD"), BIG) == (17, 372, 36, 36), found(mini(CONSOLE, "DDDDDD"), BIG)
assert found(mini(CONSOLE, "DDDDDD", thumbs=False), BIG) is None
# With neither: the folder icons, exactly.
assert (bytes_of(mini(CONSOLE, theme=ONION_THEME, thumbs=False))
        == bytes_of(mini(FOLDER, theme=ONION_THEME, thumbs=False)))
# Its names at the same x on every row, for any number of rows, selected or
# not, long, right to left, with or without the cover on the right: all but
# the slot drawn as with a folder icon of the slot's width.
for rows, slot in ((6, 48), (10, 32), (14, 21), (20, 14)):
    theme = pictured_theme(slot)
    for actions in ("", "DDDDDDD", "DDDDDDDD"):
        for more in ("", ', "count": false'):
            for row_icon in ("", ', "thumbs": false'):
                pictured = mini('{"row_icon": "console"%s}' % row_icon, actions, theme, rows,
                                more)
                plain = mini('{"row_icon": "folder"%s}' % row_icon, actions, theme, rows, more)
                box = ImageChops.difference(pictured, plain).getbbox()
                assert box and box[0] >= 5 and box[2] <= 5 + slot, (rows, actions, box)
# No "row_icon", "folder" or anything else: the folder icon as before; "none"
# and "folder_icon": false alike, each over the other.
plain_rows = mini(None)
assert bytes_of(folder_rows) == bytes_of(plain_rows)
for row_icon in ('{"folder_icon": true}', '{"row_icon": "Console"}', '{"row_icon": true}',
                 '{"folder_icon": false, "row_icon": "folder"}'):
    assert bytes_of(mini(row_icon)) == bytes_of(plain_rows), row_icon
no_icon = mini('{"folder_icon": false}')
assert bytes_of(no_icon) != bytes_of(plain_rows)
for row_icon in ('{"row_icon": "none"}', '{"folder_icon": true, "row_icon": "none"}',
                 '{"folder_icon": false, "row_icon": 1}'):
    assert bytes_of(mini(row_icon)) == bytes_of(no_icon), row_icon
assert bytes_of(mini('{"folder_icon": false, "row_icon": "console"}')) == bytes_of(pictured_rows)
# Only for listed consoles: a console's games and the carousel keep theirs.
assert bytes_of(mini(CONSOLE, "E")) == bytes_of(mini(None, "E"))
carousel_setting = '{"games": "carousel", "thumbs": "/mnt/SDCARD/Thumbs", "list": %s}'
assert (bytes_of(run(MINI, carousel_setting % CONSOLE, theme=pictured_theme()))
        == bytes_of(run(MINI, carousel_setting % "{}", theme=pictured_theme())))
# Expert alike, with its own consoles' pictures.
expert_rows = mini(CONSOLE, "RE", start=None)
assert found(expert_rows, WIDE) == (11, 66, 48, 48), found(expert_rows, WIDE)
assert found(expert_rows, BROAD) == (11, 126, 48, 48), found(expert_rows, BROAD)
# Renamed or reordered, a console keeps its picture: it is the console's, by
# its folder, not its row's.
config = json.loads((MINI / "Emu/M02/config.json").read_text())
(MINI / "Emu/M02/config.json").write_text(json.dumps(dict(config, label="A first", order=0)))
moved = mini(CONSOLE)
assert found(moved, BROAD)[1] == 80 and found(moved, WIDE)[1] == 135, (found(moved, BROAD),
                                                                      found(moved, WIDE))
(MINI / "Emu/M02/config.json").write_text(json.dumps(config))
# From Home into Games, the rows as of Games directly: Home reads nothing
# ahead for a snapshot, and a snapshot never waits for the worker. (Only the
# game counter at the bottom can differ, read by then from Home.)
rows_box = (0, 60, 640, 420)
assert (mini(CONSOLE, "E", start=None).crop(rows_box).tobytes()
        == pictured_rows.crop(rows_box).tobytes())
# Live: Up to the last page, whose selected picture is read and its
# neighbour's stalls (a FIFO that opens only when written to). With no more
# input and no other read finishing, the page is still drawn by its 150 ms
# deadline, not at the next idle tick. The selected one is always held for
# it: a frame drawn meanwhile does not take a finished read.
stalled = OUT / "stalled"
(stalled / "skin").mkdir(parents=True)
for item in ONION_THEME.iterdir():
    if item.name != "skin":
        (stalled / item.name).symlink_to(item)
for item in (ONION_THEME / "skin").iterdir():
    (stalled / "skin" / item.name).symlink_to(item)
(stalled / "consoles/small").mkdir(parents=True)
Image.new("RGB", (40, 30), WIDE).save(stalled / "consoles/small/m39.png")
os.mkfifo(stalled / "consoles/small/m38.png")
(MINI_CONFIG / "console-view.json").write_text('{"games": "list", "list": %s}' % CONSOLE)
fifo = stalled / "consoles/small/m38.png"


def release(process):
    """Let the stalled read end: a writer opened and closed at once gives it
    end of file. Never blocks: with no reader yet, try again until MainUI
    has exited or 5 s have passed."""
    deadline = time.monotonic() + 5
    while process.poll() is None and time.monotonic() < deadline:
        try:
            os.close(os.open(fifo, os.O_WRONLY | os.O_NONBLOCK))
            return
        except OSError as error:
            if error.errno != errno.ENXIO:
                raise
        time.sleep(0.05)


process = subprocess.Popen(
    [str(BUILD / "MainUI-dev"), "--sd-root", str(MINI), "--theme", str(stalled), "--config-dir",
     str(MINI_CONFIG), "--handoff-dir", str(OUT), "--systems", "--input", "U"], cwd=ROOT,
    stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
try:
    for line in process.stderr:
        if line.startswith("[input] done"):
            break
    time.sleep(1)  # the deadline draw happens meanwhile, if at all
finally:
    release(process)
    if process.poll() is None:
        process.send_signal(signal.SIGTERM)
    try:
        log, errors = process.communicate(timeout=10)
    except subprocess.TimeoutExpired:
        process.kill()
        log, errors = process.communicate()
        raise AssertionError("MainUI did not stop: " + errors[-2000:])
assert process.returncode == 0, errors[-2000:]
late = int(re.search(r"miniature-late-draws (\d+)", log).group(1))
late_ms = int(re.search(r"miniature-late-ms (\d+)", log).group(1))
assert late == 1 and 150 <= late_ms <= 400, (
    late, late_ms, re.findall(r"miniature-[a-z-]+ -?\d+", log), errors[-1000:])
# Back from a game, MainUI reopens inside a console's games. B then shows the
# console list only once its pictures are read (or after 150 ms), as the
# carousel shows its first frame: never with folder icons in their place.
# Stopped inside Mini 00's games (the screen saved, as for the GameSwitcher),
# then started again there, and B.
(MINI / "Roms/M00/Game.nes").write_bytes(b"rom")
returned = OUT / "returned"
returned.mkdir()
(MINI_CONFIG / "console-view.json").write_text(
    '{"games": "list", "thumbs": "/mnt/SDCARD/Thumbs", "list": %s}' % CONSOLE)


def stopped(*arguments, keys=None):
    """Run until the keys are done, then a second, then stop as keymon
    would: the screen saved. The run's counters and messages."""
    process = subprocess.Popen(
        [str(BUILD / "MainUI-dev"), "--sd-root", str(MINI), "--theme", str(pictured_theme()),
         "--config-dir", str(MINI_CONFIG), "--handoff-dir", str(returned), *arguments]
        + (["--input", keys] if keys else []), cwd=ROOT, stdout=subprocess.PIPE,
        stderr=subprocess.PIPE, text=True)
    try:
        if keys:
            for line in process.stderr:
                if line.startswith("[input] done"):
                    break
        time.sleep(1)
    finally:
        process.send_signal(signal.SIGTERM)
        try:
            log, errors = process.communicate(timeout=10)
        except subprocess.TimeoutExpired:
            process.kill()
            log, errors = process.communicate()
    assert process.returncode == 0 and "[return] stopped: the screen is saved" in errors, \
        errors[-2000:]
    return log, errors


def counter(log, name):
    return int(re.search(name + r" (\d+)", log).group(1))


stopped(keys="EE")  # Home, Games, Mini 00's games
assert "M00" in (returned / "mainui-screen.json").read_text()
log, errors = stopped(keys="B")  # started again inside them, then B
assert counter(log, "miniature-image-loads") > 0, log[-1000:]
assert counter(log, "miniature-entry-placeholders") == 0, re.findall(r"miniature-[a-z-]+ \d+", log)
assert counter(log, "miniature-entry-timeouts") == 0, re.findall(r"miniature-[a-z-]+ \d+", log)
(MINI / "Roms/M00/Game.nes").unlink()
# Live, with the worker: down past all eighty (forty more for this, over
# the 64 kept) and back, leaving for a console's games and back, then
# stopped while pictures still load; and from Home into Games. Every partial
# frame equals a full frame, and at most 64 pictures are kept.
for i in range(40, 80):
    mini_console(f"M{i:02d}", f"Mini {i:02d}")
(MINI_CONFIG / "console-view.json").write_text(
    '{"games": "list", "thumbs": "/mnt/SDCARD/Thumbs", "list": %s}' % CONSOLE)
(MINI_CONFIG / ".romListRows").write_text("20")
for keys, start in (("D" * 79 + "U" * 79 + "EB" + "DDDD", "--systems"), ("EBDE", "--systems"),
                    ("E", None)):
    process = subprocess.Popen(
        [str(BUILD / "MainUI-dev"), "--sd-root", str(MINI), "--theme", str(pictured_theme()),
         "--config-dir", str(MINI_CONFIG), "--handoff-dir", str(OUT)] + ([start] if start else [])
        + ["--input", keys], cwd=ROOT, env=dict(os.environ, MAINUI_VERIFY_PARTIAL="1"),
        stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    for line in process.stderr:
        if line.startswith("[input] done"):
            break
    time.sleep(1 if keys.startswith("D") else 0)
    process.send_signal(signal.SIGTERM)
    log, errors = process.communicate(timeout=30)
    assert process.returncode == 0 and "differs" not in errors, errors[-2000:]
    loads = int(re.search(r"miniature-image-loads (\d+)", log).group(1))
    assert loads > 0 or not keys.startswith("D"), log[-1000:]
    if keys.startswith("D"):
        evicted = int(re.search(r"miniature-cache-evict (\d+)", log).group(1))
        assert evicted > 0 and loads <= 82 + evicted, (loads, evicted)
(MINI_CONFIG / ".romListRows").unlink()
# Which picture, kept how long, read in which order: the fixture, on the
# cache itself.
with tempfile.TemporaryDirectory(prefix="console-pictures-", dir=BUILD) as directory:
    subprocess.run([str(BUILD / "fixture-console_pictures"), str(ONION_THEME), directory],
                   cwd=ROOT, check=True, timeout=60)
print("listed consoles show the theme's or the thumbs folder's small pictures before "
      "their names with \"row_icon\": \"console\", their names lined up; read in the "
      "background, kept by console")
