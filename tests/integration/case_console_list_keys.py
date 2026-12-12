# SPDX-License-Identifier: GPL-3.0-only
"""The consoles listed ("games": "list" in console-view.json) take a game
list's shoulder buttons: L and R jump to the previous and next first letter
by the names in the order shown, sorted or not, and L2 with Up and R2 with
Down go to the first and last console. Left and Right, R2 and L2 still move
a page."""
import json
import os
from pathlib import Path
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="console-list-keys-", dir=BUILD))
SD = OUT / "sd"
CONFIG = OUT / "config"
CONFIG.mkdir()
(CONFIG / "console-view.json").write_text('{"games": "list"}')
# Shown in this order by "order", not by name: Alto after Bravo, so the
# A's are two runs.
NAMES = ["Amber", "Apex", "Bravo", "Alto", "Bolt"] + [f"Zulu {i:02d}" for i in range(9)]
for i, name in enumerate(NAMES):
    folder = f"{i:02d}X"
    (SD / "Emu" / folder).mkdir(parents=True)
    (SD / "Roms" / folder).mkdir(parents=True)
    (SD / "Emu" / folder / "config.json").write_text(json.dumps(dict(
        label=name, rompath=f"../../Roms/{folder}", extlist="nes", order=i)))


def capture(actions="", start="--systems"):
    target = OUT / "shot.bmp"
    command = [os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev")), "--sd-root",
               str(SD), "--theme", str(ONION_THEME), "--config-dir", str(CONFIG), "--snapshot",
               str(target)] + ([start] if start else [])
    if actions:
        command += ["--input", actions]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True)
    (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    return target.read_bytes()


first = capture()
# R from Amber skips Apex to Bravo, then to Alto, its own run of A's.
assert capture("2") == capture("DD")
assert capture("22") == capture("DDD")
# L from Bravo goes back to the start of the run before it, Amber.
assert capture("DD1") == first
# L from Amber wraps round to the start of the last run, the first Zulu.
assert capture("1") == capture("DDDDD")
# L2 with Up held: the first console, from past the first page.
assert capture("D" * 9 + "U3") == first
# R2 with Down held: the last, as Up wrapping round from the first.
assert capture("D4") == capture("U")
# From Home, Games opened, B at once after a jump and A again: the console
# jumped to, as after moving there with Down; the jump is applied before the
# frame saves the view.
assert capture("RE2BE", start=None) == capture("REDDBE", start=None) != capture(
    "REBE", start=None)
# R2 alone still moves a page, not to the end.
assert capture("4") != capture("U")
print("the console list's L and R jump by first letter, unsorted too, and L2 with Up and "
      "R2 with Down go to the ends")
