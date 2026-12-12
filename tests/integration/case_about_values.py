# SPDX-License-Identifier: GPL-3.0-only
"""About device: OS version first, then Open MainUI's own version, a row of
its own, then the device's details, Website last: 11 rows. Every value shows whole where it fits right of its
label, the OS version too (no longer cut at 20 bytes), and otherwise ends in
"..." instead of being cut off at the label."""
import json
from pathlib import Path
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="about-values-", dir=BUILD))
SD = OUT / "sd"
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/onionVersion").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(
    json.dumps({"menu": {"settings": True}, "settings": ["about"]}))


def about(version, actions="", website="www.example.com"):
    (SD / ".tmp_update/onionVersion/version.txt").write_text(version + "\n")
    (SD / ".tmp_update/onionVersion/website.txt").write_text(website + "\n")
    target = OUT / "shot.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(ONION_THEME),
                    "--input", "EE" + actions, "--snapshot", str(target)], cwd=ROOT, check=True,
                   timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB")


def changed_rows(a, b):
    """The 60 px rows, from the first at y 62, where a and b differ."""
    rows = set()
    for y in range(480):
        if any(a.getpixel((x, y)) != b.getpixel((x, y)) for x in range(0, 640, 2)):
            rows.add((y - 62) // 60 if 62 <= y < 422 else None)
    return rows



def same(a, b):
    return a.tobytes() == b.tobytes()


# 11 rows: ten Downs reach the last, Website, as Up from the first does.
assert same(about("1", "D" * 10), about("1", "U"))
assert same(about("1", "D" * 11), about("1", ""))
# OS version is the first row; Website the last, at the bottom with Up.
assert changed_rows(about("Onion 4.3.1"), about("Onion 4.4.0")) == {0}
assert changed_rows(about("1", "U", "a.example"), about("1", "U", "b.example")) == {5}
# Open MainUI's version is the second: the same whatever the OS's.
assert changed_rows(about("1", "D"), about("2", "D")) == {0}
# 28 bytes fit whole: not the 20 shown before.
whole = "4.4.0-beta (2026-12-03) xyz"
assert not same(about(whole), about(whole[:20]))
# Too long for its room: shortened, so a different end is not seen.
long = "4.4.0-beta-dev-a1b2c3d4e5f6 (2026-12-03, nightly build for testing)"
assert same(about(long + "1"), about(long + "2"))
assert not same(about(long), about(long[:20]))
print("About shows Open MainUI's version and whole values where they fit")
