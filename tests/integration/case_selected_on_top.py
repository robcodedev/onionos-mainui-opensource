# SPDX-License-Identifier: GPL-3.0-only
"""preview.json's "selectedontop": true draws a game list's selected row over
its cover or video, across the whole screen: selection bar, icon, title and
Favorite mark, laid out as for a game without a cover, so a title that fits
the screen no longer scrolls. The other rows stay beneath the preview, as
before. Without a preview, or without the key, or with anything but true,
the screen is as before, also with a fixed width or rounded previews. Live,
every partial frame, a title scrolling over a cover or a video's frames
under or beside the row, equals a full frame."""
import json
import os
from pathlib import Path
import re
import signal
import subprocess
import tempfile
import time
from PIL import Image, ImageChops
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="selected-on-top-", dir=BUILD))
SD = OUT / "sd"
CONFIG = SD / ".tmp_update/config"
ROMS = SD / "Roms/FC"
for directory in ("Emu/FC", "Roms/FC/Imgs", "Roms/FC/media/videos", ".tmp_update/config"):
    (SD / directory).mkdir(parents=True)
(SD / "Emu/FC/config.json").write_text(json.dumps(dict(
    label="NES", rompath="../../Roms/FC", imgpath="../../Roms/FC/Imgs", launch="launch.sh",
    extlist="nes")))
STYLE = CONFIG / "preview.json"
SCROLL = CONFIG / ".romListTitleScroll"
BLUE = (40, 40, 200)
# Rows: a short title, one that fits the screen but not beside the cover,
# one longer than the screen, each with a tall cover, then one without.
FITS = "B title that fits the screen, not beside a cover"
LONG = "C title " + "far too long to fit across the whole screen " * 2
for name in ("A short", FITS, LONG.strip()):
    (ROMS / (name + ".nes")).write_bytes(b"rom")
    Image.new("RGB", (600, 900), BLUE).save(ROMS / "Imgs" / (name + ".png"))
(ROMS / "D without a cover.nes").write_bytes(b"rom")


def style(value):
    STYLE.unlink(missing_ok=True)
    if value is not None:
        STYLE.write_text(value if isinstance(value, str) else json.dumps(value))


def shot(keys="", elapsed=0, env=None):
    target = OUT / "shot.bmp"
    command = [str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme", str(ONION_THEME),
               "--system", "NES", "--elapsed", str(elapsed), "--snapshot", str(target),
               "--handoff-dir", str(HANDOFF)]
    if keys:
        command += ["--input", keys]
    subprocess.run(command, cwd=ROOT, check=True, timeout=30, capture_output=True, env=env)
    (SD / "appconfigs/romwinidx.json").unlink(missing_ok=True)
    with Image.open(target) as image:
        return image.convert("RGB")


def has(image, color, area):
    data = image.crop(area).tobytes()
    return any(tuple(data[i:i + 3]) == color for i in range(0, len(data), 3))


def changed(a, b):
    """The box of the pixels that differ, or None."""
    return ImageChops.difference(a, b).getbbox()


HANDOFF = OUT / "handoff"
HANDOFF.mkdir()
KEYS = ("", "D", "DD", "DDD")
# Off: as before, byte for byte, whatever else preview.json holds.
style(None)
plain = {keys: shot(keys) for keys in KEYS}
SELECTION = plain["DDD"].getpixel((10, 75 + 180))
for value in ({}, {"selectedontop": False}, {"selectedontop": 1}, {"selectedontop": "true"},
              {"selectedontop": None}, {"selectedOnTop": True}, {"selected_on_top": True}):
    style(value)
    for keys in KEYS:
        assert shot(keys).tobytes() == plain[keys].tobytes(), (value, keys)

for extra in ({}, {"width": 320}, {"style": "rounded", "padding": 16, "opacity": 100},
              {"width": 200, "style": "rounded"}):
    style(extra)
    off = {keys: shot(keys) for keys in KEYS}
    style(dict(extra, selectedontop=True))
    edge = 640 - extra.get("width", 250)
    for row, keys in enumerate(KEYS[:3]):
        on = shot(keys)
        top = 60 + 60 * row
        # Only the selected row changes: over the cover, its selection bar.
        found = changed(on, off[keys])
        assert found and found[1] >= top and found[3] <= top + 60, (extra, keys, found)
        assert has(on, SELECTION, (edge, top, 640, top + 60)), (extra, keys)
        # Off, the cover hides the bar where it is; beside it the bar shows,
        # as with a narrower cover without a width.
        cover = [x for x in range(edge, 640) if off[keys].getpixel((x, 240)) == BLUE]
        assert cover and not has(off[keys], SELECTION, (cover[0], top, cover[-1] + 1, top + 60))
        # The cover is still there beneath the other rows.
        assert has(on, BLUE, (edge, 60, 640, 420)), (extra, keys)
    # A game without a cover: as before.
    assert shot("DDD").tobytes() == off["DDD"].tobytes(), extra

# A title that fits the screen stops scrolling; a longer one still scrolls.
SCROLL.write_text("100,200")
for extra in ({}, {"width": 320}):
    style(extra)
    assert changed(shot("D", 0), shot("D", 4000)), extra
    style(dict(extra, selectedontop=True))
    assert not changed(shot("D", 0), shot("D", 4000)), extra
    early, late = shot("DD", 0), shot("DD", 4000)
    found = changed(early, late)
    assert found and found[1] >= 180 and found[3] <= 240, (extra, found)
SCROLL.unlink()

# Live: a long title scrolling over a cover redraws only its row, the cover
# beneath it, each frame as a full frame.
(ROMS / (LONG.strip() + ".nes")).rename(ROMS / ("0" + LONG.strip() + ".nes"))
(ROMS / "Imgs" / (LONG.strip() + ".png")).rename(ROMS / "Imgs" / ("0" + LONG.strip() + ".png"))
for cache in ROMS.glob("*cache*"):
    cache.unlink()


def live(env, seconds=2.5):
    process = subprocess.Popen([str(BUILD / "MainUI-dev"), "--sd-root", str(SD), "--theme",
                                str(ONION_THEME), "--system", "NES", "--handoff-dir",
                                str(HANDOFF)], cwd=ROOT, env=dict(env, MAINUI_VERIFY_PARTIAL="1"),
                               stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
    time.sleep(seconds)
    alive = process.poll() is None
    process.send_signal(signal.SIGTERM)
    log, errors = process.communicate(timeout=10)
    assert alive and process.returncode == 0 and "differs" not in errors, errors[-2000:]
    return int(re.search(r"verified-partial (\d+)", log).group(1)), errors


SCROLL.write_text("100,200")
for extra in ({}, {"width": 320}, {"style": "rounded"}):
    style(dict(extra, selectedontop=True))
    count, _ = live(dict(os.environ))
    assert count > 0, extra

# Video: a tall one plays under the selected row, so each of its frames is
# drawn with the row over it again, as a full frame draws it; a wide one,
# clear of the row, still alone.
FFMPEG = ("libavutil.so.54", "libswscale.so.3", "libavcodec.so.56", "libavformat.so.56",
          "libswresample.so.1")
PARASYTE = SD / ".tmp_update/lib/parasyte"
PARASYTE.mkdir(parents=True)
for soname in FFMPEG:
    (PARASYTE / soname).symlink_to((BUILD / "ffstub.so").resolve())
(CONFIG / ".romListVideoPreview").write_text("0")
env = dict(os.environ)
env.pop("LD_LIBRARY_PATH", None)
video = ROMS / "media/videos" / ("0" + LONG.strip() + ".mp4")
FRAME0 = (0, 255, 100)  # the stub's first frame
for size, alone in (("120 240", False), ("320 240", True)):
    video.write_text(f"STUB {size} 200 20\n")
    for extra in ({}, {"width": 320}):
        style(extra)
        off = shot(elapsed=1000, env=env)
        style(dict(extra, selectedontop=True))
        on = shot(elapsed=1000, env=env)
        found = changed(on, off)
        assert found and found[1] >= 60 and found[3] <= 120, (size, extra, found)
        assert has(on, FRAME0, (0, 60, 640, 420)), (size, extra)
        if alone:
            assert not has(off, FRAME0, (0, 60, 640, 120))
        else:
            assert has(off, FRAME0, (0, 60, 640, 120))
            assert not has(on, FRAME0, (390, 60, 640, 120))
        for scroll in ("100,200", None):
            SCROLL.unlink(missing_ok=True)
            if scroll:
                SCROLL.write_text(scroll)
            _, errors = live(env)
            assert "a video preview frame matches" in errors or \
                "a video frame drawn alone matches" in errors, errors[-2000:]
            if not scroll:
                assert ("a video frame drawn alone matches" in errors) == alone, \
                    (size, extra, errors[-2000:])
SCROLL.unlink(missing_ok=True)
style(None)
print("preview.json selectedontop: the selected row over the cover or video, as a full frame")
