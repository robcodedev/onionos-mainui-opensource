# SPDX-License-Identifier: GPL-3.0-only
"""The theme's optional "dialog" section. Without it, with "style":
"classic" or any other style, every dialog is drawn exactly as before. With
"style": "modern", confirmations, messages and the Loading panel are drawn
as RedOnion's dialogs (tests/test_modern_dialog.c), over the whole screen
darkened once at overlayopacity; A and B do what they did. Colors and
opacity fall back field by field, and a profile's overrides apply."""
import json
from pathlib import Path
import shutil
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="modern-dialog-", dir=BUILD))
SD = OUT / "sd"
(SD / ".tmp_update/config").mkdir(parents=True)
# Themes is listed only with its launcher; without a handoff folder, A on
# it shows the "Launch unavailable" message.
(SD / "App/ThemeSwitcher").mkdir(parents=True)
(SD / "App/ThemeSwitcher/launch.sh").write_text("#!/bin/sh\n")
LIGHT = (250, 250, 250)
BASE = json.loads((ONION_THEME / "config.json").read_text())
DEFAULTS = "#2E2E31 #F4F4F5 #C8C8CE #F4F4F5 #2E2E31 #FFFFFF 66"


def theme(name, dialog=None, light=False):
    folder = OUT / name
    (folder / "skin").mkdir(parents=True, exist_ok=True)
    config = dict(BASE)
    if dialog is not None:
        config["dialog"] = dialog
    (folder / "config.json").write_text(json.dumps(config))
    if light:
        Image.new("RGB", (640, 480), LIGHT).save(folder / "skin/background.png")
    return folder


def parse(folder, sd=None):
    command = [str(BUILD / "fixture-modern_dialog"), "parse", str(folder), str(ONION_THEME)]
    return subprocess.run(command + ([str(sd)] if sd else []), cwd=ROOT, check=True, timeout=30,
                          capture_output=True, text=True).stdout.strip()


# Reading the section.
assert parse(theme("none")) == "classic " + DEFAULTS
assert parse(theme("classic", {"style": "classic"})) == "classic " + DEFAULTS
assert parse(theme("modern", {"style": "modern"})) == "modern " + DEFAULTS
for style in ("Modern", "", 1, None):
    assert parse(theme("bad", {"style": style})).startswith("classic "), style
assert parse(theme("bad", "modern")).startswith("classic ")
colors = {"background": "#101112", "titlecolor": "#202122", "textcolor": "#303132",
          "buttoncolor": "#404142", "buttonbackground": "#505152", "bordercolor": "#606162"}
assert parse(theme("all", dict(colors, style="modern", overlayopacity=33))) == \
    "modern #101112 #202122 #303132 #404142 #505152 #606162 33"
# Without buttonbackground, the dialog's own background, as customized.
assert parse(theme("bg", {"style": "modern", "background": "#0A0B0C"})) == \
    "modern #0A0B0C #F4F4F5 #C8C8CE #F4F4F5 #0A0B0C #FFFFFF 66"
assert parse(theme("badcolors", {"style": "modern", "background": "#12345", "titlecolor": 5,
                                 "bordercolor": "white"})) == "modern " + DEFAULTS
for opacity, read in ((0, 0), (66, 66), (100, 100), (101, 66), (-1, 66), (33.5, 66),
                      ("50", 66), (None, 66), (True, 66)):
    shown = parse(theme("opacity", {"style": "modern", "overlayopacity": opacity}))
    assert shown.endswith(f" {read}"), (opacity, shown)
# A profile's overrides replace fields of the theme's section.
profile = OUT / "profile-sd"
(profile / "Saves/CurrentProfile/theme").mkdir(parents=True)
(profile / "Saves/CurrentProfile/theme/config.json").write_text(json.dumps(
    {"dialog": {"style": "modern", "background": "#102030"}}))
assert parse(theme("profiled", {"overlayopacity": 10, "textcolor": "#010203"}), profile) == \
    "modern #102030 #F4F4F5 #010203 #F4F4F5 #102030 #FFFFFF 10"

# Drawing, and nothing made for classic.
drawn = OUT / "drawn"
drawn.mkdir()
subprocess.run([str(BUILD / "fixture-modern_dialog"), "draw", str(theme("modern", {"style": "modern"})),
                str(theme("none")), str(ONION_THEME), str(drawn)], cwd=ROOT, check=True,
               timeout=60)
# A title fitted at 38 of 40, then a body trying every smaller size: the
# title's font stays open until drawn (make check-asan checks the memory).
big = theme("title-40", {"style": "modern"})
config = json.loads((big / "config.json").read_text())
config["title"] = dict(config.get("title", {}), size=40)
(big / "config.json").write_text(json.dumps(config))
subprocess.run([str(BUILD / "fixture-modern_dialog"), "pinned", str(big), str(ONION_THEME),
                str(drawn)], cwd=ROOT, check=True, timeout=60)


def shot(folder, actions, settings):
    (SD / ".tmp_update/config/main-menu.json").write_text(
        json.dumps({"menu": {"settings": True}, "settings": settings}))
    target = OUT / "shot.bmp"
    run = subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                          str(folder), "--fallback", str(ONION_THEME), "--input", actions,
                          "--snapshot", str(target)], cwd=ROOT, check=True, timeout=30,
                         capture_output=True, text=True)
    with Image.open(target) as image:
        return image.convert("RGB"), run.stderr


CASES = (("", ["shutdown"]), ("S", ["shutdown"]), ("EE", ["shutdown"]), ("EE", ["themes"]),
         ("EEB", ["shutdown"]), ("EEA", ["themes"]))
# Classic, unchanged, whatever the section says when it is not "modern".
plain = theme("plain", light=True)
for dialog in ({"style": "classic", "background": "#FF0000", "overlayopacity": 0},
               {"style": "Modern"}, {"background": "#00FF00"}):
    other = theme("other", dialog, light=True)
    for actions, settings in CASES:
        assert shot(other, actions, settings)[0].tobytes() == \
            shot(plain, actions, settings)[0].tobytes(), (dialog, actions)

modern = theme("modern-light", {"style": "modern"}, light=True)
# Nothing open: the same as classic.
assert shot(modern, "", ["shutdown"])[0].tobytes() == shot(plain, "", ["shutdown"])[0].tobytes()
# The SELECT menu keeps its classic look and darkening.
assert shot(modern, "S", ["shutdown"])[0].tobytes() == shot(plain, "S", ["shutdown"])[0].tobytes()
# A confirmation or message darkens the whole screen once, header and footer
# too, by 66%; classic darkens above the footer only.
for actions, settings in (("EE", ["shutdown"]), ("EE", ["themes"])):
    image, log = shot(modern, actions, settings)
    under = shot(modern, "E", settings)[0]
    for point in ((2, 2), (2, 200), (2, 450), (637, 477)):
        for got, was in zip(image.getpixel(point), under.getpixel(point)):
            assert abs(got - was * 87 / 255) <= 2, (actions, point, got, was)
    # The panel, in RedOnion's background, across the middle row.
    row = [image.getpixel((x, 240)) for x in range(640)]
    assert row.count((0x2E, 0x2E, 0x31)) > 100, actions
    assert ("[message] Launch unavailable" in log) == (settings == ["themes"])
    classic, under = shot(plain, actions, settings)[0], shot(plain, "E", settings)[0]
    assert classic.getpixel((637, 477)) == under.getpixel((637, 477))
# B cancels the confirmation; A and B both close a message.
settings_list = shot(modern, "E", ["shutdown"])[0].tobytes()
assert shot(modern, "EEB", ["shutdown"])[0].tobytes() == settings_list
themes_list = shot(modern, "E", ["themes"])[0].tobytes()
assert shot(modern, "EEA", ["themes"])[0].tobytes() == themes_list
assert shot(modern, "EEB", ["themes"])[0].tobytes() == themes_list
# overlayopacity 0 leaves the screen as it was; 100 makes it black.
image = shot(theme("clear", {"style": "modern", "overlayopacity": 0}, light=True), "EE",
             ["shutdown"])[0]
assert image.getpixel((2, 2)) == shot(plain, "", ["shutdown"])[0].getpixel((2, 2))
image = shot(theme("black", {"style": "modern", "overlayopacity": 100}, light=True), "EE",
             ["shutdown"])[0]
assert image.getpixel((2, 2)) == (0, 0, 0) and image.getpixel((637, 477)) == (0, 0, 0)
shutil.rmtree(OUT)
print("Modern dialogs: opt-in, drawn over the whole screen darkened once; classic unchanged")
