# SPDX-License-Identifier: GPL-3.0-only
"""Back writes romwinidx.json only when the list's saved position changes:
reopening a console and leaving it at once rewrites nothing. A changed
position, a list not in the file yet and a field written twice are written
as before."""
import json
from pathlib import Path
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="position-write-", dir=BUILD))
SD = OUT / "sd"
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps({"menu": dict(games=True)}))
(SD / "Emu/C").mkdir(parents=True)
(SD / "Emu/C/config.json").write_text(json.dumps(dict(
    label="Console", rompath="../../Roms/C", launch="launch.sh", extlist="nes")))
(SD / "Roms/C").mkdir(parents=True)
for i in range(10):
    (SD / f"Roms/C/G{i:02}.nes").write_bytes(b"rom")
POSITIONS = SD / "appconfigs/romwinidx.json"


def run(actions):
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                    str(ONION_THEME), "--input", actions, "--snapshot", str(OUT / "shot.bmp")],
                   cwd=ROOT, check=True, timeout=30, capture_output=True)


def saved():
    return [{k: v for k, v in row.items() if k in ("pos", "start", "end")}
            for row in json.loads(POSITIONS.read_text())["list"]]


# A list not in the file yet: written.
run("EEDDB")
assert saved() == [dict(pos=2, start=0, end=5)], saved()
# Reopened where it was and left at once: the file is not replaced (an
# atomic write would give it another inode).
before = (POSITIONS.stat().st_ino, POSITIONS.stat().st_mtime_ns, POSITIONS.read_bytes())
run("EEB")
assert (POSITIONS.stat().st_ino, POSITIONS.stat().st_mtime_ns, POSITIONS.read_bytes()) == before
# Moved: written.
run("EEDB")
assert saved() == [dict(pos=3, start=0, end=5)], saved()
# A field written twice is repaired, though its first value is the same.
text = POSITIONS.read_text()
POSITIONS.write_text(text.replace('"pos":3', '"pos":3,"pos":7'))
assert POSITIONS.read_text().count('"pos"') == 2
run("EEB")
assert POSITIONS.read_text().count('"pos"') == 1 and saved() == [dict(pos=3, start=0, end=5)]
print("Back writes the ROM-list position only when it changes")
