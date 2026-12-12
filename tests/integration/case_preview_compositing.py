# SPDX-License-Identifier: GPL-3.0-only
"""Verify text/background/cover layering and theme-dependent preview geometry."""
import json
import os
import re
import signal
import time
from pathlib import Path
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix='preview-compositing-', dir=BUILD))
SD = OUT/'sd'
THEME = OUT/'theme'
FALLBACK = ONION_THEME
for directory in ['Emu/FC','Roms/FC/Imgs','.tmp_update/config']:
    (SD/directory).mkdir(parents=True)
(THEME/'skin').mkdir(parents=True)
(THEME/'config.json').write_bytes((FALLBACK/'config.json').read_bytes())
(SD/'Emu/FC/config.json').write_text(json.dumps(dict(label='NES',rompath='../../Roms/FC',imgpath='../../Roms/FC/Imgs',extlist='nes')))
name='M'*22
(SD/'Roms/FC'/(name+'.nes')).write_bytes(b'')
background=THEME/'skin/preview-bg.png'
Image.new('RGBA',(340,360),(0,0,0,0)).save(background)
def capture(name,elapsed=0):
    path=OUT/(name+'.bmp')
    subprocess.run([os.environ.get('MAINUI_TEST_EXE',str(BUILD / "MainUI-dev")),
                   '--sd-root',str(SD),'--theme',str(THEME),'--fallback',str(FALLBACK),
                   '--system','NES','--elapsed',str(elapsed),'--snapshot',str(path)],cwd=ROOT,check=True,timeout=20)
    return Image.open(path).convert('RGB')
plain=capture('plain')
Image.new('RGBA',(10,10),(255,0,0,255)).save(SD/'Roms/FC/Imgs'/(name+'.png'))
transparent=capture('transparent')
# Text and selection remain visible beneath transparent preview pixels.
assert plain.crop((0,60,640,120)).tobytes()==transparent.crop((0,60,640,120)).tobytes()
assert all(abs(a-b)<=2 for a,b in zip(transparent.getpixel((425,240)),(255,0,0))) # x=640-340+(250-10)/2
bg=Image.new('RGBA',(340,360),(0,0,0,0))
bg.paste((0,255,0,128),(100,0,200,360))
bg.paste((0,0,255,255),(200,0,340,360))
bg.save(background)
layered=capture('layered')
assert layered.crop((300,60,400,120)).tobytes()==plain.crop((300,60,400,120)).tobytes()
assert all(abs(a-b)<=2 for a,b in zip(layered.getpixel((600,80)),(0,0,255)))
assert all(abs(a-b)<=2 for a,b in zip(layered.getpixel((425,240)),(255,0,0))) # Cover is composited after the background.
source=plain.getpixel((450,110))
actual=layered.getpixel((450,110))
expected=tuple((source[i]+(255 if i==1 else 0))//2 for i in range(3))
assert all(abs(a-b)<=2 for a,b in zip(actual,expected)),(actual,expected)
# A title hidden by the preview activates scrolling even if it fits the full row.
(SD/'.tmp_update/config/.romListTitleScroll').write_text('700,120')
idle=capture('scroll-idle',0)
scroll=capture('scroll-active',1000)
assert idle.crop((0,60,300,120)).tobytes()!=scroll.crop((0,60,300,120)).tobytes()
# A preview-bg.png at least 420 px tall runs on beneath the footer, behind
# its bar, hints and counter; shorter ones keep the footer as it was.
(SD/'.tmp_update/config/.romListTitleScroll').unlink()
(SD/'Roms/FC'/('N'*5+'.nes')).write_bytes(b'')  # second row: no cover
for cache in (SD/'Roms/FC').glob('*cache*'):  # list it: build the list again
    cache.unlink()
BLUE, GREEN, MAGENTA = (0, 0, 255), (0, 255, 0), (255, 0, 255)
bar = THEME/'skin/tips-bar-bg.png'


def footer_bar(see_through):
    """The stock bar (opaque), or one opaque up to x 280, clear to 600, then
    half white."""
    if not see_through:
        bar.unlink(missing_ok=True)
        return
    art = Image.new('RGBA', (640, 60), (0, 0, 0, 0))
    art.paste((90, 90, 90, 255), (0, 0, 280, 60))
    art.paste((255, 255, 255, 128), (600, 0, 640, 60))
    art.save(bar)


def panel(width, height):
    """Clear where the list is; rows 360-389 blue, 390-419 half green, and
    anything past 420 magenta, which must never show."""
    art = Image.new('RGBA', (width, height), (0, 0, 0, 0))
    if height > 360:
        art.paste(BLUE + (255,), (0, 360, width, min(height, 390)))
    if height > 390:
        art.paste(GREEN + (128,), (0, 390, width, min(height, 420)))
    if height > 420:
        art.paste(MAGENTA + (255,), (0, 420, width, height))
    art.save(background)


def shot(label, keys='', alternative=False, hidden=False):
    flag = SD/'.tmp_update/config/.mainuiFooterAltLayout'
    flag.unlink(missing_ok=True)
    if alternative:
        flag.write_text('')
    config = json.loads((FALLBACK/'config.json').read_text())
    if hidden:
        config['hideLabels'] = {'hints': True}
    (THEME/'config.json').write_text(json.dumps(config))
    path = OUT/(label+'.bmp')
    subprocess.run([os.environ.get('MAINUI_TEST_EXE', str(BUILD/'MainUI-dev')),
                    '--sd-root', str(SD), '--theme', str(THEME), '--fallback', str(FALLBACK),
                    '--system', 'NES', '--snapshot', str(path)]
                   + (['--input', keys] if keys else []), cwd=ROOT, check=True, timeout=20)
    return Image.open(path).convert('RGB')


def near(pixel, colour, slack=3):
    return all(abs(a - b) <= slack for a, b in zip(pixel, colour))


def band(image):
    return image.crop((0, 420, 640, 480)).tobytes()


footer_bar(True)
background.unlink()
no_panel = shot('no-panel')
# Shorter than 420 px, 364 px included (4 px under the footer): as before.
for height in (360, 364, 400, 419):
    panel(250, height)
    assert band(shot(f'short-{height}')) == band(no_panel), height
for width in (250, 340):
    edge = 640 - width
    for height in (420, 480):
        panel(width, height)
        tall = shot(f'tall-{width}-{height}')
        # Its rows 360-419 at y 420-479, at the preview's own edge, behind a
        # clear bar; never its rows past 420.
        assert near(tall.getpixel((edge + 5, 425)), BLUE), (width, height, tall.getpixel((edge + 5, 425)))
        assert near(tall.getpixel((edge - 5, 425)), no_panel.getpixel((edge - 5, 425)))
        assert near(tall.getpixel((590, 425)), BLUE)
        under = no_panel.getpixel((590, 475))
        assert near(tall.getpixel((590, 475)), tuple((under[i] + GREEN[i]) // 2 for i in range(3)), 4)
        assert near(tall.getpixel((620, 425)), (127, 127, 255), 4)  # half-white bar over it
        assert not any(tall.getpixel((x, y)) == MAGENTA for x in range(0, 640, 4)
                       for y in range(0, 480, 4))
        # The rest of the footer as before, its hints on top.
        assert tall.crop((0, 420, 280, 480)).tobytes() == no_panel.crop((0, 420, 280, 480)).tobytes()
panel(250, 420)
tall = shot('tall')
# The same list without a panel past 360 px: everything above the footer is
# alike.
panel(250, 360)
assert shot('panel-360').crop((0, 0, 640, 420)).tobytes() == tall.crop((0, 0, 640, 420)).tobytes()
panel(250, 420)
# A row without a cover: no preview, so the footer as before.
no_cover = shot('no-cover', 'D')
background.unlink()
assert band(no_cover) == band(shot('no-cover-no-panel', 'D'))
panel(250, 420)
# The opaque stock bar covers it entirely.
footer_bar(False)
covered = shot('covered')
background.unlink()
assert band(covered) == band(shot('covered-no-panel'))
panel(250, 420)
footer_bar(True)
# Alternative footer and hidden hints alike.
assert near(shot('alternative', alternative=True).getpixel((500, 425)), BLUE)
assert near(shot('hidden', hidden=True).getpixel((500, 425)), BLUE)
# The context menu redraws the footer and darkens it, panel and all, once.
menu = shot('menu', 'S')
dimmed = tuple(c * 85 // 255 for c in BLUE)
assert near(menu.getpixel((500, 425)), dimmed, 4), menu.getpixel((500, 425))
# Live, with no input (scripted keys take no partial frames): the title of
# the row with a cover scrolls in partial frames, each equal to a full frame,
# footer included.
(SD/'.tmp_update/config/.romListTitleScroll').write_text('700,120')
handoff = OUT/'handoff'
handoff.mkdir()
process = subprocess.Popen(
    [str(BUILD/'MainUI-dev'), '--sd-root', str(SD), '--theme', str(THEME), '--fallback',
     str(FALLBACK), '--system', 'NES', '--handoff-dir', str(handoff)],
    cwd=ROOT, env=dict(os.environ, MAINUI_VERIFY_PARTIAL='1'), stdout=subprocess.PIPE,
    stderr=subprocess.PIPE, text=True)
try:
    time.sleep(2.5)
finally:
    process.send_signal(signal.SIGTERM)
    log, errors = process.communicate(timeout=10)
assert process.returncode == 0 and 'differs' not in errors, errors[-2000:]
assert int(re.search(r'verified-partial (\d+)', log).group(1)) > 0, log[-1000:]
# preview.json "rounded": a cover's corners rounded and a semi-transparent
# rounded underlay padding px around it, within the preview pane; classic
# (the default) as always.
(SD/'.tmp_update/config/.romListTitleScroll').unlink()
STYLE = SD/'.tmp_update/config/preview.json'
RED = (255, 0, 0)


def style(text):
    STYLE.unlink(missing_ok=True)
    if text is not None:
        STYLE.write_text(text)


def cover(width, height, half_clear=False):
    art = Image.new('RGBA', (width, height), RED + (255,))
    if half_clear:
        art.paste((0, 0, 0, 0), (0, 0, width // 2, height))
    art.save(SD/'Roms/FC/Imgs'/(name+'.png'))
    for cache in (SD/'Roms/FC').glob('*cache*'):
        cache.unlink()


background.unlink()  # the fallback theme's preview-bg.png then
footer_bar(True)
cover(100, 60)
style(None)
classic = shot('style-classic')
for text in ('{"style": "classic", "radius": 20}', '{"style": "rounded", "radius": 0, "opacity": 0}',
             '{"style": "Rounded"}', 'not json', ''):
    style(text)
    assert shot('style-plain').tobytes() == classic.tobytes(), text
spots = [(x, y) for y in range(60, 420) for x in range(250, 640) if classic.getpixel((x, y)) == RED]
X, Y = min(p[0] for p in spots), min(p[1] for p in spots)  # the cover's corner
R, B = max(p[0] for p in spots), max(p[1] for p in spots)
assert (R - X + 1, B - Y + 1) == (100, 60), (X, Y, R, B)
PANE = 640 - Image.open(FALLBACK/'skin/preview-bg.png').width


def darker(pixel, under, opacity=25, colour=(0, 0, 0)):
    a = opacity / 100
    return near(pixel, tuple(round(u * (1 - a) + c * a) for u, c in zip(under, colour)), 3)


style('{"style": "rounded"}')  # radius 8, padding 6, black at 25 %
rounded = shot('style-rounded')
mid = X + 50
assert rounded.getpixel((mid, Y + 30)) == RED and rounded.getpixel((mid, Y)) == RED  # not darker
assert rounded.getpixel((X, Y + 30)) == RED and rounded.getpixel((X + 3, Y + 3)) == RED
assert rounded.getpixel((X, Y)) != RED and rounded.getpixel((R, B)) != RED  # rounded corners
assert darker(rounded.getpixel((X, Y)), classic.getpixel((X - 1, Y - 1)))  # the underlay there
assert darker(rounded.getpixel((mid, Y - 5)), classic.getpixel((mid, Y - 5)))  # padding above
assert darker(rounded.getpixel((R + 6, Y + 30)), classic.getpixel((R + 6, Y + 30)))  # and right
assert rounded.getpixel((mid, Y - 7)) == classic.getpixel((mid, Y - 7))  # beyond it
assert rounded.getpixel((X - 6, Y - 6)) == classic.getpixel((X - 6, Y - 6))  # its 14 px corner
# Corners only, then the underlay only, in another color.
style('{"style": "rounded", "opacity": 0}')
corners = shot('style-corners')
assert near(corners.getpixel((X, Y)), classic.getpixel((X - 1, Y - 1))) and corners.getpixel((mid, Y)) == RED
assert corners.getpixel((mid, Y - 5)) == classic.getpixel((mid, Y - 5))
style('{"style": "rounded", "radius": 0, "padding": 4, "color": "#FFFFFF", "opacity": 100}')
underlay = shot('style-underlay')
assert underlay.getpixel((X, Y)) == RED and underlay.getpixel((mid, Y - 3)) == (255, 255, 255)
assert underlay.getpixel((mid, Y - 5)) == classic.getpixel((mid, Y - 5))
# A cover's own transparency kept: the underlay shows through it.
style('{"style": "rounded"}')
cover(100, 60, half_clear=True)
clear_half = shot('style-transparent')
style(None)
assert darker(clear_half.getpixel((X + 25, Y + 30)),
              shot('style-transparent-classic').getpixel((X + 25, Y + 30)))
# A cover filling the pane: the underlay stays within it, never over the
# list, the header or the footer.
cover(250, 360)
style(None)
full_classic = shot('style-full-classic')
style('{"style": "rounded", "padding": 16, "opacity": 100}')
full = shot('style-full')
assert full.crop((0, 0, PANE, 480)).tobytes() == full_classic.crop((0, 0, PANE, 480)).tobytes()
assert full.crop((0, 0, 640, 60)).tobytes() == full_classic.crop((0, 0, 640, 60)).tobytes()
assert full.crop((0, 420, 640, 480)).tobytes() == full_classic.crop((0, 420, 640, 480)).tobytes()
assert full.tobytes() != full_classic.tobytes()
# With the tall preview background under the footer: the footer as without
# the style; the underlay never runs on beneath it.
cover(100, 60)
panel(250, 420)
style(None)
tall_classic = shot('style-tall-classic')
style('{"style": "rounded", "padding": 16}')
assert band(shot('style-tall')) == band(tall_classic)
background.unlink()
# A row without a cover: no empty frame; and the context menu over it all.
style('{"style": "rounded"}')
no_cover_rounded = shot('style-no-cover', 'D')
style(None)
assert no_cover_rounded.tobytes() == shot('style-no-cover-classic', 'D').tobytes()
style('{"style": "rounded"}')
menu_rounded = shot('style-menu', 'S')
style(None)
menu_classic = shot('style-menu-classic', 'S')
assert band(menu_rounded) == band(menu_classic)
assert menu_rounded.getpixel((X + 50, Y + 30)) == menu_classic.getpixel((X + 50, Y + 30))
# Live: the title scrolling beside a rounded cover, each partial frame equal
# to a full frame (the underlay never darkens over itself).
style('{"style": "rounded"}')
(SD/'.tmp_update/config/.romListTitleScroll').write_text('700,120')
process = subprocess.Popen(
    [str(BUILD/'MainUI-dev'), '--sd-root', str(SD), '--theme', str(THEME), '--fallback',
     str(FALLBACK), '--system', 'NES', '--handoff-dir', str(handoff)],
    cwd=ROOT, env=dict(os.environ, MAINUI_VERIFY_PARTIAL='1'), stdout=subprocess.PIPE,
    stderr=subprocess.PIPE, text=True)
try:
    time.sleep(2.5)
finally:
    process.send_signal(signal.SIGTERM)
    log, errors = process.communicate(timeout=10)
assert process.returncode == 0 and 'differs' not in errors, errors[-2000:]
assert int(re.search(r'verified-partial (\d+)', log).group(1)) > 0, log[-1000:]
style(None)
print('Preview alpha compositing, full-width labels, theme pane edge, overflow activation, the '
      'tall preview background under the footer and the rounded preview style passed:', OUT)
