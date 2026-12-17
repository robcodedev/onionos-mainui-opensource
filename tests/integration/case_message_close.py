# SPDX-License-Identifier: GPL-3.0-only
"""A message, and Info, have one way out shown: with modern dialogs one box
with the A picture and stock's OK (ID 46), without B's; classic, "A: OK".
With .swapab it is B's picture, or "B: OK", as B then confirms. Both buttons
still close them. OK is in the language set, a long one too."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
from PIL import Image, ImageChops
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="message-close-", dir=BUILD))
SD = OUT / "sd"
CONFIG = SD / ".tmp_update/config"
CONFIG.mkdir(parents=True)
(SD / "Roms").mkdir()
(CONFIG / "main-menu.json").write_text(json.dumps({"menu": {"apps": True}}))
(SD / "App/Alpha").mkdir(parents=True)
(SD / "App/Alpha/config.json").write_text(json.dumps(dict(
    label="Alpha", launch="launch.sh", description="A description to show.")))
FLAG = CONFIG / ".swapab"
RED, BLUE = (250, 0, 0), (0, 0, 250)
# Themes whose A picture is red and B picture blue, classic and modern.
THEMES = {}
for style in ("classic", "modern"):
    theme = OUT / style
    (theme / "skin").mkdir(parents=True)
    config = json.loads((ONION_THEME / "config.json").read_text())
    if style == "modern":
        config["dialog"] = {"style": "modern"}
    (theme / "config.json").write_text(json.dumps(config))
    Image.new("RGBA", (54, 54), RED + (255,)).save(theme / "skin/icon-A-54.png")
    Image.new("RGBA", (54, 54), BLUE + (255,)).save(theme / "skin/icon-B-54.png")
    THEMES[style] = theme


def shot(actions, style, swapped):
    FLAG.unlink(missing_ok=True)
    if swapped:
        FLAG.write_text("")
    target = OUT / "shot.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                    str(THEMES[style]), "--fallback", str(ONION_THEME), "--input", actions,
                    "--snapshot", str(target)], cwd=ROOT, check=True, timeout=30,
                   capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB")


def has(image, color, area=(0, 60, 640, 420)):
    data = image.crop(area).tobytes()
    return any(tuple(data[i:i + 3]) == color for i in range(0, len(data), 3))


# The launch's message (no runtime here) and Info, opened with the button
# that confirms: A, or B with .swapab.
for swapped, ok, shown, hidden in ((False, "A", RED, BLUE), (True, "B", BLUE, RED)):
    for actions in ("E" + ok, "ES" + "DD" + ok):
        modern = shot(actions, "modern", swapped)
        assert has(modern, shown) and not has(modern, hidden), (swapped, actions)
        # Either button closes it.
        for close in ("A", "B"):
            closed = shot(actions + "-" + ok + close, "modern", swapped)
            assert not has(closed, shown) and not has(closed, hidden), (swapped, actions, close)
# Classic: the hint names the one button, A or B; nothing else differs.
for actions in (("EA", "EB"), ("ESDDA", "ESDDB")):
    plain, swapped = shot(actions[0], "classic", False), shot(actions[1], "classic", True)
    box = ImageChops.difference(plain, swapped).crop((0, 60, 640, 420)).getbbox()
    assert box and box[3] - box[1] < 40, (actions, box)
# OK in the language set (ID 46), short or long: the box and the hint
# change with it, and nothing else does; English is as before.
(SD / "miyoo/app/lang").mkdir(parents=True)
english = {style: shot("ES" + "DDA", style, False) for style in ("classic", "modern")}
for word in ("Klart", "Bekräfta och stäng fönstret"):
    (SD / "miyoo/app/lang/xx.lang").write_text(json.dumps({"lang": "Test", "46": word}))
    (SD / "system.json").write_text(json.dumps({"language": "xx.lang"}))
    for style in ("classic", "modern"):
        for actions in ("ES" + "DDA", "EA"):
            translated = shot(actions, style, False)
            (SD / "system.json").write_text(json.dumps({"language": "en.lang"}))
            plain = shot(actions, style, False)
            (SD / "system.json").write_text(json.dumps({"language": "xx.lang"}))
            box = ImageChops.difference(plain, translated).crop((0, 60, 640, 420)).getbbox()
            assert box, (word, style, actions)
            assert has(translated, RED) == has(plain, RED), (word, style, actions)
(SD / "system.json").write_text(json.dumps({"language": "en.lang"}))
assert {style: shot("ES" + "DDA", style, False) for style in english} == english
print("messages and Info show one button: A, or B with .swapab, with OK in the language set")
