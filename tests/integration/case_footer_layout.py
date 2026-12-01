# SPDX-License-Identifier: GPL-3.0-only
"""Footers in the Onion theme (tests/test_frame.c): stock's layout exactly as
v1.0.9 drew it, and the alternative with the page counter at x 20 and the
hints at the right, B's before A's. An empty .mainuiFooterAltLayout in the
configuration folder selects the alternative; it changes the footer only."""
import json
from pathlib import Path
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
result = subprocess.run([str(BUILD / "fixture-frame"), str(ONION_THEME)], cwd=ROOT,
                        check=True, timeout=30, capture_output=True, text=True)
print(result.stdout.strip())

OUT = Path(tempfile.mkdtemp(prefix="footer-layout-", dir=BUILD))
SD = OUT / "sd"
CONFIG = SD / ".tmp_update/config"
for folder in ("Emu/FC", "Roms/FC", ".tmp_update/config"):
    (SD / folder).mkdir(parents=True)
(SD / "Emu/FC/config.json").write_text(json.dumps(dict(
    label="NES", rompath="../../Roms/FC", extlist="nes")))
(CONFIG / "main-menu.json").write_text(json.dumps({"menu": dict(games=True)}))
for i in range(24):
    (SD / f"Roms/FC/game{i:02}.nes").write_bytes(b"rom")


def shot(actions):
    target = OUT / "shot.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(ONION_THEME),
                    "--input", actions, "--snapshot", str(target)],
                   cwd=ROOT, check=True, timeout=30, capture_output=True)
    image = Image.open(target).convert("RGB")
    return image.crop((0, 0, 640, 420)).tobytes(), image.crop((0, 420, 640, 480)).tobytes()


# A ROM list with its counter, and the context menu's OK/CANCEL footer.
for actions in ("EED", "EES"):
    screen, footer = shot(actions)
    (CONFIG / ".mainuiFooterAltLayout").write_bytes(b"")
    alt_screen, alt_footer = shot(actions)
    (CONFIG / ".mainuiFooterAltLayout").unlink()
    assert alt_footer != footer, actions + ": the marker did not change the footer"
    assert alt_screen == screen, actions + ": the marker changed more than the footer"
print("The marker selects the alternative footer and changes nothing else")

# Home has only A's hint: B does nothing there. A ROM list keeps both.
A_COLOR, B_COLOR = (18, 220, 40), (230, 20, 210)
button_theme = OUT / "button-theme"
(button_theme / "skin").mkdir(parents=True)
(button_theme / "config.json").write_bytes((ONION_THEME / "config.json").read_bytes())
Image.new("RGB", (30, 30), A_COLOR).save(button_theme / "skin/icon-A-54.png")
Image.new("RGB", (30, 30), B_COLOR).save(button_theme / "skin/icon-B-54.png")


def footer_colors(actions):
    target = OUT / "buttons.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(button_theme),
                    "--fallback", str(ONION_THEME), "--input", actions, "--snapshot",
                    str(target)], cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        footer = image.convert("RGB").crop((0, 420, 640, 480))
        xs = {color: [x for x in range(640) if footer.getpixel((x, 30)) == color]
              for color in (A_COLOR, B_COLOR)}
    return xs[A_COLOR], xs[B_COLOR]


for alternative in (False, True):
    if alternative:
        (CONFIG / ".mainuiFooterAltLayout").write_bytes(b"")
    home_a, home_b = footer_colors("")
    list_a, list_b = footer_colors("EE")
    assert home_a and not home_b, f"Home footer (alternative {alternative}): {home_a} {home_b}"
    assert list_a and list_b, f"ROM list footer (alternative {alternative})"
    # The standard layout starts A's hint at x 20 on both screens.
    if not alternative:
        assert home_a[0] == list_a[0] == 20, (home_a[0], list_a[0])
if (CONFIG / ".mainuiFooterAltLayout").exists():
    (CONFIG / ".mainuiFooterAltLayout").unlink()
print("Home shows A's hint alone, in both footer layouts")

# Settings, About device and the Wi-Fi page count their rows, as lists do:
# the footer changes as the selection moves. Display keeps B's hint alone.
# A simulated Mini+ (model 354), which has Wi-Fi.
RUNTIME = OUT / "runtime"
RUNTIME.mkdir()
for name, value in (("deviceModel", "354"), ("percBat", "63"), ("charging", "0"),
                    ("sleeping", "0"), ("lid", "1"),
                    ("wifi-status.txt", "wpa_state=DISCONNECTED\n")):
    (RUNTIME / name).write_text(value)
(CONFIG / "main-menu.json").write_text(json.dumps(
    {"menu": dict(settings=True), "settings": ["wifi", "display", "about"]}))


def settings_footer(actions):
    # Each shot starts on the main menu with Wi-Fi off, not where the last
    # one left it (the screen last shown) or what it changed.
    (RUNTIME / "console-position.json").unlink(missing_ok=True)
    (SD / "system.json").write_text('{"wifi":0}')
    target = OUT / "settings.bmp"
    subprocess.run([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(ONION_THEME),
                    "--device-dir", str(RUNTIME), "--input", actions, "--snapshot", str(target)],
                   cwd=ROOT, check=True, timeout=30, capture_output=True)
    with Image.open(target) as image:
        return image.convert("RGB").crop((0, 420, 640, 480)).tobytes()


assert settings_footer("E") != settings_footer("ED"), "Settings has no row counter"
assert settings_footer("EDDE") != settings_footer("EDDED"), "About device has no row counter"
# Wi-Fi off: one row, 1/1, unlike Settings' 1/3.
assert settings_footer("EE") != settings_footer("E"), "the Wi-Fi page has no row counter"
assert settings_footer("EDE") == settings_footer("EDED"), "Display gained a counter"
(CONFIG / "main-menu.json").write_text(json.dumps(
    {"menu": dict(settings=True), "settings": ["language"]}))
assert settings_footer("EE") != settings_footer("EED"), "Change language has no row counter"
print("Settings, About device, Wi-Fi and Change language count their rows")
