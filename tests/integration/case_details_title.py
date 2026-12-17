# SPDX-License-Identifier: GPL-3.0-only
"""Game Info draws a kept title layout exactly as a freshly wrapped one, and
its metadata at the ROM list's font size."""
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
from PIL import Image
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix='details-title-', dir=BUILD))
SD = OUT / 'sd'
for directory in ['Emu/FC', 'Roms/FC']:
    (SD / directory).mkdir(parents=True)
(SD / 'Emu/FC/config.json').write_text(
    json.dumps(dict(label='NES', rompath='../../Roms/FC', extlist='nes')))
# Seven games, two more than the five title layouts kept.
titles = ['Super Mario Bros. 3 (USA) (Rev 1) [!] The Very Long Edition With Extra Words',
          'العربية ' * 12, 'A' * 120, 'Short',
          'Long_filename_without_any_spaces_at_all_for_wrapping_purposes_x',
          "The Legend of Zelda - Link's Awakening DX (USA, Europe) (Rev 2) (SGB Enhanced)",
          'Castlevania - Symphony of the Night (USA) (Disc 1) (Director\'s Cut Edition)']
for i, title in enumerate(titles):
    (SD / 'Roms/FC' / ('%02d %s.nes' % (i, title))).write_bytes(b'')


def details(inputs, theme=ONION_THEME):
    output = OUT / 'details.bmp'
    subprocess.run([os.environ.get('MAINUI_TEST_EXE', str(BUILD / 'MainUI-dev')),
                    '--sd-root', str(SD), '--theme', str(theme), '--fallback',
                    str(ONION_THEME), '--system', 'NES', '--refresh-caches', '--input', inputs,
                    '--snapshot', str(output)], cwd=ROOT, check=True, timeout=20)
    return Image.open(output).convert('RGB')


first = details('R')
# The long title takes several lines below the system name (y 130 on).
lines = {y // 20 for y in range(130, 300) for x in range(274, 634)
         if min(first.getpixel((x, y))) > 200}
assert len(lines) >= 3, sorted(lines)
# Back to it from the next game: its layout is reused.
assert details('RDU').tobytes() == first.tobytes()
# Back after all seven: its layout was replaced and is worked out again.
assert details('R' + 'D' * 7 + 'U' * 7).tobytes() == first.tobytes()
for i in range(1, len(titles)):
    assert details('R' + 'D' * i + 'U' * i + 'D' * i).tobytes() == details('R' + 'D' * i).tobytes()
# A queued page press may arrive before the first details redraw. Its layout
# must be prepared from the current font/title before L2/R2 is consumed.
first_rom = '00 ' + titles[0] + '.nes'
(SD / 'Roms/FC/gamelist.xml').write_text(
    '<gameList><game><path>./' + first_rom + '</path>'
    '<desc>' + ('This is a description with enough words to need another page. ' * 25) +
    '</desc></game></gameList>')
paged = details('R4').tobytes()
assert paged != details('R').tobytes(), (
    'R2 immediately after opening Game Info must page the description')
# With .gameInfoAutoScroll, R2 before the scrolling starts pages at once
# as well, rather than only cancelling the start.
(SD / '.tmp_update/config').mkdir(parents=True, exist_ok=True)
(SD / '.tmp_update/config/.gameInfoAutoScroll').write_text('30000,20')
assert details('R4').tobytes() == paged, (
    'R2 before auto-scroll starts must page the description at once')

# Its genre, rating and description follow the ROM list's font size
# (.romListFontSize) at 3/4, at least 15: the theme's 25 gives 18 as
# without it. Lines are never drawn over each other, the footer stays as
# it is, and at the largest size a description line is kept below a long
# genre, and pages.
(SD / '.tmp_update/config/.gameInfoAutoScroll').unlink()
(SD / 'Roms/FC/gamelist.xml').write_text(
    '<gameList><game><path>./' + first_rom + '</path>'
    '<genre>' + 'Platform, Action, Adventure and a genre long enough to wrap ' * 3 + '</genre>'
    '<rating>0.8</rating><desc>' + 'Words in a description line. ' * 40 + '</desc></game>'
    '</gameList>')
SIZE = SD / '.tmp_update/config/.romListFontSize'


def runs(image):
    """The rows of text below the title, as (first, last) row runs."""
    rows = [y for y in range(220, 420)
            if any(min(image.getpixel((x, y))) > 200 for x in range(274, 634))]
    found = []
    for y in rows:
        if found and y == found[-1][1] + 1:
            found[-1][1] = y
        else:
            found.append([y, y])
    return found


INFO = SD / '.tmp_update/config/.gameInfoFontSize'


def sized(size, inputs='R', info=None):
    """With the ROM list's font size, and Game Info's own (.gameInfoFontSize)."""
    SIZE.unlink(missing_ok=True)
    INFO.unlink(missing_ok=True)
    if size:
        SIZE.write_text(str(size))
    if info is not None:
        INFO.write_text(str(info))
    return details(inputs)


def measured(image, size):
    """The tallest line of text below the title, which must be no taller
    than size, its lines at least size apart and the footer as it was."""
    found = runs(image)
    height = max(last - first + 1 for first, last in found)
    assert height <= size + 1, (size, found)  # none merged
    starts = [first for first, _ in found]
    assert min(b - a for a, b in zip(starts, starts[1:])) >= size, (size, found)
    assert image.crop((0, 420, 640, 480)).tobytes() == plain.crop((0, 420, 640, 480)).tobytes()
    return height


plain = sized(None)
assert sized(24).tobytes() == plain.tobytes() and sized(25).tobytes() == plain.tobytes()
# Lines at least the font's size apart: the font's height, not 40 px.
tallest = [measured(sized(size), (size or 25) * 3 // 4) for size in (20, None, 28, 32, 40, 60)]
assert tallest == sorted(tallest) and len(set(tallest)) == len(tallest), tallest
# .gameInfoFontSize, 15 to 36, is Game Info's size as it is,
# whatever the ROM list's; without it, or with a size out of range, 3/4 of
# the list's again, 45 from 60, not 30.
own = []
for info in (15, 20, 25, 30, 36):
    image = sized(None, info=info)
    assert sized(20, info=info).tobytes() == image.tobytes()
    assert sized(60, info=info).tobytes() == image.tobytes()
    own.append(measured(image, info))
assert own == sorted(own) and len(set(own)) == len(own), own
assert sized(None, info=18).tobytes() == plain.tobytes()
assert own[-1] < tallest[-1]  # 45 from 60, above any override
# 370 and 999 too, such as once hung MainUI as it started; and anything past
# what is read (63 bytes), or a NUL byte, as text after 20.
for invalid in ('12', '14', '37', '60', 'large', '', '15 16', '20,', ',20', '0000000000123', '370',
                '999', '20' + ' ' * 61 + 'x', '20' + ' ' * 70, '20\0x'):
    assert sized(60, info=invalid).tobytes() == sized(60).tobytes(), invalid
# At 30, under the long title: a line of the long description, which pages,
# also before auto-scroll starts.
thirty = sized(None, info=30)
assert len(runs(thirty)) >= 3 and sized(None, 'R4', info=30).tobytes() != thirty.tobytes()
largest = sized(60)
assert len(runs(largest)) >= 3 and sized(60, 'R4').tobytes() != largest.tobytes()
# A title wrapping to more lines than are kept laid out (256), here a
# Favorite's label of 400 lines, paged before Game Info is first drawn: the
# title is counted, not multiplied out (a sanitized build checks that).
(SD / 'Roms/favourite.json').write_text(json.dumps(dict(
    label='W\n' * 400, rompath='/mnt/SDCARD/Roms/FC/' + first_rom, type=5)) + '\n')
SIZE.unlink(missing_ok=True)
for info in (None, 30):
    INFO.unlink(missing_ok=True)
    if info:
        INFO.write_text(str(info))
    subprocess.run([os.environ.get('MAINUI_TEST_EXE', str(BUILD / 'MainUI-dev')),
                    '--sd-root', str(SD), '--theme', str(ONION_THEME), '--input', 'ER4',
                    '--snapshot', str(OUT / 'favorite.bmp')], cwd=ROOT, check=True, timeout=20,
                   capture_output=True)
INFO.unlink(missing_ok=True)
(SD / 'Roms/favourite.json').unlink()
# A title long enough to take the panel, in a theme with a large title
# font, and a description without genre or rating: the title stops where a
# line of the description still shows at the larger sizes, and it pages.
# Without them the title is whole, as before.
BIG = OUT / 'big-title'
BIG.mkdir()
config = json.loads((ONION_THEME / 'config.json').read_text())
config['title']['size'] = 40
(BIG / 'config.json').write_text(json.dumps(config))
long_rom = '02 ' + titles[2] + '.nes'
(SD / 'Roms/FC/gamelist.xml').write_text(
    '<gameList><game><path>./' + long_rom + '</path>'
    '<desc>' + 'Words in a description line. ' * 40 + '</desc></game></gameList>')


def long_title(size=None, inputs='', info=None):
    SIZE.unlink(missing_ok=True)
    INFO.unlink(missing_ok=True)
    if size:
        SIZE.write_text(str(size))
    if info is not None:
        INFO.write_text(str(info))
    return details('DDR' + inputs, theme=BIG)


before = long_title()
for size, info in ((60, None), (None, 30)):
    image = long_title(size, info=info)
    assert long_title(size, '4', info).tobytes() != image.tobytes(), (size, info)
    assert image.crop((0, 420, 640, 480)).tobytes() == before.crop((0, 420, 640, 480)).tobytes()
(SD / '.tmp_update/config/.gameInfoAutoScroll').write_text('30000,20')
for size, info in ((60, None), (None, 30)):
    assert long_title(size, '4', info).tobytes() != long_title(size, info=info).tobytes()
(SD / '.tmp_update/config/.gameInfoAutoScroll').unlink()
# Without a description nothing is kept for it: the whole title, as before.
(SD / 'Roms/FC/gamelist.xml').write_text(
    '<gameList><game><path>./' + long_rom + '</path></game></gameList>')
TITLE = (274, 130, 634, 420)
assert long_title(60).crop(TITLE).tobytes() == long_title().crop(TITLE).tobytes()
assert long_title(None, info=30).crop(TITLE).tobytes() == long_title().crop(TITLE).tobytes()
(SD / 'Roms/FC/gamelist.xml').write_text(
    '<gameList><game><path>./' + first_rom + '</path>'
    '<genre>' + 'Platform, Action, Adventure and a genre long enough to wrap ' * 3 + '</genre>'
    '<rating>0.8</rating><desc>' + 'Words in a description line. ' * 40 + '</desc></game>'
    '</gameList>')
(SD / '.tmp_update/config/.gameInfoAutoScroll').write_text('30000,20')
assert sized(60, 'R4').tobytes() != sized(60).tobytes()
assert sized(None, 'R4', info=30).tobytes() != sized(None, info=30).tobytes()
shutil.rmtree(OUT)
print('Game Info title layouts and early page presses work with skipped draws')
