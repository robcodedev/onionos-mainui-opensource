# SPDX-License-Identifier: GPL-3.0-only
"""A refused Delete concerns that game alone: after its message, A launches
another game of the same list. A ROM removed from the card while the console's
cache still lists it cannot be deleted; dismissing that leaves the list as it
was, so A on a game that is there starts it."""
import json
from pathlib import Path
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme, unlink_if_exists  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="delete-refused-", dir=BUILD))
SD = OUT / "sd"
HANDOFF = OUT / "handoff"
HANDOFF.mkdir()
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps({"menu": dict(games=True)}))
(SD / "Emu/C").mkdir(parents=True)
(SD / "Emu/C/config.json").write_text(json.dumps(dict(
    label="Console", rompath="../../Roms/C", launch="launch.sh", extlist="nes")))
(SD / "Emu/C/launch.sh").write_text("#!/bin/sh\n")
(SD / "Roms/C").mkdir(parents=True)
for i in range(3):
    (SD / f"Roms/C/G{i:02}.nes").write_bytes(b"rom")
COMMAND = HANDOFF / "cmd_to_run.sh"


def run(actions):
    for name in ("cmd_to_run.sh", "mainui-return.json", "state.json", "console-position.json"):
        unlink_if_exists(HANDOFF / name)
    result = subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                             str(ONION_THEME), "--input", actions, "--snapshot",
                             str(OUT / "shot.bmp"), "--handoff-dir", str(HANDOFF)],
                            cwd=ROOT, check=True, timeout=30, capture_output=True)
    unlink_if_exists(SD / "appconfigs/romwinidx.json")
    return COMMAND.read_text() if COMMAND.exists() else None, result.stderr.decode()


# Games, the console: its cache is written, listing G00..G02.
run("EE")
assert (SD / "Roms/C/C_cache6.db").exists()
# G00 goes from the card; the cache still lists it.
(SD / "Roms/C/G00.nes").unlink()
# On G00: Select, Delete (third), A to confirm: refused. A dismisses the
# message; Down to G01 and A starts it. "-A" lets go of A between presses.
command, log = run("EESDDA-AA-AA-ADA")
assert command and "G01.nes" in command, (command, log)
# Nothing was deleted: G01 and G02 are there, and the cache still lists G00.
assert (SD / "Roms/C/G01.nes").exists() and (SD / "Roms/C/G02.nes").exists()
print("a refused Delete leaves A starting the list's other games")
