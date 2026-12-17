# SPDX-License-Identifier: GPL-3.0-only
"""Info in the Apps context menu, in the list and the grid alike: offered
after Launch and Add to favorites only for an app whose description has
something besides spaces, tabs and line breaks. It shows the description
over Apps, titled with the app's name, a page of it at a time: with the
theme's modern dialogs, in the size a short message's text has, on
skin/pop-bg.png, or on the plain panel. Up and Down scroll a line, Left,
Right, L2 and R2 a page, never past either end, and a long text's popup
keeps its size to the last page; a short one does not move. A, B or Select
close it, back on the same app and page; other keys do nothing.
It never launches anything, and X and Y do nothing while it is open.
Select and Menu open the menu as before, Launch and the Favorite rows act
as before, and so do X and Y with "fav"."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="app-info-", dir=BUILD))
SD = OUT / "sd"
CONFIG = SD / ".tmp_update/config"
HANDOFF = OUT / "handoff"
CONFIG.mkdir(parents=True)
(SD / "Roms").mkdir()
(CONFIG / "main-menu.json").write_text(json.dumps({"menu": {"apps": True}}))
VIEW = CONFIG / "console-view.json"
KEYMAP = CONFIG / "keymap.json"
FAVORITES = SD / "Roms/favourite.json"
LONG = ("A music player.\nIt reads MP3, OGG and FLAC files and keeps a playlist of its own.\n\n"
        "Ünïcödé: 音楽 Ελληνικά. " + " ".join(f"Line filler {i}." for i in range(60)))
# By name: Alpha, Bravo, Charlie, Delta, Echo, then Foxtrot to Juliet
# without descriptions, so the grid has a second page with Kilo on it.
APPS = {"Alpha": LONG, "Bravo": " \t\n \r\n", "Charlie": None, "Delta": "Short.",
        "Echo": "", "Kilo": "Kilo's own description."}
for name in ("Foxtrot", "Golf", "Hotel", "India", "Juliet"):
    APPS[name] = None
for name, description in APPS.items():
    (SD / "App" / name).mkdir(parents=True)
    config = dict(label=name, launch="launch.sh")
    if description is not None:
        config["description"] = description
    (SD / "App" / name / "config.json").write_text(json.dumps(config))
STYLED = OUT / "modern"
STYLED.mkdir()
theme_config = json.loads((ONION_THEME / "config.json").read_text())
theme_config["dialog"] = {"style": "modern"}
(STYLED / "config.json").write_text(json.dumps(theme_config))
PLAIN = OUT / "plain"  # pop-bg.png too small to use: the plain panel
(PLAIN / "skin").mkdir(parents=True)
shutil.copy(ONION_THEME / "config.json", PLAIN / "config.json")
Image.new("RGB", (20, 20), (90, 0, 0)).save(PLAIN / "skin/pop-bg.png")


def shot(actions, theme=ONION_THEME, handoff=False, elapsed=None):
    target = OUT / "shot.bmp"
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(theme),
               "--input", actions, "--snapshot", str(target)]
    if elapsed is not None:
        command += ["--elapsed", str(elapsed)]
    if theme != ONION_THEME:
        command += ["--fallback", str(ONION_THEME)]
    if handoff:
        shutil.rmtree(HANDOFF, ignore_errors=True)
        HANDOFF.mkdir()
        command += ["--handoff-dir", str(HANDOFF)]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB").tobytes()


def launched(actions):
    """The app the actions launch, or None."""
    shot(actions, handoff=True)
    path = HANDOFF / "cmd_to_run.sh"
    if not path.exists():
        return None
    command = path.read_text()
    return next(name for name in APPS if f"/App/{name}/launch.sh" in command)


def favorites():
    if not FAVORITES.exists():
        return []
    return [json.loads(line)["label"] for line in FAVORITES.read_text().splitlines()
            if line.strip()]


for mode in ("list", "grid"):
    VIEW.write_text(json.dumps({"apps": mode}))
    # Moving to the n-th app: down the list, along the grid's first row.
    to = {name: ("D" if mode == "list" else "R") * i for i, name in enumerate(sorted(APPS))}
    to["Kilo"] = "D" * 10 if mode == "list" else "2RR"
    # The menu: Launch, Add to favorites, then Info only with a description
    # to show. Down twice then A is Info with three rows, Launch with two.
    for name in APPS:
        has_info = name in ("Alpha", "Delta", "Kilo")
        assert launched("E" + to[name] + "SDDA") == (None if has_info else name), (mode, name)
    assert launched("E" + to["Alpha"] + "SA") == "Alpha", mode
    # Info: over Apps, never a launch; A, B and Select close it, back on the
    # same app and page, as Menu does too (it sends Select).
    for name in ("Alpha", "Delta", "Kilo"):
        apps = shot("E" + to[name])
        info = shot("E" + to[name] + "SDDA")
        assert info != apps and info != shot("E" + to[name] + "S"), (mode, name)
        for close in ("A", "B", "S"):
            assert shot("E" + to[name] + "SDDA-A" + close) == apps, (mode, name, close)
        assert launched("E" + to[name] + "SDDA-AA") is None, (mode, name)
        assert launched("E" + to[name] + "SDDA-AA-AA") == name, (mode, name)
    # A repeat is another keydown without a release. Opening Info, closing
    # it, or changing the Favorite must never become a launch by holding.
    flag = CONFIG / ".swapab"
    for confirm in ("A", "B"):
        if confirm == "B":
            flag.touch()
        release = "-" + confirm
        repeats = ("+" + confirm) * 2
        opened = "E-ESDD" + confirm
        assert shot(opened + repeats) == shot(opened), (mode, confirm)
        assert launched(opened + repeats) is None
        closed = opened + release + confirm
        assert launched(closed + repeats) is None
        assert launched(closed + release + confirm) == "Alpha"
        for expected in (["Alpha"], []):
            assert launched("E-ESD" + confirm + repeats) is None
            assert favorites() == expected, (mode, confirm)
        flag.unlink(missing_ok=True)
    # Its title is the app's name: the same text under another name shows
    # differently.
    (SD / "App/Kilo/config.json").write_text(json.dumps(dict(
        label="Kilo", launch="launch.sh", description="Short.")))
    assert shot("E" + to["Kilo"] + "SDDA") != shot("E" + to["Delta"] + "SDDA"), mode
    (SD / "App/Kilo/config.json").write_text(json.dumps(dict(
        label="Kilo", launch="launch.sh", description=APPS["Kilo"])))
    # A long description scrolls, in each style; a short one does not move.
    # (In scripts 1 and 2 are L1 and R1, 3 and 4 L2 and R2.)
    for theme in (ONION_THEME, STYLED, PLAIN):
        opened = "E" + to["Delta"] + "SDDA"
        first = shot(opened, theme)
        for key in "UDLR1234":
            assert shot(opened + key, theme) == first, (mode, theme, "Delta", key)
        opened = "E" + to["Alpha"] + "SDDA"
        first = shot(opened, theme)
        down = shot(opened + "D", theme)
        page = shot(opened + "R", theme)
        assert len({first, down, page}) == 3, (mode, theme)
        for keys, same in (("U", first), ("DU", first), ("12", first), ("4", page),
                           ("43", first), ("RL", first), ("R3", first), ("DD+D-DUU", down)):
            assert shot(opened + keys, theme) == same, (mode, theme, keys)
        # The end: past the last page is the last page; Up leaves it.
        last = shot(opened + "R" * 30, theme)
        assert last not in (first, page) and shot(opened + "R" * 31 + "D4", theme) == last
        assert shot(opened + "R" * 30 + "U", theme) != last, (mode, theme)
        # The same size to the last page: its edge, left of any text, as
        # on the first.
        with Image.frombytes("RGB", (640, 480), first) as a, \
                Image.frombytes("RGB", (640, 480), last) as b:
            assert [a.getpixel((30, y)) for y in range(480)] == \
                [b.getpixel((30, y)) for y in range(480)], (mode, theme)
        # Closed, back on the same app; opened again, at its start.
        assert shot(opened + "RRB", theme) == shot("E" + to["Alpha"], theme), (mode, theme)
        assert shot(opened + "R-A" + "A-A" + "SDDA", theme) == first, (mode, theme)
        assert launched(opened + "DRR4U3") is None and favorites() == [], (mode, theme)
    # Modern: the text in the title's size, as a short message's. Alpha's
    # title and first line both start with a capital A: the same height.
    shot("E" + to["Alpha"] + "SDDA", STYLED)
    with Image.open(OUT / "shot.bmp") as image:
        image = image.convert("RGB")
        rows = [y for y in range(0, 480)
                if any(sum(image.getpixel((x, y))) > 450 for x in range(94, 112))]
    blocks = []
    for y in rows:
        if blocks and y == blocks[-1][1] + 1:
            blocks[-1][1] = y
        else:
            blocks.append([y, y])
    assert len(blocks) > 2 and blocks[0][1] - blocks[0][0] == blocks[1][1] - blocks[1][0], blocks
    # Under Info, the list's long description stays still.
    (CONFIG / ".romListTitleScroll").write_text("100,200")
    alpha = "E" + to["Alpha"] + "SDDA"
    assert shot(alpha, elapsed=50) == shot(alpha, elapsed=1500), mode
    (CONFIG / ".romListTitleScroll").unlink()
    # Favorites from the menu, as before: Add, then Remove Favorite.
    assert launched("E" + to["Delta"] + "SDA") is None and favorites() == ["Delta"], mode
    shot("E" + to["Delta"] + "SDA")
    assert favorites() == [], mode
    # X and Y with "fav" act as before, and do nothing while Info is open.
    KEYMAP.write_text(json.dumps({"mainui_button_x": "fav", "mainui_button_y": "fav"}))
    shot("E" + to["Delta"] + "Y")
    assert favorites() == ["Delta"], mode
    shot("E" + to["Delta"] + "X")
    assert favorites() == [], mode
    info = shot("E" + to["Alpha"] + "SDDA")
    for key in ("X", "Y"):
        assert shot("E" + to["Alpha"] + "SDDA" + key) == info and favorites() == [], (mode, key)
    KEYMAP.unlink()
print("Info shows an app's description over Apps, in the list and the grid")
