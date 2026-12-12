# SPDX-License-Identifier: GPL-3.0-only
"""The selected app's description, too long for its row, scrolls as a long
ROM-list title does, with .romListTitleScroll's delay, speed and bounce.
Other rows, titles and short descriptions stay still, as does everything
with scrolling off. Live, each frame redraws only the selected row, and
that equals a full frame (MAINUI_VERIFY_PARTIAL aborts otherwise)."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="apps-description-", dir=BUILD))
SD = OUT / "sd"
CONFIG = SD / ".tmp_update/config"
CONFIG.mkdir(parents=True)
(CONFIG / "main-menu.json").write_text(json.dumps({"menu": {"apps": True}}))
LONG = "A description much too long to fit in the row of the Apps list, by far"
# Sorted by name (.appsort; without it, Apps keep the folder's order, which
# differs between file systems): Alpha first, Beta, with a short one, second.
(CONFIG / ".appsort").touch()
for name, description in (("Alpha", LONG), ("Beta", "Short"), ("Gamma", LONG)):
    (SD / "App" / name).mkdir(parents=True)
    (SD / "App" / name / "config.json").write_text(json.dumps(
        dict(label=name, launch="launch.sh", description=description)))
SCROLL = CONFIG / ".romListTitleScroll"


def shot(actions, elapsed):
    target = OUT / "shot.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(ONION_THEME),
                    "--input", actions, "--elapsed", str(elapsed), "--snapshot", str(target)],
                   cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB")


def region(image, top, bottom):
    return image.crop((0, top, 640, bottom)).tobytes()


# Rows are 90 px from y 62; a description sits 45 px into its row.
for setting in ("100,200", "100,200,bounce"):
    SCROLL.write_text(setting)
    still, moved = shot("E", 50), shot("E", 1500)
    # The selected row's description moved; its title and the rest did not.
    assert region(still, 62 + 45, 152) != region(moved, 62 + 45, 152), setting
    assert region(still, 0, 62 + 40) == region(moved, 0, 62 + 40), setting
    assert region(still, 152, 480) == region(moved, 152, 480), setting
    # A short description stays still when selected.
    assert region(shot("ED", 50), 0, 480) == region(shot("ED", 1500), 0, 480), setting
# Off without the file, or with a speed of 0.
for setting in (None, "100,0"):
    SCROLL.unlink(missing_ok=True)
    if setting:
        SCROLL.write_text(setting)
    assert shot("E", 50).tobytes() == shot("E", 1500).tobytes(), setting

# Live, reopened on Apps as the screen last shown: frames redraw only the
# selected row, and each equals a full frame.
SCROLL.write_text("100,200")
HANDOFF = OUT / "handoff"
HANDOFF.mkdir()
subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(ONION_THEME),
                "--handoff-dir", str(HANDOFF), "--input", "E", "--snapshot",
                str(OUT / "open.bmp")], cwd=ROOT, check=True, timeout=30, capture_output=True)
assert json.loads((HANDOFF / "console-position.json").read_text())["active"] == "apps"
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
    assert "an Apps description frame matches" in errors, errors
print("The selected app's long description scrolls, and only its row is redrawn")

# The selected app's description is in the list color, which its name uses
# on the highlight, still or scrolling; other rows keep grid.color.
LIST, GRID, GRID_SELECTED = (0, 255, 0), (255, 0, 0), (0, 0, 255)
THEME = OUT / "theme"
THEME.mkdir()
config = json.loads((ONION_THEME / "config.json").read_text())
config.setdefault("list", {})["color"] = "#00FF00"
config.setdefault("grid", {}).update(color="#FF0000", selectedcolor="#0000FF")
(THEME / "config.json").write_text(json.dumps(config))


def colors(image, top):
    """The description's colors in the row starting at top."""
    return {image.getpixel((x, y)) for x in range(640) for y in range(top + 45, top + 80)}


for setting in (None, "100,200"):
    SCROLL.unlink(missing_ok=True)
    if setting:
        SCROLL.write_text(setting)
    target = OUT / "colors.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(THEME),
                    "--fallback", str(ONION_THEME), "--input", "E", "--elapsed", "1500",
                    "--snapshot", str(target)], cwd=ROOT, check=True, timeout=30,
                   capture_output=True)
    with Image.open(target) as image:
        image = image.convert("RGB")
    selected, other = colors(image, 62), colors(image, 152)
    assert LIST in selected and GRID not in selected and GRID_SELECTED not in selected, setting
    assert GRID in other and LIST not in other, setting
print("The selected app's description is in the list color")
