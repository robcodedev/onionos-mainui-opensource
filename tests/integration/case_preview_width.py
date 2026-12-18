# SPDX-License-Identifier: GPL-3.0-only
"""preview.json's "width", a whole number of px from 160 to 480: the preview
pane takes that width from the right edge, y 60 to 419. Covers are scaled
down, never up, to fit it by 360 px, keeping their proportions, and centred
in it; the theme's preview background, at its own size against the right
edge, is cut to it, above the footer and beneath it. While a cover shows, a
list's rows stop at the pane: icons, titles and Favorite marks. The
selection bar keeps the whole row, as without a width, beneath the preview;
with "clipselection" it ends at the pane, with or without a width. "valign"
moves the cover alone to the top or bottom of its band.
Without a valid width everything is as before, which is not the same as 250.
Game Info's cover is as before at every width. With a width, the covers kept
take at most what 32 legacy ones can."""
import json
import os
from pathlib import Path
import re
import shutil
import signal
import subprocess
import tempfile
import time
from PIL import Image, ImageChops
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="preview-width-", dir=BUILD))
SD = OUT / "sd"
CONFIG = SD / ".tmp_update/config"
ROMS = SD / "Roms/FC"
for directory in ("Emu/FC", "Roms/FC/Imgs", ".tmp_update/config"):
    (SD / directory).mkdir(parents=True)
(SD / "Emu/FC/config.json").write_text(json.dumps(dict(
    label="NES", rompath="../../Roms/FC", imgpath="../../Roms/FC/Imgs", launch="launch.sh",
    extlist="nes")))
STYLE = CONFIG / "preview.json"
RED, BLUE, GREEN, HALF = (200, 40, 40), (40, 40, 200), (40, 200, 40), (230, 230, 20)
# Rows by name: a landscape cover, a portrait one, a small one, one half
# transparent, then a game without a cover with a long title.
COVERS = {"A landscape": ((640, 480), RED), "B portrait": ((600, 900), BLUE),
          "C small": ((200, 200), GREEN), "D half": ((300, 300), HALF)}
for name, (size, fill) in COVERS.items():
    (ROMS / (name + ".nes")).write_bytes(b"rom")
    image = Image.new("RGBA", size, fill + (255,))
    if name == "D half":
        image.paste((0, 0, 0, 0), (0, 0, size[0], size[1] // 2))
    image.save(ROMS / "Imgs" / (name + ".png"))
(ROMS / ("E without a cover and with a title long enough to run past the pane at any "
         "width.nes")).write_bytes(b"rom")
THEME = OUT / "theme"
shutil.copytree(ONION_THEME, THEME, symlinks=True)


def style(value):
    STYLE.unlink(missing_ok=True)
    if value is not None:
        STYLE.write_text(value if isinstance(value, str) else json.dumps(value))


def shot(keys="", width=None, theme=ONION_THEME, elapsed=0):
    if width is not None:
        style({"width": width})
    target = OUT / "shot.bmp"
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(theme),
               "--system", "NES", "--elapsed", str(elapsed), "--snapshot", str(target)]
    if theme != ONION_THEME:
        command += ["--fallback", str(ONION_THEME)]
    if keys:
        command += ["--input", keys]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB")


def box(image, fill, area=(0, 0, 640, 480)):
    data = image.crop(area).tobytes()
    width = area[2] - area[0]
    points = [(i // 3 % width, i // 3 // width) for i in range(0, len(data), 3)
              if tuple(data[i:i + 3]) == fill]
    if not points:
        return None
    xs, ys = [p[0] for p in points], [p[1] for p in points]
    return area[0] + min(xs), area[1] + min(ys), area[0] + max(xs) + 1, area[1] + max(ys) + 1


def fitted(size, width):
    w, h = size
    if w <= width and h <= 360:
        return w, h
    if h * width // w <= 360:
        return width, max(1, h * width // w)
    return max(1, w * 360 // h), 360


# Without a valid width: as before, byte for byte. 250 is not the default.
style(None)
legacy = {keys: shot(keys).tobytes() for keys in ("", "D", "DD", "DDDD")}
for value in ({}, {"width": 159}, {"width": 481}, {"width": 320.5}, {"width": "320"},
              {"width": True}, {"width": None}, {"width": [320]}, {"width": -320},
              {"style": "classic"}, "{not json", "[320]"):
    style(value)
    for keys, expected in legacy.items():
        assert shot(keys).tobytes() == expected, (value, keys)
assert shot("", 250).tobytes() != legacy[""]
# With classic or rounded alike, and an arbitrary width such as 315.
for width in (160, 200, 250, 300, 315, 320, 400, 480):
    edge = 640 - width
    for keys, (name, (size, fill)) in zip(("", "D", "DD"), COVERS.items()):
        image = shot(keys, width)
        w, h = fitted(size, width)
        found = box(image, fill, (edge, 60, 640, 420))
        x, y = edge + (width - w) // 2, 60 + (360 - h) // 2
        assert found == (x, y, x + w, y + h), (width, name, found, (x, y, x + w, y + h))
        assert box(image, fill, (0, 0, edge, 480)) is None, (width, name)
    # Transparency kept: only the lower half shows, ending at the cover's
    # bottom. The row where the halves meet can come out blended, depending
    # on the SDL build, so the half may be one row shorter.
    image = shot("DDD", width)
    w, h = fitted((300, 300), width)
    x, y = edge + (width - w) // 2, 60 + (360 - h) // 2
    found = box(image, HALF, (edge, 60, 640, 420))
    assert found and (found[0], found[2], found[3]) == (x, x + w, y + h), (width, found)
    assert h - h // 2 - 1 <= found[3] - found[1] <= h - h // 2, (width, found)
    assert box(image, HALF, (edge, 60, 640, y + h // 2 - 1)) is None, (width, found)

# A game without a cover has the whole width, as without a width.
SELECTION = shot().getpixel((10, 75))
for width in (160, 320, 480):
    assert shot("DDDD", width).tobytes() == legacy["DDDD"], width

# The selection bar keeps the whole row while a cover shows, beneath the
# preview: a bar of its own colors, a see-through preview background, and the
# bar's pixels wherever the cover is not, in the pane as beside it, with 250
# as without a width (whose covers are placed otherwise).
BARS = OUT / "bars"
shutil.copytree(ONION_THEME, BARS, symlinks=True)
Image.new("RGBA", (250, 420), (0, 0, 0, 0)).save(BARS / "skin/preview-bg.png")
BAR, END, SEE = (250, 0, 250), (0, 250, 120), (120, 0, 0)


def bar(see_through):
    # A decorative end, and a half see-through stretch, which must blend once.
    image = Image.new("RGBA", (640, 60), BAR + (255,))
    image.paste(END + (255,), (600, 0, 640, 60))
    if see_through:
        image.paste(SEE + (128,), (450, 0, 560, 60))
    image.save(BARS / "skin/bg-list-s.png")


def selected_row(image, keys):
    top = 60 + len(keys) * 60
    return top, image.crop((0, top, 640, top + 60))


bar(False)
for width in (None, 160, 250, 320, 480):
    edge = 640 - (width or 250)
    shown = 0
    for keys, (name, (size, fill)) in zip(("", "D", "DD", "DDD"), COVERS.items()):
        image = shot(keys, width, BARS)
        top, row = selected_row(image, keys)
        cover = box(image, fill, (edge, 60, 640, 420)) or (0, 0, 0, 0)
        covered = 0
        for x in range(edge, 640):
            for y in range(top, top + 60):
                if cover[0] <= x < cover[2] and cover[1] <= y < cover[3]:
                    covered += 1
                    continue
                assert row.getpixel((x, y - top)) == (END if x >= 600 else BAR), \
                    (width, name, x, y, row.getpixel((x, y - top)))
        shown += (640 - edge) * 60 - covered
    # Some of the bar shows in the pane, beside the smaller covers.
    assert shown > 0, width
# Half see-through: blended once over what is beneath, in the pane where no
# cover is (the first row, above the landscape cover; beneath it, the same
# point with the small cover's row selected).
bar(True)
for width in (160, 320):
    under = shot("DD", width, BARS).getpixel((500, 90))
    blended = shot("", width, BARS).getpixel((500, 90))
    expected = [(s * 128 + u * 127) / 255 for s, u in zip(SEE, under)]
    assert all(abs(b - e) <= 2 for b, e in zip(blended, expected)), (width, blended, expected)
# "clipselection": true ends the bar at the pane while a cover shows, with a
# width or without one, then at the theme's pane: its 250 px see-through
# background, or a 400 px one. Only the bar changes, and only there.
bar(False)
for width, panel in ((None, 250), (None, 400), (250, 250), (320, 250), (480, 250)):
    Image.new("RGBA", (panel, 420), (0, 0, 0, 0)).save(BARS / "skin/preview-bg.png")
    edge = 640 - (width or panel)
    base = {"width": width} if width else {}
    for extra in ({}, {"style": "rounded"}):
        changes = 0
        for keys in ("", "DD"):
            top = 60 + len(keys) * 60
            style(dict(base, **extra))
            full = shot(keys, None, BARS)
            style(dict(base, clipselection=True, **extra))
            clipped = shot(keys, None, BARS)
            found = ImageChops.difference(full, clipped).getbbox()
            assert found is None or (found[0] >= edge and found[1] >= top and
                                     found[3] <= top + 60), (width, panel, keys, found)
            changes += found is not None
            assert not box(clipped, BAR, (edge, top, 640, top + 60)), (width, panel, keys)
            assert not box(clipped, END, (edge, top, 640, top + 60)), (width, panel, keys)
            assert clipped.getpixel((edge - 1, top + 2)) == BAR, (width, panel, keys)
        # The small cover leaves some of the bar in the pane to take away.
        assert changes, (width, panel, extra)
    # No cover: as without it. Over the preview: the whole bar, as without it.
    style(dict(base, clipselection=True))
    clipped = shot("DDDD", None, BARS)
    style(base)
    assert clipped.tobytes() == shot("DDDD", None, BARS).tobytes(), (width, panel)
    for keys in ("", "DD"):
        style(dict(base, selectedontop=True, clipselection=True))
        clipped = shot(keys, None, BARS)
        style(dict(base, selectedontop=True))
        assert clipped.tobytes() == shot(keys, None, BARS).tobytes(), (width, panel, keys)
# A preview background wider than 480 px, without a width, puts the cover
# over the list: the bar is as without "clipselection", byte for byte.
for panel in (480, 500, 640):
    Image.new("RGBA", (panel, 420), (0, 0, 0, 0)).save(BARS / "skin/preview-bg.png")
    differ = 0
    for keys in ("", "D", "DD", "DDD"):
        style({"clipselection": True})
        clipped = shot(keys, None, BARS)
        style(None)
        whole = shot(keys, None, BARS)
        if panel == 480:
            # 160 px left: still clipped there, as with the widest width.
            differ += clipped.tobytes() != whole.tobytes()
            top = 60 + len(keys) * 60
            assert not box(clipped, BAR, (160, top, 640, top + 60)), keys
        else:
            assert clipped.tobytes() == whole.tobytes(), (panel, keys)
    assert differ or panel != 480
Image.new("RGBA", (250, 420), (0, 0, 0, 0)).save(BARS / "skin/preview-bg.png")
# Without the theme's bar: the gray fill, the whole row too, or to the pane
# with "clipselection".
(BARS / "skin/bg-list-s.png").unlink()
style({"width": 320})
target = OUT / "fill.bmp"
subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(BARS),
                "--fallback", str(BARS), "--system", "NES", "--elapsed", "0", "--snapshot",
                str(target)], cwd=ROOT, check=True, timeout=30, capture_output=True)
with Image.open(target) as image:
    filled = image.convert("RGB")
assert filled.getpixel((630, 75)) == (68, 68, 68), filled.getpixel((630, 75))
assert filled.getpixel((330, 75)) == (68, 68, 68), filled.getpixel((330, 75))
style({"width": 320, "clipselection": True})
subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(BARS),
                "--fallback", str(BARS), "--system", "NES", "--elapsed", "0", "--snapshot",
                str(target)], cwd=ROOT, check=True, timeout=30, capture_output=True)
with Image.open(target) as image:
    filled = image.convert("RGB")
assert filled.getpixel((310, 62)) == (68, 68, 68), filled.getpixel((310, 62))
assert filled.getpixel((330, 75)) != (68, 68, 68) and filled.getpixel((630, 75)) != (68, 68, 68)
# A Favorite's mark stays clear of the pane: in the row, left of the pane's
# edge, as it is left of the cover's 250 px without a width.
KEYMAP = CONFIG / "keymap.json"
KEYMAP.write_text(json.dumps({"mainui_button_y": "fav"}))
MARK = Image.open(ONION_THEME / "skin/ic-favorite-mark.png")
style(None)
shot("Y")
assert (SD / "Roms/favourite.json").exists()
for width in (None, 320, 480):
    marked = shot("", width)
    (SD / "Roms/favourite.json").rename(OUT / "favourite.json")
    plain = shot("", width)
    (OUT / "favourite.json").rename(SD / "Roms/favourite.json")
    diff = [x for x in range(640) for y in range(60, 120)
            if marked.getpixel((x, y)) != plain.getpixel((x, y))]
    # The mark ends 20 px left of the pane (the title before it shortens).
    right = 640 - (width or 250) - 20
    assert diff and right - 8 <= max(diff) < right, (width, max(diff), right)
(SD / "Roms/favourite.json").unlink()
# A marked game without a cover: no pane, so its mark keeps stock's place,
# left of the cover's 250 px, at any width, and its title the room before.
shot("DDDDY")
for width in (None, 320, 480):
    style(None)
    marked = shot("DDDD", width)
    (SD / "Roms/favourite.json").rename(OUT / "favourite.json")
    plain = shot("DDDD", width)
    (OUT / "favourite.json").rename(SD / "Roms/favourite.json")
    # The mark's own pixels: its opaque colors, where the plain row differs.
    ink = {MARK.convert("RGBA").getpixel((x, y))[:3] for x in range(MARK.width)
           for y in range(MARK.height) if MARK.convert("RGBA").getpixel((x, y))[3] == 255}
    spots = [x for x in range(640) for y in range(300, 360)
             if marked.getpixel((x, y)) in ink and marked.getpixel((x, y)) != plain.getpixel((x, y))]
    assert spots and 370 - 8 <= max(spots) < 370, (width, spots and max(spots))
KEYMAP.unlink()
(SD / "Roms/favourite.json").unlink()

# The theme's preview background: at its own size against the right edge,
# cut to the pane; narrower, the theme's background beside it; 420 px tall,
# its rows 360 to 419 beneath the footer, cut the same way.
PANEL = (10, 120, 220)
# A see-through footer bar, so what is beneath it shows.
Image.new("RGBA", (640, 60), (0, 0, 0, 0)).save(THEME / "skin/tips-bar-bg.png")
for panel_width in (200, 400):
    Image.new("RGB", (panel_width, 440), PANEL).save(THEME / "skin/preview-bg.png")
    for width in (160, 320, 480):
        edge = 640 - width
        image = shot("DDDD", None, THEME)  # no cover: no background
        assert box(image, PANEL) is None
        image = shot("", width, THEME)
        left = max(edge, 640 - panel_width)
        # Beneath the footer from its left end or the pane's; never left of it.
        assert box(image, PANEL, (0, 420, 640, 480)) == (left, 420, 640, 480), \
            (panel_width, width, box(image, PANEL))
        assert box(image, PANEL, (0, 0, left, 480)) is None, (panel_width, width)
        if 640 - panel_width > edge:
            # Below the selected row, whose bar reaches into the pane.
            gap = image.crop((edge, 120, 640 - panel_width, 420)).tobytes()
            assert not any(tuple(gap[i:i + 3]) == SELECTION for i in range(0, len(gap), 3))
# Rounded: the underlay stays within the pane.
UNDER = (0, 255, 255)
style({"style": "rounded", "color": "#00FFFF", "opacity": 100, "padding": 16, "width": 480})
image = shot("", None, THEME)
assert box(image, UNDER) is not None
assert box(image, UNDER, (0, 0, 160, 480)) is None and box(image, UNDER, (0, 420, 640, 480)) is None
(THEME / "skin/preview-bg.png").unlink()

# Game Info: its cover as without a width, whatever the width, also for a
# cover the list scaled down further or not as far.
style(None)
details = {keys: shot(keys).tobytes() for keys in ("R", "DR", "DDR", "DDDR", "RD", "RDD")}
for width in (160, 200, 320, 480):
    style({"width": width})
    for keys, expected in details.items():
        assert shot(keys).tobytes() == expected, (width, keys)

# "valign": "top" or "bottom" moves the cover alone, with or without a
# width, classic or rounded; "center" is as without it, byte for byte. A
# visible underlay keeps up to its padding from that edge.
PANEL_EDGE = 640 - Image.open(ONION_THEME / "skin/preview-bg.png").width
for width in (None, 320):
    for extra, inset in (({}, 0), ({"style": "rounded", "padding": 16, "opacity": 100}, 16),
                         ({"style": "rounded"}, 6), ({"style": "rounded", "opacity": 0}, 0),
                         ({"style": "rounded", "padding": 0}, 0)):
        base = dict(extra, **({"width": width} if width else {}))
        edge = 640 - width if width else PANEL_EDGE
        for keys, (name, (size, fill)) in zip(("", "D", "DD", "DDD"), COVERS.items()):
            style(base)
            centred = shot(keys)
            style(dict(base, valign="center"))
            assert shot(keys).tobytes() == centred.tobytes(), (width, extra, name)
            found = box(centred, fill, (0, 60, 640, 420))
            # The picture's height: the half see-through one shows its lower
            # half, ending where the picture does.
            heights = [h for h in range(1, 361) if 60 + (360 - h) // 2 + h == found[3]]
            if name != "D half":
                heights = [found[3] - found[1]]
            h = heights[0]
            top = 60 + (360 - h) // 2
            for valign in ("top", "bottom"):
                style(dict(base, valign=valign))
                image = shot(keys)
                gap = min(inset, 360 - h)
                want = 60 + gap if valign == "top" else 420 - h - gap
                moved = (found[0], found[1] + want - top, found[2], found[3] + want - top)
                assert box(image, fill, (0, 60, 640, 420)) == moved, \
                    (width, extra, name, valign, box(image, fill), moved)
                # Header, footer, the preview background beneath it and the
                # rows beside the pane: as centred.
                for area in ((0, 0, 640, 60), (0, 420, 640, 480), (0, 60, edge, 420)):
                    assert image.crop(area).tobytes() == centred.crop(area).tobytes(), \
                        (width, extra, name, valign, area)
        # No cover: as without "valign".
        style(dict(base, valign="bottom"))
        bottom = shot("DDDD")
        style(base)
        assert bottom.tobytes() == shot("DDDD").tobytes(), (width, extra)

# Live, with a width: a long title scrolling beside a cover redraws only
# its row, each frame as a full frame.
(CONFIG / ".romListTitleScroll").write_text("100,200")
for name in list(COVERS)[:1]:
    long_name = name + " with a title long enough to scroll beside a wide pane"
    (ROMS / (name + ".nes")).rename(ROMS / (long_name + ".nes"))
    (ROMS / "Imgs" / (name + ".png")).rename(ROMS / "Imgs" / (long_name + ".png"))
for cache in ROMS.glob("*cache*"):
    cache.unlink()
handoff = OUT / "handoff"
handoff.mkdir()
# Previews off too ("enabled": false): the title's whole row.
for clip, valign, on in ((False, "center", True), (True, "center", True),
                         (False, "bottom", True), (True, "top", False)):
    style({"width": 320, "clipselection": clip, "valign": valign, "enabled": on})
    process = subprocess.Popen([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                                str(ONION_THEME), "--system", "NES", "--handoff-dir",
                                str(handoff)], cwd=ROOT,
                               env=dict(os.environ, MAINUI_VERIFY_PARTIAL="1"),
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    try:
        time.sleep(2.5)
    finally:
        process.send_signal(signal.SIGTERM)
        log, errors = process.communicate(timeout=10)
    assert process.returncode == 0 and "differs" not in errors, (clip, valign, errors[-2000:])
    assert int(re.search(r"verified-partial (\d+)", log).group(1)) > 0, (clip, valign,
                                                                          log[-1000:])
(CONFIG / ".romListTitleScroll").unlink()

# The covers kept: with a width of 480, forty large covers in a row take
# more than 32 legacy ones can, so older ones go; without a width, none
# goes for that.
shutil.rmtree(ROMS)
(ROMS / "Imgs").mkdir(parents=True)
for i in range(40):
    (ROMS / f"Game {i:02}.nes").write_bytes(b"rom")
    Image.new("RGB", (960, 720), (i * 5, 100, 100)).save(ROMS / "Imgs" / f"Game {i:02}.png")


def evictions(width):
    """Read each of the forty covers, as a snapshot does, one after another."""
    style(None if width is None else {"width": width})
    result = subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                             str(ONION_THEME), "--system", "NES", "--input", "D" * 39,
                             "--snapshot", str(OUT / "shot.bmp")],
                            cwd=ROOT, check=True, timeout=60, capture_output=True, text=True)
    return int(re.search(r"preview-budget-evictions (\d+)", result.stdout).group(1))


# 691,200 bytes each: some 16 fit, so most of the other 24 go.
assert evictions(None) == 0
assert evictions(480) >= 20
# The cover shown after them is still the selected game's.
image = shot("D" * 39, 480)
assert box(image, (39 * 5, 100, 100), (160, 60, 640, 420)) == (160, 60, 640, 420)
print("preview.json width: the pane, its covers, the rows beside it and Game Info")
