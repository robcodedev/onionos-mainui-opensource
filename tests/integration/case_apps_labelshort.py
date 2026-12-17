# SPDX-License-Identifier: GPL-3.0-only
"""An app's "labelshort" in its config.json: the Apps grid shows it in place
of the label, and sorts by the names it shows. A missing, empty, blank or
non-string one leaves the label. The Apps list, launches, Favorites and
Info keep the label, and the list its order by label."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="apps-labelshort-", dir=BUILD))
SD = OUT / "sd"
CONFIG = SD / ".tmp_update/config"
HANDOFF = OUT / "handoff"
CONFIG.mkdir(parents=True)
(SD / "Roms").mkdir()
(CONFIG / "main-menu.json").write_text(json.dumps({"menu": {"apps": True}}))
VIEW = CONFIG / "console-view.json"
FAVORITES = SD / "Roms/favourite.json"
# Folder, label, labelshort (absent when None).
APPS = [("alpha", "Alpha with a long name", "Zed"), ("bravo", "Bravo", None),
        ("charlie", "Charlie", " \t\n"), ("delta", "Delta", 5), ("echo", "Echo", "Aa"),
        ("foxtrot", "Foxtrot", "")]


def write(apps):
    shutil.rmtree(SD / "App", ignore_errors=True)
    for folder, label, short in apps:
        (SD / "App" / folder).mkdir(parents=True)
        config = dict(label=label, launch="launch.sh", description=label + "'s description")
        if short is not None:
            config["labelshort"] = short
        (SD / "App" / folder / "config.json").write_text(json.dumps(config))


def shot(actions, handoff=False):
    target = OUT / "shot.bmp"
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(ONION_THEME),
               "--input", actions, "--snapshot", str(target)]
    if handoff:
        shutil.rmtree(HANDOFF, ignore_errors=True)
        HANDOFF.mkdir()
        command += ["--handoff-dir", str(HANDOFF)]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB").tobytes()


def launched(actions):
    shot(actions, handoff=True)
    command = (HANDOFF / "cmd_to_run.sh").read_text()
    return next(folder for folder, _, _ in APPS if f"/App/{folder}/launch.sh" in command)


write(APPS)
# The grid: by the names shown, Aa (echo), Bravo, Charlie, Delta, Foxtrot,
# Zed (alpha); a page of eight, so all on the first, R moving along.
VIEW.write_text(json.dumps({"apps": "grid"}))
grid_order = ["echo", "bravo", "charlie", "delta", "foxtrot", "alpha"]
for i, folder in enumerate(grid_order):
    keys = "E" + ("R" * i if i < 4 else "D" + "R" * (i - 4))
    assert launched(keys + "A") == folder, (i, folder)
# It looks as if the shown names were the labels.
grid = {keys: shot("E" + keys) for keys in ("", "R", "DR")}
write([(folder, {"alpha": "Zed", "echo": "Aa"}.get(folder, label), None)
       for folder, label, _ in APPS])
for keys, expected in grid.items():
    assert shot("E" + keys) == expected, keys
write(APPS)
# Favorites keep the label.
shot("E" + "DR" + "SDA")
assert [json.loads(line)["label"] for line in FAVORITES.read_text().splitlines()
        if line.strip()] == ["Alpha with a long name"]
FAVORITES.unlink()

# The list: by label, each shown by its label, as without labelshort.
VIEW.write_text(json.dumps({"apps": "list"}))
list_order = ["alpha", "bravo", "charlie", "delta", "echo", "foxtrot"]
for i, folder in enumerate(list_order):
    assert launched("E" + "D" * i + "A") == folder, (i, folder)
# SDDA: Info, titled with the label.
listed = {keys: shot("E" + keys) for keys in ("", "DDDD", "SDDA")}
write([(folder, label, None) for folder, label, _ in APPS])
for keys, expected in listed.items():
    assert shot("E" + keys) == expected, keys
print("labelshort: the Apps grid shows it and sorts by it; the list keeps the label")
