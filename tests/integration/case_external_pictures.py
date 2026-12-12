# SPDX-License-Identifier: GPL-3.0-only
"""A collection's pictures are named after its Emu folder, lowercased, like
any console's: Emu/AllGames has the theme's consoles/allgames.png in the
carousel and skin/header/consoles/allgames.png in its left header. Without
them, the carousel shows the icon in its config.json, as the grid does."""
import json
from pathlib import Path
import shutil
import sqlite3
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="external-pictures-", dir=BUILD))
SD = OUT / "sd"
CONFIG = OUT / "config"
THEME = OUT / "theme"
CAROUSEL, HEADER, ICON = (40, 200, 90), (200, 40, 160), (230, 150, 20)
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps({"menu": dict(games=True)}))
# The collection's one game is a GBA console's.
for folder in ("Emu/GBA", "Roms/GBA", "Emu/AllGames"):
    (SD / folder).mkdir(parents=True)
(SD / "Emu/GBA/config.json").write_text(json.dumps(dict(
    label="Game Boy Advance", rompath="../../Roms/GBA", launch="launch.sh", extlist="gba")))
(SD / "Roms/GBA/Alpha.gba").write_bytes(b"rom")
Image.new("RGB", (80, 60), ICON).save(SD / "Emu/AllGames/icon.png")
(SD / "Emu/AllGames/config.json").write_text(json.dumps(dict(
    label="All games", rompath="../../App/Games/Library", launch="launch.sh", icon="icon.png",
    externalcache=1)))
(SD / "App/Games/Library").mkdir(parents=True)
with sqlite3.connect(SD / "App/Games/Library/Library_cache6.db") as db:
    db.execute("CREATE TABLE 'Library_roms' (id INTEGER PRIMARY KEY AUTOINCREMENT,disp TEXT NOT "
               "NULL,path TEXT NOT NULL,imgpath TEXT NOT NULL,type INTEGER DEFAULT 0,ppath TEXT "
               "NOT NULL,pinyin TEXT NOT NULL,cpinyin TEXT NOT NULL)")
    db.execute("INSERT INTO Library_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) VALUES "
               "('Alpha','/mnt/SDCARD/Emu/GBA/launch.sh:Alpha.gba','',0,'.','','')")
CONFIG.mkdir()
(THEME / "consoles").mkdir(parents=True)
(THEME / "skin/header/consoles").mkdir(parents=True)
config = json.loads((ONION_THEME / "config.json").read_text())
config["title"]["align"] = "left"
(THEME / "config.json").write_text(json.dumps(config))
Image.new("RGB", (200, 150), CAROUSEL).save(THEME / "consoles/allgames.png")
Image.new("RGB", (32, 32), HEADER).save(THEME / "skin/header/consoles/allgames.png")


def shot(start, view=None):
    setting = CONFIG / "console-view.json"
    setting.unlink(missing_ok=True)
    if view:
        setting.write_text(json.dumps({"games": view}))
    target = OUT / "shot.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(THEME),
                    "--fallback", str(ONION_THEME), "--config-dir", str(CONFIG), "--snapshot",
                    str(target), *start], cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB")


def has(image, color):
    return color in {color for _, color in image.getcolors(640 * 480)}


header = shot(["--system", "All games"])
assert header.getpixel((16, 14)) == HEADER and header.getpixel((47, 45)) == HEADER
carousel = shot(["--systems"], "carousel")
assert has(carousel, CAROUSEL) and not has(carousel, ICON)
assert has(shot(["--systems"]), ICON), "The grid did not show the config's icon"
(THEME / "consoles/allgames.png").unlink()
assert has(shot(["--systems"], "carousel"), ICON), "The carousel did not fall back to the icon"
shutil.rmtree(THEME / "skin/header/consoles")
assert not has(shot(["--system", "All games"]), HEADER)
print("A collection's pictures are named after its Emu folder")
