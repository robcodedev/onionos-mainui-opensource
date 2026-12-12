# SPDX-License-Identifier: GPL-3.0-only
"""Catalog tests use isolated generated ROMs; user additions to the demo are untouched."""
from pathlib import Path
import json
import subprocess
import tempfile
import sqlite3
from env import BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT=Path(__file__).resolve().parents[2]
sd=Path(tempfile.mkdtemp(prefix='catalog-check-',dir=BUILD))
for system,label,extensions in [('FC','NES','nes|zip'),('GB','Game Boy','gb'),('SFC','Super Nintendo','smc|sfc')]:
 emu=sd/'Emu'/system;emu.mkdir(parents=True)
 (emu/'config.json').write_text(json.dumps(dict(label=label,rompath=f'../../Roms/{system}',extlist=extensions,imgpath=f'../../Roms/{system}/Imgs')))
 (sd/'Roms'/system).mkdir(parents=True)
# Imgs and Manuals folders, in any case, are never listed as ROM folders.
for name in ['Adventure.nes','alpha.zip','Zebra.NES','ignored.txt','Imgs/cover.nes','Manuals/Guide.nes','Collections/Nested.nes','Collections/More/Deep.nes','Collections/manuals/Inner.nes']:
 p=sd/'Roms/FC'/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(b'')
# A folder is listed only with a ROM somewhere below it: Sets is (through
# Inner), the empty Empty and the game data folder Data (no nes or zip in it,
# as a ScummVM game's AUDIO or DRIVERS) are not.
for name in ['Sets/Inner/Game.nes','Data/readme.txt','Data/AUDIO/track.wav']:
 p=sd/'Roms/FC'/name;p.parent.mkdir(parents=True,exist_ok=True);p.write_bytes(b'')
(sd/'Roms/FC/Empty').mkdir()
subprocess.run([str(BUILD / "fixture-catalog"),str(sd)],cwd=ROOT,check=True,timeout=30)
db=sd/'Roms/FC/FC_cache6.db'
with sqlite3.connect(db) as c:
 assert c.execute('pragma integrity_check').fetchone()==('ok',)
 assert [r[1] for r in c.execute('pragma table_info(FC_roms)')]==['id','disp','path','imgpath','type','ppath','pinyin','cpinyin']
 assert c.execute("select count(*) from FC_roms where ppath='.'").fetchone()==(5,)
 assert c.execute("select count(*) from sqlite_master where name='mainui_rom_browse'").fetchone()==(1,)
 assert c.execute("select path from FC_roms where ppath='Collections/More'").fetchone()==('/mnt/SDCARD/Emu/FC/../../Roms/FC/Collections/More/Deep.nes',)
 assert c.execute("select count(*) from FC_roms where path like '%anuals%'").fetchone()==(0,)
 assert c.execute("select count(*) from FC_roms where path like '%/Empty' or path like '%/Data%'").fetchone()==(0,)
 assert c.execute("select disp,type from FC_roms where ppath='Sets'").fetchall()==[('Inner',1)]
print('Created cache schema, index, nested keys and integrity verified')

# Onion's ~ entries are listed with the games and not counted as games.
count_sd = Path(tempfile.mkdtemp(prefix='catalog-count-', dir=BUILD))
(count_sd / 'Emu/FC').mkdir(parents=True)
(count_sd / 'Roms/FC').mkdir(parents=True)
(count_sd / 'Emu/FC/config.json').write_text(json.dumps(dict(
    label='NES', rompath='../../Roms/FC', imgpath='../../Roms/FC/Imgs', extlist='nes|miyoocmd')))
for name in ('First.nes', 'Second.nes', '~Filter.miyoocmd', '~Refresh roms.miyoocmd',
             '~Import games.miyoocmd'):
    (count_sd / 'Roms/FC' / name).write_bytes(b'')
subprocess.run([str(BUILD / 'fixture-catalog'), str(count_sd), 'count'],
               cwd=ROOT, check=True, timeout=30)
print('Console game counts leave out the ~ entries')

xml_sd = Path(tempfile.mkdtemp(prefix='catalog-xml-record-', dir=BUILD))
(xml_sd / 'Emu/FC').mkdir(parents=True)
(xml_sd / 'Roms/FC').mkdir(parents=True)
(xml_sd / 'Emu/FC/config.json').write_text(json.dumps(dict(
    label='NES', rompath='../../Roms/FC', imgpath='../../Roms/FC/Imgs', extlist='nes')))
(xml_sd / 'Roms/FC/Actual.nes').write_bytes(b'')
(xml_sd / 'Roms/FC/miyoogamelist.xml').write_text(
    '<gameList><game><path>./Actual.nes</path><name>XML title</name>'
    '<image>./Other/cover.png</image></game></gameList>')
subprocess.run([str(BUILD / 'fixture-catalog'), str(xml_sd), 'xml'],
               cwd=ROOT, check=True, timeout=30)

# Absolute ROM/image prefixes are independent; neither is console-relative.
# Rebuild scanned rows for each prefix combination; cached identity is authoritative.
(xml_sd / 'Roms/FC/miyoogamelist.xml').unlink()
for mode, rompath, imgpath in (
    ('absolute-rom', '/mnt/SDCARD/Roms/FC', '../../Roms/FC/Imgs'),
    ('absolute-image', '../../Roms/FC', '/mnt/SDCARD/Roms/FC/Imgs'),
    ('absolute-both', '/mnt/SDCARD/Roms/FC', '/mnt/SDCARD/Roms/FC/Imgs'),
):
    (xml_sd / 'Emu/FC/config.json').write_text(json.dumps(dict(
        label='NES', rompath=rompath, imgpath=imgpath, extlist='nes')))
    (xml_sd / 'Roms/FC/FC_cache6.db').unlink()
    subprocess.run([str(BUILD / 'fixture-catalog'), str(xml_sd), mode],
                   cwd=ROOT, check=True, timeout=30)

# Search's results database is Search's own (see the fixture's search-owned
# mode): a deletion journal beside it stays, and its data folder's files are
# never listed in its place.
owned = Path(tempfile.mkdtemp(prefix='catalog-search-owned-', dir=BUILD))
(owned / 'Emu/SEARCH').mkdir(parents=True)
(owned / 'App/Search/data').mkdir(parents=True)
(owned / 'Emu/SEARCH/config.json').write_text(json.dumps(dict(
    label='Search', rompath='../../App/Search/data', imgpath='../../App/Search/data/Imgs',
    extlist='nes', launch='launch.sh')))
(owned / 'Emu/SEARCH/launch.sh').write_text('#!/bin/sh\n')
(owned / 'App/Search/data/Stray.nes').write_bytes(b'')
(owned / 'Emu/FC').mkdir(parents=True)
(owned / 'Roms/FC').mkdir(parents=True)
(owned / 'Emu/FC/config.json').write_text(json.dumps(dict(
    label='NES', rompath='../../Roms/FC', imgpath='../../Roms/FC/Imgs', extlist='nes')))
(owned / 'App/Search/data/data_cache6.db.delete.json').write_text('{}')
database = sqlite3.connect(owned / 'App/Search/data/data_cache6.db')
database.execute("CREATE TABLE 'data_roms' (id INTEGER PRIMARY KEY AUTOINCREMENT,disp TEXT "
                 "NOT NULL,path TEXT NOT NULL,imgpath TEXT NOT NULL,type INTEGER DEFAULT 0,"
                 "ppath TEXT NOT NULL,pinyin TEXT NOT NULL,cpinyin TEXT NOT NULL)")
database.execute("INSERT INTO data_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) VALUES "
                 "('Result','/mnt/SDCARD/Emu/FC/launch.sh:/mnt/SDCARD/Roms/FC/Result.nes','',0,"
                 "'.','','')")
database.commit()
database.close()
before = (owned / 'App/Search/data/data_cache6.db').read_bytes()
subprocess.run([str(BUILD / 'fixture-catalog'), str(owned), 'search-owned'],
               cwd=ROOT, check=True, timeout=30)
assert (owned / 'App/Search/data/data_cache6.db').read_bytes() == before
# Opened from the console list, a damaged or missing Search database still
# asks to run Search again, and is left as it is.
(owned / 'App/Search/data/data_cache6.db').write_bytes(b'not a database' * 100)
before = (owned / 'App/Search/data/data_cache6.db').read_bytes()
subprocess.run([str(BUILD / 'fixture-catalog'), str(owned), 'search-corrupt'],
               cwd=ROOT, check=True, timeout=30)
assert (owned / 'App/Search/data/data_cache6.db').read_bytes() == before
(owned / 'App/Search/data/data_cache6.db').unlink()
subprocess.run([str(BUILD / 'fixture-catalog'), str(owned), 'search-missing'],
               cwd=ROOT, check=True, timeout=30)
assert not (owned / 'App/Search/data/data_cache6.db').exists()

# "externalcache": 1: a console listing another program's database in
# Search's format, games from several consoles (see the fixture's external
# modes). MainUI reads it and never writes, scans or removes it.
collection = Path(tempfile.mkdtemp(prefix='catalog-external-', dir=BUILD))
for folder, config in (
        ('GBA', dict(label='Game Boy Advance', rompath='../../Roms/GBA',
                     imgpath='../../Roms/GBA/Imgs', extlist='gba')),
        ('GBA2', dict(label='GBA (alternative)', rompath='../../Roms/GBA',
                      imgpath='../../Roms/GBA/Imgs', extlist='gba')),
        ('SFC', dict(label='SNES', rompath='../../Roms/SFC', imgpath='../../Roms/SFC/Imgs',
                     extlist='sfc')),
        ('ZERO', dict(label='Zero', rompath='../../Roms/ZERO', extlist='zz', externalcache=0)),
        ('TEXT', dict(label='Text', rompath='../../Roms/TEXT', extlist='zz',
                      externalcache='1')),
        ('ALL', dict(label='All games', rompath='../../App/Games/Library',
                     imgpath='../../App/Games/Library/Imgs', launch='launch.sh',
                     externalcache=1))):
    (collection / 'Emu' / folder).mkdir(parents=True)
    (collection / 'Emu' / folder / 'config.json').write_text(json.dumps(config))
    (collection / 'Emu' / folder / 'launch.sh').write_text('#!/bin/sh\n')
for folder in ('GBA', 'SFC', 'ZERO', 'TEXT'):
    (collection / 'Roms' / folder).mkdir(parents=True)
library = collection / 'App/Games/Library'
library.mkdir(parents=True)
(library / 'Stray.gba').write_bytes(b'')
(library / 'Library_cache6.db.delete.json').write_text('{}')
database = sqlite3.connect(library / 'Library_cache6.db')
database.execute("CREATE TABLE 'Library_roms' (id INTEGER PRIMARY KEY AUTOINCREMENT,disp TEXT "
                 "NOT NULL,path TEXT NOT NULL,imgpath TEXT NOT NULL,type INTEGER DEFAULT 0,"
                 "ppath TEXT NOT NULL,pinyin TEXT NOT NULL,cpinyin TEXT NOT NULL)")
database.execute("CREATE INDEX browse ON 'Library_roms' (ppath,type DESC,disp COLLATE NOCASE)")
database.executemany(
    "INSERT INTO Library_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) "
    "VALUES (?,?,?,0,'.','','')",
    [('search', 'search', ''),
     ('Gamma', '/mnt/SDCARD/Emu/GBA/launch.sh:/mnt/SDCARD/Roms/GBA/Gamma.gba', ''),
     ('Beta', '/mnt/SDCARD/Emu/SFC/launch.sh:Beta.sfc', ''),
     ('Alpha', '/mnt/SDCARD/Emu/GBA/launch.sh:/mnt/SDCARD/Emu/GBA/../../Roms/GBA/Alpha.gba',
      '/mnt/SDCARD/Emu/GBA/../../Roms/GBA/Imgs/Alpha.png'),
     ('Gamma', '/mnt/SDCARD/Emu/GBA2/launch.sh:/mnt/SDCARD/Roms/GBA/Gamma.gba', ''),
     ('Lost', 'Lost.gba', '')])
database.commit()
database.close()


def library_files():
    return {entry.name: entry.read_bytes() for entry in library.iterdir()}


before = library_files()
subprocess.run([str(BUILD / 'fixture-catalog'), str(collection), 'external'],
               cwd=ROOT, check=True, timeout=30)
assert library_files() == before, "The collection's folder was changed"
(library / 'Library_cache6.db').write_bytes(b'not a database' * 100)
before = library_files()
subprocess.run([str(BUILD / 'fixture-catalog'), str(collection), 'external-corrupt'],
               cwd=ROOT, check=True, timeout=30)
assert library_files() == before, "A damaged collection was changed"
(library / 'Library_cache6.db').unlink()
before = library_files()
subprocess.run([str(BUILD / 'fixture-catalog'), str(collection), 'external-missing'],
               cwd=ROOT, check=True, timeout=30)
assert library_files() == before, "A missing collection was created"

# An empty or missing extlist lists every file with an extension (NOEXT is
# left out, as in stock), except the game lists, ROM list caches and deletion
# copies kept beside the ROMs, and hidden files.
for config in (dict(label='All', rompath='../../Roms/ALL', extlist=''),
               dict(label='All', rompath='../../Roms/ALL')):
    all_sd = Path(tempfile.mkdtemp(prefix='catalog-all-', dir=BUILD))
    (all_sd / 'Emu/ALL').mkdir(parents=True)
    (all_sd / 'Emu/ALL/config.json').write_text(json.dumps(config))
    for name in ('Game.bin', 'Pair.bin', 'Pair.cue', 'NOEXT', 'Disc/Track.iso', 'Data/readme.txt', 'gamelist.xml',
                 'Imgs/Game.png', 'Manuals/Game.pdf', '.hidden', 'Empty/.keep',
                 'Old_cache2.db', 'Game.bin.mainui-delete.0000000000000001'):
        file = all_sd / 'Roms/ALL' / name
        file.parent.mkdir(parents=True, exist_ok=True)
        file.write_bytes(b'')
    subprocess.run([str(BUILD / 'MainUI-dev'), '--sd-root', str(all_sd), '--theme', str(ONION_THEME),
                    '--refresh-caches', '--system', 'All', '--snapshot', str(all_sd / 'shot.bmp')],
                   cwd=ROOT, check=True, timeout=30, capture_output=True)
    with sqlite3.connect(all_sd / 'Roms/ALL/ALL_cache6.db') as c:
        rows = sorted(c.execute('select disp,type,ppath from ALL_roms'))
        pair = c.execute("select path from ALL_roms where disp='Pair'").fetchall()
    assert rows == [('Data', 1, '.'), ('Disc', 1, '.'), ('Game', 0, '.'), ('Pair', 0, '.'),
                    ('Track', 0, 'Disc'), ('readme', 0, 'Data')], (config, rows)
    assert len(pair) == 1 and pair[0][0].endswith('/Pair.cue'), pair
print('An empty or missing extlist lists every file with an extension but MainUI and Onion files')

# A .bin beside the .cue of the same name is hidden, as in stock, also when
# the extlist names bin; a lone .bin stays, and only a lowercase .bin is hidden.
cue_sd = Path(tempfile.mkdtemp(prefix='catalog-cue-', dir=BUILD))
(cue_sd / 'Emu/PS').mkdir(parents=True)
(cue_sd / 'Emu/PS/config.json').write_text(json.dumps(dict(
    label='PlayStation', rompath='../../Roms/PS', extlist='bin|cue')))
for name in ('Disc.bin', 'Disc.cue', 'Lone.bin', 'Upper.BIN', 'Upper.cue', 'Set/Inner.bin',
             'Set/Inner.cue', 'Other/Inner.bin'):
    file = cue_sd / 'Roms/PS' / name
    file.parent.mkdir(parents=True, exist_ok=True)
    file.write_bytes(b'')
# A folder or a link named like the .cue is no .cue: the .bin stays listed.
(cue_sd / 'Roms/PS/Folder.bin').write_bytes(b'')
(cue_sd / 'Roms/PS/Folder.cue').mkdir()
(cue_sd / 'Roms/PS/Link.bin').write_bytes(b'')
(cue_sd / 'Roms/PS/Link.cue').symlink_to('Disc.cue')
subprocess.run([str(BUILD / 'MainUI-dev'), '--sd-root', str(cue_sd), '--theme', str(ONION_THEME),
                '--refresh-caches', '--system', 'PlayStation', '--snapshot', str(cue_sd / 'shot.bmp')],
               cwd=ROOT, check=True, timeout=30, capture_output=True)
with sqlite3.connect(cue_sd / 'Roms/PS/PS_cache6.db') as c:
    files = sorted(path.rsplit('/Roms/PS/', 1)[1]
                   for (path,) in c.execute('select path from PS_roms where type=0'))
assert files == ['Disc.cue', 'Folder.bin', 'Link.bin', 'Lone.bin', 'Other/Inner.bin',
                 'Set/Inner.cue', 'Upper.BIN', 'Upper.cue'], files
# Unlike stock, a .bin stays listed when the extlist does not list the .cue:
# with extlist "bin" stock would list neither file.
(cue_sd / 'Emu/PS/config.json').write_text(json.dumps(dict(
    label='PlayStation', rompath='../../Roms/PS', extlist='bin')))
(cue_sd / 'Roms/PS/PS_cache6.db').unlink()
subprocess.run([str(BUILD / 'MainUI-dev'), '--sd-root', str(cue_sd), '--theme', str(ONION_THEME),
                '--refresh-caches', '--system', 'PlayStation', '--snapshot', str(cue_sd / 'shot.bmp')],
               cwd=ROOT, check=True, timeout=30, capture_output=True)
with sqlite3.connect(cue_sd / 'Roms/PS/PS_cache6.db') as c:
    files = sorted(path.rsplit('/Roms/PS/', 1)[1]
                   for (path,) in c.execute('select path from PS_roms where type=0'))
assert files == ['Disc.bin', 'Folder.bin', 'Link.bin', 'Lone.bin', 'Other/Inner.bin',
                 'Set/Inner.bin', 'Upper.BIN'], files
print('A .bin beside its listed .cue is hidden; a lone .bin, or one whose .cue is not listed, '
      'or one beside a folder or link named .cue, stays')
