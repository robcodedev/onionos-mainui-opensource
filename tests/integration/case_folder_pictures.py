# SPDX-License-Identifier: GPL-3.0-only
"""A folder of an external database shows its own <imgpath>/small/<name>.png in
place of the theme's folder icon, its name where it was; a missing or broken
picture leaves the folder icon. One larger than the slot or the row is scaled
down, a small one is not enlarged. An ordinary console's folders keep the
theme's icon, whatever is in its image folder."""
import json
from pathlib import Path
import shutil
import sqlite3
import subprocess
import tempfile
from PIL import Image, ImageChops
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="folder-pictures-", dir=BUILD))
SD, THEME = OUT / "sd", OUT / "theme"
shutil.copytree(ONION_THEME, THEME)
Image.new("RGBA", (60, 60), (0, 0, 200, 255)).save(THEME / "skin/icon-folder.png")
(SD / ".tmp_update/config").mkdir(parents=True)
NAMES = ["action", "broken", "large", "none", "tiny"]


def console(folder, **config):
    (SD / "Emu" / folder).mkdir(parents=True)
    (SD / "Emu" / folder / "config.json").write_text(json.dumps(dict(
        label=folder, launch="launch.sh", **config)))


console("Lists", rompath="../../App/Lists/data", imgpath="../../App/Lists/pictures",
        externalcache=1)
console("GBA", rompath="../../Roms/GBA", imgpath="../../Roms/GBA/Imgs", extlist="gba")
DATA = SD / "App/Lists/data"
DATA.mkdir(parents=True)
with sqlite3.connect(DATA / "data_cache6.db") as db:
    db.execute("CREATE TABLE data_roms (id INTEGER PRIMARY KEY AUTOINCREMENT,disp TEXT NOT NULL,"
               "path TEXT NOT NULL,imgpath TEXT NOT NULL,type INTEGER DEFAULT 0,ppath TEXT NOT "
               "NULL,pinyin TEXT NOT NULL,cpinyin TEXT NOT NULL)")
    for name in NAMES:
        db.execute("INSERT INTO data_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) VALUES "
                   "(?,?,'',1,'.','','')", (name.title(), name))
        db.execute("INSERT INTO data_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) VALUES "
                   "('Game','/mnt/SDCARD/Emu/GBA/launch.sh:Game.gba','',0,?,'','')", (name,))
db.close()
for name in NAMES:
    (SD / "Roms/GBA" / name).mkdir(parents=True)
    (SD / "Roms/GBA" / name / "Game.gba").write_bytes(b"rom")


def capture(system, name):
    path = OUT / f"{name}.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(THEME),
                    "--system", system, "--snapshot", str(path)], cwd=ROOT, check=True, timeout=30)
    return Image.open(path).convert("RGB")


def changed(before, after):
    return ImageChops.difference(before, after).getbbox()


def pictures(folder):
    folder.mkdir(parents=True)
    Image.new("RGBA", (56, 54), (200, 0, 0, 255)).save(folder / "action.png")
    (folder / "broken.png").write_bytes(b"not a picture")
    Image.new("RGBA", (240, 240), (0, 200, 0, 255)).save(folder / "large.png")
    Image.new("RGBA", (10, 10), (200, 200, 0, 255)).save(folder / "tiny.png")


plain, console_plain = capture("Lists", "plain"), capture("GBA", "console-plain")
# The theme's icon, found in the first row; its slot is the same in each.
left = next(x for x in range(640) if plain.getpixel((x, 90)) == (0, 0, 200))
assert plain.getpixel((left + 59, 90)) == (0, 0, 200)
pictures(SD / "App/Lists/pictures/small")
pictures(SD / "Roms/GBA/Imgs/small")
shot = capture("Lists", "pictures")


def row(image, i):
    return image.crop((0, 60 + 60 * i, 640, 120 + 60 * i))


# Pixels outside the slot are as they were: names, selection and no cover.
left_out = plain.copy()
left_out.paste(shot.crop((left, 60, left + 60, 420)), (left, 60))
assert changed(left_out, shot) is None, changed(left_out, shot)
middle = left + 30
assert shot.getpixel((middle, 90)) == (200, 0, 0)
assert shot.getpixel((left, 90)) != (0, 0, 200), "the folder icon under the picture"
assert changed(row(plain, 1), row(shot, 1)) is None, "a broken picture"
assert changed(row(plain, 3), row(shot, 3)) is None, "no picture"
for x, y in ((left + 1, 181), (left + 58, 238), (middle, 210)):
    assert shot.getpixel((x, y)) == (0, 200, 0), ("scaled down to the slot", x, y)
assert row(shot, 4).crop((left, 0, left + 60, 60)).getcolors(3600)
yellow = [(x, y) for x in range(left, left + 60) for y in range(300, 360)
          if shot.getpixel((x, y)) == (200, 200, 0)]
assert len(yellow) == 100 and min(yellow) == (left + 25, 325), "not enlarged, centred"
assert changed(console_plain, capture("GBA", "console")) is None, "an ordinary console"
# Eight rows of 45: the large and the usual picture fit the row.
(SD / ".tmp_update/config/.romListRows").write_text("8")
low = capture("Lists", "rows-8")
green = [y for y in range(60, 420) if low.getpixel((middle, y)) == (0, 200, 0)]
assert green == list(range(150, 195)), ("a row's height", green[:1], green[-1:])
print("Folder pictures of an external database passed:", OUT)
