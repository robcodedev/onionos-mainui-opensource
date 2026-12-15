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
# A cover's own transparency kept, and the corners and underlay follow its
# visible pixels: its clear left half gets neither, but for the padding.
style('{"style": "rounded"}')
cover(100, 60, half_clear=True)
clear_half = shot('style-transparent')
style(None)
clear_classic = shot('style-transparent-classic')
assert clear_half.getpixel((X + 25, Y + 30)) == clear_classic.getpixel((X + 25, Y + 30))
assert clear_half.getpixel((X + 43, Y + 30)) == clear_classic.getpixel((X + 43, Y + 30))
assert darker(clear_half.getpixel((X + 46, Y + 30)), clear_classic.getpixel((X + 46, Y + 30)))
assert clear_half.getpixel((X + 50, Y)) != RED and clear_half.getpixel((X + 50, Y + 30)) == RED
assert clear_half.getpixel((X + 58, Y)) == RED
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

# Alpha-aware bounds: the smallest rectangle of pixels with alpha above 0.
# The picture keeps its place; its corners and the underlay follow those
# bounds. A 240x360 cover is drawn at (PANE + 5, 60).
CX, CY = PANE + 5, 60
WHITE = (255, 255, 255)


def art(image, name_=name):
    image.save(SD/'Roms/FC/Imgs'/(name_+'.png'))
    for cache in (SD/'Roms/FC').glob('*cache*'):
        cache.unlink()


def margins(box, size=(240, 360), fill=RED + (255,)):
    image = Image.new('RGBA', size, (0, 0, 0, 0))
    image.paste(fill, box)
    return image


def underlay_box(image, under):
    """The box of white, with a white underlay at 100 %, where under has none."""
    spots = [(x, y) for y in range(60, 420) for x in range(PANE, 640)
             if image.getpixel((x, y)) == WHITE and under.getpixel((x, y)) != WHITE]
    return (min(p[0] for p in spots), min(p[1] for p in spots),
            max(p[0] for p in spots) + 1, max(p[1] for p in spots) + 1)


WHITE_UNDER = '{"style": "rounded", "radius": 0, "padding": 4, "color": "#FFFFFF", "opacity": 100}'
# Visible from (5, 6) to (242, 353) of a 250x360 cover, as a ScreenScraper
# mix: the bounds x 5, y 6, w 238, h 348; here a 240 px cover, from (5, 6)
# to (232, 353).
asymmetric = margins((5, 6, 233, 354))
art(asymmetric)
style(None)
base = shot('alpha-classic')
reds = [(x, y) for y in range(60, 420) for x in range(PANE, 640) if base.getpixel((x, y)) == RED]
assert (min(p[0] for p in reds), min(p[1] for p in reds)) == (CX + 5, CY + 6)
style(WHITE_UNDER)
assert underlay_box(shot('alpha-underlay'), base) == (CX + 1, CY + 2, CX + 237, CY + 358)
style('{"style": "rounded", "opacity": 0}')
corners = shot('alpha-corners')
assert corners.getpixel((CX + 5, CY + 6)) != RED and corners.getpixel((CX + 232, CY + 353)) != RED
assert corners.getpixel((CX + 5, CY + 100)) == RED and corners.getpixel((CX + 100, CY + 6)) == RED
reds = [(x, y) for y in range(60, 420) for x in range(PANE, 640) if corners.getpixel((x, y)) == RED]
assert (min(p[0] for p in reds), max(p[0] for p in reds)) == (CX + 5, CX + 232)  # in place
# A pixel at alpha 1 counts; a hole inside stays under the underlay.
faint = asymmetric.copy()
faint.putpixel((2, 180), (0, 0, 255, 1))
faint.paste((0, 0, 0, 0), (100, 100, 140, 140))
art(faint)
style(None)
base = shot('alpha-faint-classic')
style(WHITE_UNDER)
faint_shot = shot('alpha-faint')
assert underlay_box(faint_shot, base) == (CX - 2, CY + 2, CX + 237, CY + 358)
assert faint_shot.getpixel((CX + 120, CY + 120)) == WHITE  # the hole
# A panel with its own rounded, semi-transparent corners: its bounds alike.
panel_art = Image.new('RGBA', (240, 360), (0, 0, 0, 0))
from PIL import ImageDraw  # noqa: E402
ImageDraw.Draw(panel_art).rounded_rectangle((5, 6, 232, 353), 16, fill=RED + (160,))
art(panel_art)
style(None)
base = shot('alpha-panel-classic')
style(WHITE_UNDER)
assert underlay_box(shot('alpha-panel'), base) == (CX + 1, CY + 2, CX + 237, CY + 358)
# Scaled down from 480x720 with margins twice as wide: the scaled cover's
# bounds, give or take a pixel the filter blends.
art(margins((10, 12, 466, 708), (480, 720)))
style(None)
base = shot('alpha-scaled-classic')
style(WHITE_UNDER)
found = underlay_box(shot('alpha-scaled'), base)
assert all(abs(a - b) <= 1 for a, b in zip(found, (CX + 1, CY + 2, CX + 237, CY + 358))), found
# A tiny visible part: the radius kept to half its shorter side.
art(margins((100, 200, 106, 204)))
style(None)
base = shot('alpha-tiny-classic')
style('{"style": "rounded", "radius": 24, "padding": 4, "color": "#FFFFFF", "opacity": 100}')
tiny = shot('alpha-tiny')
assert underlay_box(tiny, base) == (CX + 96, CY + 196, CX + 110, CY + 208)
assert tiny.getpixel((CX + 100, CY + 200)) != RED and tiny.getpixel((CX + 102, CY + 201)) == RED
# Fully transparent: no underlay, no corners; as classic.
art(Image.new('RGBA', (240, 360), (0, 0, 0, 0)))
style(None)
base = shot('alpha-none-classic')
style(WHITE_UNDER)
assert shot('alpha-none').tobytes() == base.tobytes()
style('{"style": "rounded", "padding": 16, "opacity": 100}')
assert shot('alpha-none-padded').tobytes() == base.tobytes()
# Opaque RGB, and a palette with a transparent index: as their RGBA twins.
cover(100, 60)
style('{"style": "rounded"}')
opaque_rgba = shot('alpha-rgba')
Image.new('RGB', (100, 60), RED).save(SD/'Roms/FC/Imgs'/(name+'.png'))
for cache in (SD/'Roms/FC').glob('*cache*'):
    cache.unlink()
assert shot('alpha-rgb').tobytes() == opaque_rgba.tobytes() == rounded.tobytes()
paletted = Image.new('P', (100, 60), 1)
paletted.putpalette([0, 0, 0, 255, 0, 0] + [0] * 762)
paletted.paste(0, (0, 0, 50, 60))
paletted.save(SD/'Roms/FC/Imgs'/(name+'.png'), transparency=0)
for cache in (SD/'Roms/FC').glob('*cache*'):
    cache.unlink()
assert shot('alpha-palette').tobytes() == clear_half.tobytes()
# Two covers with visible parts of one size at other offsets: the underlay
# made for the first is placed for the second, and again for the first; a
# cover drawn again is not scanned again.
other = 'O' * 5
(SD/'Roms/FC'/(other+'.nes')).write_bytes(b'')
art(asymmetric)
art(margins((20, 30, 248 - 20, 377 - 30)), other)


def scanned(keys):
    path = OUT/'alpha-moves.bmp'
    result = subprocess.run([str(BUILD/'MainUI-dev'), '--sd-root', str(SD), '--theme', str(THEME),
                             '--fallback', str(FALLBACK), '--system', 'NES', '--snapshot',
                             str(path), '--input', keys], cwd=ROOT, check=True, timeout=20,
                            capture_output=True, text=True)
    return Image.open(path).convert('RGB'), int(re.search(r'preview-visible-scans (\d+)',
                                                          result.stdout).group(1))


style(None)
second_classic = shot('alpha-second-classic', 'DD')
first_classic = shot('alpha-first-classic')
style(WHITE_UNDER)
second, count = scanned('DD')
assert underlay_box(second, second_classic) == (CX + 16, CY + 26, CX + 232, CY + 351), \
    underlay_box(second, second_classic)
assert count == 2, count
first, count = scanned('DDUUDDUU')
assert underlay_box(first, first_classic) == (CX + 1, CY + 2, CX + 237, CY + 358)
assert count == 2, count
# Live, with selectedontop and a width too: partial frames as full ones; a
# title long enough to scroll across the whole screen then.
for extra in ({}, {"width": 320, "selectedontop": True}):
    style(json.dumps(dict({"style": "rounded", "padding": 8}, **extra)))
    if extra:
        (SD/'Roms/FC'/(name+'.nes')).rename(SD/'Roms/FC'/(name * 3+'.nes'))
        (SD/'Roms/FC/Imgs'/(name+'.png')).rename(SD/'Roms/FC/Imgs'/(name * 3+'.png'))
        for cache in (SD/'Roms/FC').glob('*cache*'):
            cache.unlink()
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
    assert int(re.search(r'verified-partial (\d+)', log).group(1)) > 0, (extra, log[-1000:])
    assert int(re.search(r'preview-visible-scans (\d+)', log).group(1)) == 1, log[-1000:]
(SD/'.tmp_update/config/.romListTitleScroll').unlink()
style(None)
print('Preview alpha compositing, full-width labels, theme pane edge, overflow activation, the '
      'tall preview background under the footer and the rounded preview style passed:', OUT)
