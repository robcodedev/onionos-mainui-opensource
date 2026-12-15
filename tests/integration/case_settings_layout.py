# SPDX-License-Identifier: GPL-3.0-only
"""The theme's list.settingsicons "compact" lays Settings out as RedOnion's
Tweaks: icons centred on x 34 at their own size, and every label at x 65,
or 7 px right of the widest icon of the rows listed when that is further,
the same for every row, also those without an icon. Missing, "classic" or
any other value keeps the classic layout, labels at x 80, unchanged; so
does a profile without it. A profile's config.json can set it too."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
from PIL import Image, ImageChops
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="settings-layout-", dir=BUILD))
SD = OUT / "sd"
(SD / ".tmp_update/config").mkdir(parents=True)
# Rows without values, so a label is all that the list color draws there.
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps(
    {"menu": {"settings": True}, "settings": ["display", "language", "about", "shutdown"]}))
ICONS = ["skin/color.png", "skin/icon-language-48.png", "skin/icon-device-info-48.png",
         "skin/icon-Shutdown.png"]
PROFILE = SD / "Saves/CurrentProfile/theme"
THEME = OUT / "theme"
(THEME / "skin").mkdir(parents=True)
# A fallback theme without the rows' icons: the stock theme, less those.
BARE = OUT / "bare"
for path in ONION_THEME.rglob("*"):
    relative = path.relative_to(ONION_THEME)
    if path.is_dir():
        (BARE / relative).mkdir(parents=True, exist_ok=True)
    elif str(relative) not in ICONS:
        (BARE / relative).parent.mkdir(parents=True, exist_ok=True)
        os.symlink(path, BARE / relative)
BASE = json.loads((ONION_THEME / "config.json").read_text())


def icons(widths, glyph=None):
    """Square icons; with glyph, transparent but for a glyph x glyph square
    in their middle, as RedOnion's 48 px pictures."""
    for name, width in zip(ICONS, widths):
        target = THEME / name
        if target.exists():
            target.unlink()
        if width:
            image = Image.new("RGBA", (width, width), (10, 200, 30, 0 if glyph else 255))
            if glyph:
                inset = (width - glyph) // 2
                image.paste((10, 200, 30, 255), (inset, inset, inset + glyph, inset + glyph))
            image.save(target)


MISSING = object()
COMPACT = "compact"


def screen(icons=MISSING, color="#FF0000", fallback=ONION_THEME, profile=None, extra=None):
    """icons: list.settingsicons; extra: more of the theme's config.json."""
    config = json.loads(json.dumps(BASE))
    config.setdefault("list", {})["color"] = color
    if icons is not MISSING:
        config["list"]["settingsicons"] = icons
    for key, value in (extra or {}).items():
        config.setdefault(key, {}).update(value)
    (THEME / "config.json").write_text(json.dumps(config))
    if profile is None:
        if (PROFILE / "config.json").exists():
            (PROFILE / "config.json").unlink()
    else:
        PROFILE.mkdir(parents=True, exist_ok=True)
        (PROFILE / "config.json").write_text(json.dumps(profile))
    target = OUT / "shot.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(THEME),
                    "--fallback", str(fallback), "--input", "E", "--snapshot", str(target)],
                   cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB")


def starts(icons=MISSING, fallback=ONION_THEME, profile=None):
    """Where each row's label starts: the first column that changes with
    the list color."""
    red = screen(icons, "#FF0000", fallback, profile)
    green = screen(icons, "#00FF00", fallback, profile)
    found = []
    for row in range(4):
        top = 60 + 60 * row
        box = ImageChops.difference(red, green).crop((0, top, 600, top + 60)).getbbox()
        assert box, row
        found.append(box[0])
    return found


icons([28, 28, 28, 28])
classic = starts()
# Each label's first column: x 80 and its first letter's bearing.
assert all(80 <= x <= 84 for x in classic), classic
# Missing, "classic" or anything else: the same screen, labels where stock has them.
plain = screen().tobytes()
for value in ("classic", "Compact", "", 1, None, True, ["compact"], {"compact": True}):
    assert screen(value).tobytes() == plain, value
# Other spellings and places are not read.
for extra in ({"list": {"settingsIcons": "compact"}}, {"settings": {"iconLayout": "compact"}},
              {"settings": {"settingsicons": "compact"}}):
    assert screen(extra=extra).tobytes() == plain, extra
# Compact: 15 px further left with 28 px icons, every row alike.
compact = starts(COMPACT)
assert compact == [x - 15 for x in classic], (compact, classic)
# Icons are centred on x 34: a 28 px one from x 20, as classic draws it.
icons([28, 28, 28, 28])
before, after = screen(), screen(COMPACT)
assert before.crop((0, 60, 60, 300)).tobytes() == after.crop((0, 60, 60, 300)).tobytes()
# A 48 px picture with a 28 px icon in its middle, as RedOnion's: drawn from
# x 10, its icon where a 28 px one is, and the names at x 65.
plain28 = after
icons([48, 48, 48, 48], glyph=28)
assert screen(COMPACT).crop((0, 60, 60, 300)).tobytes() == \
    plain28.crop((0, 60, 60, 300)).tobytes()
assert starts(COMPACT) == compact
# The widest icon of the rows moves every name right when it would reach
# them: 7 px right of it, so x 66 for 50 px and x 73 for 64 px.
icons([28, 50, 28, 28])
assert starts(COMPACT) == [x + 1 for x in compact]
icons([28, 64, 28, 28])
assert starts(COMPACT) == [x + 8 for x in compact]
# Rows without icons, here or in the fallback theme: as for 28 px icons.
icons([28, 0, 0, 28])
assert starts(COMPACT, fallback=BARE) == compact
icons([0, 0, 0, 0])
assert starts(COMPACT, fallback=BARE) == compact
# Classic keeps every icon at x 20: a 50 px one too.
icons([28, 50, 28, 28])
classic50 = screen()
green = [x for x in range(0, 120) if classic50.getpixel((x, 150)) == (10, 200, 30)]
assert green and min(green) == 20 and max(green) == 69, (min(green), max(green))
compact50 = screen(COMPACT)
green = [x for x in range(0, 120) if compact50.getpixel((x, 150)) == (10, 200, 30)]
assert green and min(green) == 9 and max(green) == 58, (min(green), max(green))
# The profile's config.json can set it.
icons([28, 28, 28, 28])
assert starts(profile={"list": {"settingsicons": "compact"}}) == compact
print("Settings labels start nearer their icons with list.settingsicons compact")
