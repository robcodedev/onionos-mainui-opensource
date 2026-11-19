# SPDX-License-Identifier: GPL-3.0-only
"""Turning Wi-Fi on when system.json cannot be saved says so: the message is
drawn while the switch stays off, not only while Wi-Fi is on."""
import json
from pathlib import Path
import subprocess
import tempfile
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402
from PIL import Image  # noqa: E402

require_onion_theme()
ROOT_TEST = Path(tempfile.mkdtemp(prefix="wifi-save-error-", dir=BUILD))
RUNTIME = ROOT_TEST / "runtime"
RUNTIME.mkdir()
(RUNTIME / "wifi-status.txt").write_text("wpa_state=DISCONNECTED\n")
SD = ROOT_TEST / "sd"
(SD / "Emu").mkdir(parents=True)
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(
    json.dumps({"menu": {"settings": True}, "settings": ["wifi", "about"]}))
# A folder in its place: read as no file (Wi-Fi off), and no save can replace it.
(SD / "system.json").mkdir()


def capture(name, keys):
    output = ROOT_TEST / (name + ".bmp")
    result = subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                             str(ONION_THEME), "--device-dir", str(RUNTIME), "--input", keys,
                             "--snapshot", str(output)], capture_output=True, text=True,
                            timeout=30)
    assert result.returncode == 0, result.stderr
    return Image.open(output).convert("RGB").crop((20, 352, 620, 416))


before = capture("off", "EE")
after = capture("not-saved", "EE-EE")
assert before.tobytes() != after.tobytes(), "the save error is not drawn"
assert (SD / "system.json").is_dir()
