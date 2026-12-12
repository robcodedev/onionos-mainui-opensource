# SPDX-License-Identifier: GPL-3.0-only
"""Under the SELECT menu, a confirmation or a message, the background that
shows through a see-through footer bar is darkened as the rows above are,
while the bar itself stays as it is. Without a popup it is not."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="footer-dim-", dir=BUILD))
SD = OUT / "sd"
(SD / ".tmp_update/config").mkdir(parents=True)
# Themes is listed only with its launcher; without a handoff folder, A on
# it shows the "Launch unavailable" message.
(SD / "App/ThemeSwitcher").mkdir(parents=True)
(SD / "App/ThemeSwitcher/launch.sh").write_text("#!/bin/sh\n")
THEME = OUT / "theme"
(THEME / "skin").mkdir(parents=True)
shutil.copy(ONION_THEME / "config.json", THEME / "config.json")
LIGHT, BAR = (250, 250, 250), (40, 40, 40)
Image.new("RGB", (640, 480), LIGHT).save(THEME / "skin/background.png")
# A bar apart from the edges: its first and last 10 px are see-through.
bar = Image.new("RGBA", (640, 60), BAR + (255,))
for x in list(range(10)) + list(range(630, 640)):
    for y in range(60):
        bar.putpixel((x, y), (0, 0, 0, 0))
bar.save(THEME / "skin/tips-bar-bg.png")


def corner(actions, settings):
    (SD / ".tmp_update/config/main-menu.json").write_text(
        json.dumps({"menu": {"settings": True}, "settings": settings}))
    target = OUT / "shot.bmp"
    run = subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(THEME),
                          "--fallback", str(ONION_THEME), "--input", actions, "--snapshot",
                          str(target)], cwd=ROOT, check=True, timeout=30, capture_output=True,
                         text=True)
    with Image.open(target) as image:
        shot = image.convert("RGB")
        return shot.getpixel((2, 450)), shot.getpixel((320, 470)), run.stderr


plain, bar_plain, _ = corner("", ["shutdown"])
assert plain == LIGHT and bar_plain == BAR, (plain, bar_plain)
for actions, settings, what in (("S", ["shutdown"], "SELECT menu"),
                                ("EE", ["shutdown"], "confirmation"),
                                ("EE", ["themes"], "message")):
    under, bar_under, log = corner(actions, settings)
    assert max(under) < 100, (what, under)
    assert bar_under == BAR, (what, bar_under)
    assert ("[message] Launch unavailable" in log) == (what == "message"), (what, log[-300:])
print("Footer background darkened under the SELECT menu, confirmations and messages")
