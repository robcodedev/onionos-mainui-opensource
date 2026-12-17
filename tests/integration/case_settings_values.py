# SPDX-License-Identifier: GPL-3.0-only
"""Settings values and their arrows with the theme keys list.valuecolor and
list.arrows: unselected values in valuecolor, the selected one in the list's
color; arrows only on the selected row with "selected". The profile's
config.json can set either. Missing or invalid values keep 1.1.1's look."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="settings-values-", dir=BUILD))
SD = OUT / "sd"
(SD / ".tmp_update/config").mkdir(parents=True)
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps(
    {"menu": {"settings": True}, "settings": ["brightness", "sound", "display", "about"]}))
(SD / "system.json").write_text('{"brightness":7,"vol":10}')
PROFILE = SD / "Saves/CurrentProfile/theme"
THEME = OUT / "theme"
(THEME / "skin").mkdir(parents=True)
VALUE, LEFT, RIGHT = (255, 0, 0), (0, 0, 255), (0, 255, 0)
Image.new("RGB", (24, 24), LEFT).save(THEME / "skin/icon-left-arrow-24.png")
Image.new("RGB", (24, 24), RIGHT).save(THEME / "skin/icon-right-arrow-24.png")
BASE = json.loads((ONION_THEME / "config.json").read_text())


def screen(actions, theme_list=None, profile_list=None):
    config = json.loads(json.dumps(BASE))
    config.setdefault("list", {}).update(theme_list or {})
    (THEME / "config.json").write_text(json.dumps(config))
    if profile_list is None:
        if (PROFILE / "config.json").exists():
            (PROFILE / "config.json").unlink()
    else:
        PROFILE.mkdir(parents=True, exist_ok=True)
        (PROFILE / "config.json").write_text(json.dumps({"list": profile_list}))
    target = OUT / "shot.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(THEME),
                    "--fallback", str(ONION_THEME), "--input", actions, "--snapshot",
                    str(target)], cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB")


def row(image, top, x0=0, x1=640):
    """The colors present in a row, between x0 and x1."""
    return {image.getpixel((x, y)) for x in range(x0, x1) for y in range(top + 5, top + 55)}


# Settings rows start at y 60; Display's and About's at 62. The value lane is
# x 376..576 between the arrows, left of it x 352..376, right x 576..600.
def check(actions, top, valued, arrows_selected, about=False):
    """Row 0 is selected, row 1 is not."""
    for index in (0, 1):
        y = top + 60 * index
        colors = row(screen_cache, y, 376, 576) if not about else row(screen_cache, y, 320, 620)
        assert (VALUE in colors) == (valued and index == 1), (actions, index)
        if not about:
            shown = LEFT in row(screen_cache, y, 352, 376) and RIGHT in row(screen_cache, y, 576, 600)
            assert shown == (index == 0 or not arrows_selected), (actions, index)


for actions, top, about in (("E", 60, False), ("EDDE", 62, False), ("EDDDE", 62, True)):
    screen_cache = screen(actions)
    check(actions, top, False, False, about)
    screen_cache = screen(actions, {"valuecolor": "#FF0000"})
    check(actions, top, True, False, about)
    screen_cache = screen(actions, {"valuecolor": "#FF0000", "arrows": "selected"})
    check(actions, top, True, True, about)
    # Tweaks' overrides in the profile replace the theme's, field by field.
    screen_cache = screen(actions, {"valuecolor": "#FF0000"}, {"arrows": "selected"})
    check(actions, top, True, True, about)
    screen_cache = screen(actions, {"arrows": "selected"}, {"arrows": "all"})
    check(actions, top, False, False, about)
    # Invalid values are ignored.
    screen_cache = screen(actions, {"valuecolor": "red", "arrows": "none"})
    check(actions, top, False, False, about)
    screen_cache = screen(actions, {"valuecolor": "#FF00000", "arrows": True})
    check(actions, top, False, False, about)

# Settings' Wi-Fi row on a Mini+: its value between arrows like the others,
# and an address too wide for the lane over the arrows' room, without them.
RUNTIME = OUT / "runtime"
RUNTIME.mkdir()
for name, value in (("deviceModel", "354"), ("percBat", "63"), ("charging", "0"),
                    ("sleeping", "0"), ("lid", "1")):
    (RUNTIME / name).write_text(value)
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps(
    {"menu": {"settings": True}, "settings": ["wifi", "brightness"]}))


def wifi_row(status, wifi, actions="ED"):
    (RUNTIME / "wifi-status.txt").write_text(status)
    (SD / "system.json").write_text(json.dumps({"wifi": wifi}))
    (RUNTIME / "console-position.json").unlink(missing_ok=True)
    config = json.loads(json.dumps(BASE))
    config["list"]["valuecolor"] = "#FF0000"
    (THEME / "config.json").write_text(json.dumps(config))
    target = OUT / "wifi.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(THEME),
                    "--fallback", str(ONION_THEME), "--device-dir", str(RUNTIME), "--input", actions,
                    "--snapshot", str(target)], cwd=ROOT, check=True, timeout=30,
                   capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB")


connected = "wpa_state=COMPLETED\nssid=Home\nip_address=%s\n"
for status, wifi, arrows in ((connected % "10.0.0.2", 1, True), ("wpa_state=DISCONNECTED\n", 0, True),
                             (connected % "255.255.255.255", 1, False)):
    image = wifi_row(status, wifi)
    # Wi-Fi is row 0, unselected (Brightness is): its value in valuecolor.
    value = [x for x in range(640) for y in range(65, 115) if image.getpixel((x, y)) == VALUE]
    assert value, status
    shown = LEFT in row(image, 60, 352, 376) and RIGHT in row(image, 60, 576, 600)
    assert shown == arrows, status
    if not arrows:
        assert min(value) < 376 or max(value) >= 576, (min(value), max(value))
# The Wi-Fi page centres its row's text on the row as Settings does: the
# label sits as far from its selection bar's middle on both.


def text_offset(image, top, x0, x1):
    rows = [y for y in range(top, top + 60) for x in range(x0, x1)
            if sum(image.getpixel((x, y))) > 700]
    return (min(rows) + max(rows)) / 2 - (top + 30)


settings = text_offset(wifi_row("wpa_state=DISCONNECTED\n", 0, "E"), 60, 80, 200)
page = text_offset(wifi_row("wpa_state=DISCONNECTED\n", 0, "EE"), 62, 20, 200)
assert abs(settings - page) <= 1, (settings, page)
# A held confirm that opens the language list never picks a language: its
# repeats are used up until release (+E repeats); a new press picks the
# first, here the one selected, as none is set that exists.
(SD / ".tmp_update/config/main-menu.json").write_text(json.dumps(
    {"menu": {"settings": True}, "settings": ["language", "display"]}))
(SD / "miyoo/app/lang").mkdir(parents=True, exist_ok=True)
(SD / "miyoo/app/lang/aa.lang").write_text(json.dumps({"lang": "Aa"}))
for actions, language in (("EE+E+E", "none.lang"), ("EE-EE", "aa.lang")):
    (SD / "system.json").write_text('{"brightness":7,"vol":10,"language":"none.lang"}')
    screen(actions)
    assert json.loads((SD / "system.json").read_text())["language"] == language, actions
# Nor does it close the message that there is none: here no language
# file, on the card or in a fallback theme without its lang folder.
NOLANG = OUT / "no-lang"
NOLANG.mkdir()
for item in ONION_THEME.iterdir():
    if item.name != "lang":
        (NOLANG / item.name).symlink_to(item)
shutil.rmtree(SD / "miyoo/app/lang")


def without_languages(actions):
    target = OUT / "shot.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(THEME),
                    "--fallback", str(NOLANG), "--input", actions, "--snapshot", str(target)],
                   cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB").tobytes()


message = without_languages("EE")
assert message != without_languages("E"), "the message shows"
assert without_languages("EE+E+E") == message
assert without_languages("EE-EE") != message
print("Settings values follow list.valuecolor and list.arrows; a held confirm picks no language")
