# SPDX-License-Identifier: GPL-3.0-only
"""The theme's gamelist keys are read in lowercase, as list's are:
iconleftmargin and searchcolor. The camelCase spellings earlier versions
read, iconLeftMargin and searchColor, still work; with both spellings the
lowercase one is used."""
import json
from pathlib import Path
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="gamelist-keys-", dir=BUILD))
SD = OUT / "sd"
for directory in ("Emu/FC", "Roms/FC", ".tmp_update/config"):
    (SD / directory).mkdir(parents=True)
(SD / "Emu/FC/config.json").write_text(json.dumps(dict(
    label="NES", rompath="../../Roms/FC", launch="launch.sh", extlist="nes")))
for name in ("Alpha", "Beta", "Gamma"):
    (SD / "Roms/FC" / (name + ".nes")).write_bytes(b"rom")
THEME = OUT / "theme"
THEME.mkdir()
BASE = json.loads((ONION_THEME / "config.json").read_text())
GREEN, RED = (0, 255, 0), (255, 0, 0)


def shot(gamelist, keys="", text=None):
    config = json.loads(json.dumps(BASE))
    if gamelist is not None:
        config["gamelist"] = gamelist
    (THEME / "config.json").write_text(json.dumps(config))
    target = OUT / "shot.bmp"
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(THEME),
               "--fallback", str(ONION_THEME), "--system", "NES", "--snapshot", str(target)]
    if keys:
        command += ["--input", keys]
    if text is not None:
        command += ["--text", text]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB")


def count(image, fill):
    data = image.tobytes()
    return sum(1 for i in range(0, len(data), 3) if tuple(data[i:i + 3]) == fill)


# The icon margin: either spelling moves the rows; with both, the lowercase.
plain = shot(None).tobytes()
lower = shot({"iconleftmargin": 60}).tobytes()
assert lower != plain
assert shot({"iconLeftMargin": 60}).tobytes() == lower
assert shot({"iconleftmargin": 60, "iconLeftMargin": 0}).tobytes() == lower
zero = shot({"iconleftmargin": 0}).tobytes()
assert zero not in (plain, lower)
assert shot({"iconleftmargin": 0, "iconLeftMargin": 60}).tobytes() == zero

# The search colour, on the part of a title that matches "a": Select,
# Search, "a" typed, Start; Beta and Gamma, not selected, show it.
SEARCH = "SDDDET"
assert count(shot(None, SEARCH, "a"), GREEN) == 0
assert count(shot({"searchcolor": "#00FF00"}, SEARCH, "a"), GREEN) > 0
assert count(shot({"searchColor": "#00FF00"}, SEARCH, "a"), GREEN) > 0
both = shot({"searchcolor": "#00FF00", "searchColor": "#FF0000"}, SEARCH, "a")
assert count(both, GREEN) > 0 and count(both, RED) == 0
print("gamelist keys are read in lowercase, and in their older camelCase")
