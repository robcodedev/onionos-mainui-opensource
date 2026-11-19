# SPDX-License-Identifier: GPL-3.0-only
"""Drawing a ROM list reads no cache window: each shown row's folder icon is
worked out with its label. A page across two of the cache's 64-row windows
is no longer read again, both windows, for every frame drawn."""
import json
from pathlib import Path
import re
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme, unlink_if_exists  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="cache-windows-", dir=BUILD))
SD = OUT / "sd"
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps({"menu": dict(games=True)}))
(SD / "Emu/C").mkdir(parents=True)
(SD / "Emu/C/config.json").write_text(json.dumps(dict(
    label="Console", rompath="../../Roms/C", launch="launch.sh", extlist="nes")))
(SD / "Roms/C").mkdir(parents=True)
for i in range(70):
    (SD / f"Roms/C/G{i:02}.nes").write_bytes(b"rom")


def windows(actions):
    result = subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                             str(ONION_THEME), "--input", actions, "--snapshot",
                             str(OUT / "shot.bmp")],
                            cwd=ROOT, check=True, timeout=30, capture_output=True)
    unlink_if_exists(SD / "appconfigs/romwinidx.json")
    log = result.stdout.decode() + result.stderr.decode()
    return int(re.search(r"cache-windows (\d+)", log).group(1))


# The console's list, written to its cache; then the last game (U from the
# top), up to G63 so the six rows show G63..G68 across the windows' edge,
# and up and down there eight times. 28 window reads before; now one or two
# a move, for its labels and its cover.
assert windows("EE") == 1
crossing = windows("EE" + "U" * 7 + "UD" * 4)
assert crossing <= 14, crossing
print("drawing a list across two cache windows reads neither again")
