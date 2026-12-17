# SPDX-License-Identifier: GPL-3.0-only
import os
#!/usr/bin/env python3
"""Generate cache fixtures in build/ and verify compiled C plus actual SDL paging.
All ROMs are empty filename fixtures. Valid/unsupported caches remain byte-identical.
"""
from contextlib import closing
import hashlib
import json
from pathlib import Path
import shutil
import sqlite3
import subprocess
from env import unlink_if_exists, BUILD, ONION_THEME, require_onion_theme  # noqa: E402

require_onion_theme()
ROOT = Path(__file__).resolve().parents[2]
BASE = BUILD / "cache-fixtures"
SYSTEM = "Odd'System"
TABLE = SYSTEM + '_roms'
def quoted(name):
    return '"' + name.replace('"', '""') + '"' 
def make(name, rows=(), corrupt=False, wrong=False, wal=False, index=True):
    sd = BASE / name
    emu = sd / 'Emu/FC'
    rom = sd / 'Roms' / SYSTEM
    emu.mkdir(parents=True, exist_ok=True)
    rom.mkdir(parents=True, exist_ok=True)
    (emu/'config.json').write_text(json.dumps(dict(label='Cache test', rompath=f'../../Roms/{SYSTEM}',
                                                 imgpath=f'../../Roms/{SYSTEM}/Imgs', extlist='nes')))
    (rom/'fallback.nes').write_bytes(b'')
    db = rom / (SYSTEM + '_cache6.db')
    if db.exists():
        # Exact generated fixture file, never an SD-card input.
        db.unlink()
    if corrupt:
        db.write_bytes(b'not a database')
        return sd, db
    with sqlite3.connect(db) as conn:
        if wrong:
            conn.execute('CREATE TABLE unrelated (x)')
        else:
            schema = '(id INTEGER PRIMARY KEY, disp TEXT NOT NULL, path TEXT NOT NULL, imgpath TEXT NOT NULL, type INTEGER DEFAULT 0, ppath TEXT NOT NULL, pinyin TEXT NOT NULL, cpinyin TEXT NOT NULL)'
            conn.execute(f'CREATE TABLE {quoted(TABLE)} {schema}')
            conn.executemany(f'INSERT INTO {quoted(TABLE)} VALUES (?,?,?,?,?,?,?,?)', rows)
            if index:
                conn.execute(f'CREATE INDEX browse ON {quoted(TABLE)} (ppath,type DESC,disp COLLATE NOCASE)')
            quoted_table = quoted('quoted"table')
            conn.execute(f'CREATE TABLE {quoted_table} {schema}')
            conn.execute('INSERT INTO "quoted""table" VALUES (1,\'Quoted identifier\',\'./q.nes\',\'\',0,\'.\',\'\',\'\')')
    conn.close()
    if wal:
        connection = sqlite3.connect(db)
        connection.execute('PRAGMA journal_mode=WAL')
        connection.close()
    return sd, db
def row(i, label, path, kind=0, parent='.', art=''):
    return (i,label,path,art,kind,parent,'','')
def run(scenario, name, rows=(), **kwargs):
    sd, db = make(name, rows, **kwargs)
    before = hashlib.sha256(db.read_bytes()).digest()
    files = sorted(p.relative_to(sd).as_posix() for p in sd.rglob('*') if p.is_file())
    subprocess.run([str(BUILD / "fixture-cache"), str(sd), scenario], check=True, cwd=ROOT, timeout=30)
    if scenario == "repaired":
        assert hashlib.sha256(db.read_bytes()).digest() != before
        with sqlite3.connect(db) as connection:
            assert connection.execute("pragma integrity_check").fetchone() == ("ok",)
        repaired = db.read_bytes()
        subprocess.run([str(BUILD / "fixture-cache"), str(sd), scenario], check=True, cwd=ROOT, timeout=30)
        assert db.read_bytes() == repaired
    else:
        assert hashlib.sha256(db.read_bytes()).digest() == before
    after_files = {p.relative_to(sd).as_posix() for p in sd.rglob('*') if p.is_file()}
    expected_files = set(files)

    assert expected_files == after_files
    return sd
large = [row(1,'Collections',"./Sets/O'Brien",1),row(2,'Empty','./Empty',1)]
large += [row(i+3,f'Game {i:05d}',f'./raw{i}.nes') for i in range(13000)]
large += [row(14000,'A proper cached title',f"/mnt/SDCARD/Roms/{SYSTEM}/Sets/O'Brien/raw.nes",0,"./Sets/O'Brien",f'/mnt/SDCARD/Roms/{SYSTEM}/Imgs/cover.png')]
sd = run('large','large',large)
run('empty','empty')
run('repaired','corrupt',corrupt=True)
run('repaired','wrong-schema',wrong=True)
run('fallback', 'wal', wal=True)
# A first page with a row the reader rejects is damaged content: the cache is
# rebuilt once and read again, as when it does not open.
run('repaired','invalid-row',[row(1,'Invalid','./x.nes',9)])
run('repaired','nul-row',[row(1,'bad\0label','./x.nes')])
run('repaired','long-row',[row(1,'x'*4096,'./x.nes')])
# So is a folder row outside the console's ROM folder.
run('repaired','outside-folder',[row(1,'Elsewhere','/mnt/SDCARD/Roms/Other/Set',1)])
# A console scanned as the last step of recovering a page is scanned for that
# visit only: the next entry reads its cache again.
run('scan-once','scan-once',[row(1,'Cached','./fallback.nes')])
run('bad-later','bad-later',[row(i+1,f'Game {i:03d}','./x.nes' if i<69 else '') for i in range(70)])
run('sort','sort',[row(i+1,label,f'./{i}.nes') for i,label in enumerate(['alpha','ALPHA','beta','Zebra'])])
# A folder's games in the footer: those in it and every folder within it, not
# folders nor ~ entries, duplicates each counted, by the key the folder's
# page opens with (a stock absolute folder's relative one), with and without
# the browse index. Folders whose keys merely start the same (Nintendo64,
# Nintendo-Europe, Nintendo0), or differ in case, are not within; quotes,
# UTF-8 and wildcard characters in keys are only characters.
QUOTED = "Q'uo \"te\" Ünï"
counts = [row(1,'Nintendo','./Nintendo',1), row(2,'Only folders','./Only',1),
          row(3,'Empty','./Empty',1), row(4,QUOTED,f'./{QUOTED}',1),
          row(5,'Stock',f'/mnt/SDCARD/Roms/{SYSTEM}/Stock',1), row(6,'Root game','./r.nes'),
          row(7,'Game A','./Nintendo/a.nes',0,'./Nintendo'),
          row(8,'Game A','./Nintendo/a2.nes',0,'./Nintendo'),
          row(9,'Game B','./Nintendo/b.nes',0,'./Nintendo'),
          row(10,'~Filter','./Nintendo/~Filter',0,'./Nintendo'),
          row(11,'Japan','./Nintendo/Japan',1,'./Nintendo'),
          row(12,'Game C','./Nintendo/Japan/c.nes',0,'./Nintendo/Japan'),
          row(13,'Game D','./Nintendo/Japan/d.nes',0,'./Nintendo/Japan'),
          row(14,'Sub','./Only/Sub',1,'./Only'),
          row(15,'Game E','./Only/Sub/e.nes',0,'./Only/Sub'),
          row(16,'Game F',f'./{QUOTED}/f.nes',0,f'./{QUOTED}'),
          row(17,'Game G',f'/mnt/SDCARD/Roms/{SYSTEM}/Stock/g.nes',0,'Stock'),
          row(18,'Game H',f'/mnt/SDCARD/Roms/{SYSTEM}/Stock/h.nes',0,'Stock'),
          row(19,'RPG','./Nintendo/Japan/RPG',1,'./Nintendo/Japan'),
          row(20,'Game I','./Nintendo/Japan/RPG/i.nes',0,'./Nintendo/Japan/RPG'),
          row(21,'~Nested','./Nintendo/Japan/~n',0,'./Nintendo/Japan'),
          row(22,'Nintendo64','./Nintendo64',1), row(23,'Game J','./Nintendo64/j.nes',0,'./Nintendo64'),
          row(24,'Nintendo-Europe','./Nintendo-Europe',1),
          row(25,'Game K','./Nintendo-Europe/k.nes',0,'./Nintendo-Europe'),
          row(26,'Nintendo0','./Nintendo0',1), row(27,'Game L','./Nintendo0/l.nes',0,'./Nintendo0'),
          row(28,'nintendo','./nintendo',1), row(29,'Game M','./nintendo/m.nes',0,'./nintendo'),
          row(30,'W*l?d [x]','./W*l?d [x]',1), row(31,'Inner','./W*l?d [x]/Inner',1,'./W*l?d [x]'),
          row(32,'Game N','./W*l?d [x]/Inner/n.nes',0,'./W*l?d [x]/Inner'),
          row(33,'Stock sub',f'/mnt/SDCARD/Roms/{SYSTEM}/Stock/Sub',1,'Stock'),
          row(34,'Game O',f'/mnt/SDCARD/Roms/{SYSTEM}/Stock/Sub/o.nes',0,'Stock/Sub')]
run('folder-counts','folder-counts',counts)
run('folder-counts','folder-counts-unindexed',counts,index=False)
# The standalone Carousel count reader refuses WAL before SQLite can create
# sidecars, and interrupts a recursive view rather than freezing the UI.
guarded = BASE / 'guarded.db'
for stale in ('guarded.db', 'guarded.db-wal', 'guarded.db-shm'):
    (BASE / stale).unlink(missing_ok=True)
with sqlite3.connect(guarded) as conn:
    conn.execute("CREATE VIEW endless AS WITH RECURSIVE n(x) AS "
                 "(SELECT 1 UNION ALL SELECT x+1 FROM n) SELECT x FROM n")
subprocess.run([str(BUILD / 'fixture-cache'), str(guarded), 'bounded-reader'], check=True,
               cwd=ROOT, timeout=10)
with sqlite3.connect(guarded) as conn:
    conn.execute('PRAGMA journal_mode=WAL')
subprocess.run([str(BUILD / 'fixture-cache'), str(guarded), 'wal-reader'], check=True,
               cwd=ROOT, timeout=10)
assert not (BASE / 'guarded.db-shm').exists()

# Real SDL rendering exercises the former fixed-size list boundary and cross-window navigation.
ui = BUILD / "MainUI-dev"
theme = ONION_THEME
def capture(name, actions=''):
    unlink_if_exists((sd / "appconfigs/romwinidx.json"))
    out = BASE/(name+'.bmp')
    command = [str(ui),'--sd-root',str(sd),'--theme',str(theme),'--system','Cache test','--snapshot',str(out)]
    if actions:
        command += ['--input', actions]
    subprocess.run(command, check=True, cwd=ROOT, timeout=30)
    return out.read_bytes()
first = capture('first')
assert capture('folder-return','EB') == first
assert capture('last','U') != first
assert capture('last-return','UD') == first
assert capture('window-boundary','D'*65) != first
# A cache page that cannot be read is recovered in the background, keeping the
# selected row and window: reload, then rebuild the cache, then scan the folder.
# Each SD holds 80 real ROMs whose cache MainUI built; row 69 is then damaged.
RECOVERY = BASE / 'recovery'
def recovery_sd(name, cache=True, xml=None):
    sd = RECOVERY / name
    for directory in ('Emu/REC', 'Roms/REC'):
        (sd / directory).mkdir(parents=True)
    (sd / 'Emu/REC/config.json').write_text(json.dumps(dict(
        label='Recovery', rompath='../../Roms/REC', launch='launch.sh', extlist='nes')))
    for i in range(80):
        (sd / f'Roms/REC/Game {i:03}.nes').write_bytes(b'rom')
    if cache:
        recovery_run(sd, 'build', '')
        with closing(sqlite3.connect(sd / 'Roms/REC/REC_cache6.db')) as conn, conn:
            conn.execute("UPDATE REC_roms SET path='' WHERE disp='Game 069'")
    if xml is not None:
        (sd / 'Roms/REC/miyoogamelist.xml').write_text(xml)
    return sd
def recovery_run(sd, name, actions, env=None):
    unlink_if_exists(sd / 'appconfigs/romwinidx.json')
    out = RECOVERY / f'{sd.name}-{name}.bmp'
    command = [str(ui), '--sd-root', str(sd), '--theme', str(theme), '--system', 'Recovery',
               '--snapshot', str(out)] + (['--input', actions] if actions else [])
    result = subprocess.run(command, cwd=ROOT, timeout=30, capture_output=True, text=True,
                            env=env)
    assert result.returncode == 0, (name, result.returncode, result.stderr[-400:])
    # No unreadable-page error escapes recovery; a message it leaves on
    # screen is logged as [message], which is expected.
    assert not any('cannot be read' in line for line in result.stderr.splitlines()
                   if not line.startswith('[message] ')), result.stderr[-400:]
    steps = [line.split(': ', 1)[1] for line in result.stderr.splitlines()
             if line.startswith('Recovering an unreadable list page')]
    return steps, out.read_bytes()
shutil.rmtree(RECOVERY, ignore_errors=True)
# The rebuilt cache reads: same row and window as the clean list, no message.
sd = recovery_sd('rebuild')
steps, recovered = recovery_run(sd, 'recovered', 'U')
assert steps == ['reloading', 'rebuilding the cache'], steps
assert recovery_run(sd, 'clean', 'U') == ([], recovered)
# The rebuild fails (another build's reservation is in the way): the folder
# is scanned for this visit, still at the same row, and the damaged cache
# is left as it was.
sd = recovery_sd('scan')
(sd / 'Roms/REC/REC_cache6.db.building').write_text('foreign')
cache = (sd / 'Roms/REC/REC_cache6.db').read_bytes()
steps, scanned = recovery_run(sd, 'scanned', 'U')
assert steps == ['reloading', 'rebuilding the cache', 'scanning the folder'], steps
assert (sd / 'Roms/REC/REC_cache6.db').read_bytes() == cache
blocked = recovery_sd('blocked', cache=False)
(blocked / 'Roms/REC/REC_cache6.db.building').write_text('foreign')
assert recovery_run(blocked, 'blocked', 'U')[1] == scanned
# Within that visit, opening a folder (a background job that rebuilds the
# catalog from a snapshot) keeps scanning: a folder made after the cache was
# built opens with its files, as in a console that has no cache at all, and
# the damaged cache is still left as it was.
def with_extra(target):
    (target / 'Roms/REC/Extra').mkdir()
    (target / 'Roms/REC/Extra/Extra game.nes').write_bytes(b'rom')
    (target / 'Roms/REC/REC_cache6.db.building').write_text('foreign')
    return target
sd = with_extra(recovery_sd('scan-folder'))
cache = (sd / 'Roms/REC/REC_cache6.db').read_bytes()
reference = recovery_run(with_extra(recovery_sd('scan-folder-plain', cache=False)), 'extra', 'E')[1]
# Recovery keeps the row number, which the scanned list's leading Extra
# folder shifts to the last game but one: two Downs wrap to Extra.
steps, opened = recovery_run(sd, 'extra', 'UDDE')
assert steps == ['reloading', 'rebuilding the cache', 'scanning the folder'], steps
assert opened == reference
assert (sd / 'Roms/REC/REC_cache6.db').read_bytes() == cache
# A gamelist with no usable <gameList> does not stop the rebuild: the cache
# is rebuilt from the ROM files.
plain = recovery_sd('plain', cache=False)
clean = recovery_run(plain, 'plain', 'U')[1]
sd = recovery_sd('unusable-xml', xml='<gameList><game><path>broken')
steps, rebuilt = recovery_run(sd, 'rebuilt', 'U')
assert steps == ['reloading', 'rebuilding the cache'], steps
assert rebuilt == clean
# A failure that is not damaged content (here SQLITE_IOERR for every later
# page) never replaces the cache: reload, then scan, at the same row.
sd = recovery_sd('io-error', cache=True)
with closing(sqlite3.connect(sd / 'Roms/REC/REC_cache6.db')) as conn, conn:
    conn.execute("UPDATE REC_roms SET path='./Game 069.nes' WHERE disp='Game 069'")
cache = (sd / 'Roms/REC/REC_cache6.db').read_bytes()
libraries = subprocess.run(['ldd', str(ui)], check=True, capture_output=True, text=True)
asan = next((line.split('=>', 1)[1].split()[0] for line in libraries.stdout.splitlines()
             if 'libasan.so' in line), '')
io_env = dict(os.environ, LD_PRELOAD=' '.join(filter(
    None, (asan, os.environ.get('LD_PRELOAD'), str(BUILD / 'sqlite-ioerr.so')))))
steps, scanned = recovery_run(sd, 'scanned', 'U', io_env)
assert steps == ['reloading', 'scanning the folder'], steps
assert (sd / 'Roms/REC/REC_cache6.db').read_bytes() == cache
assert recovery_run(plain, 'plain-io', 'U')[1] == scanned
# An unfinished ROM deletion (here a journal that cannot be read beside a
# staged ROM, so it cannot be recovered) is never set aside by this automatic
# recovery: the rebuild only tries to recover it, no scan bypasses it, and the
# list is left with a message. Refresh roms, asked for, may still abandon it.
sd = recovery_sd('pending-delete')
journal = sd / 'Roms/REC/REC_cache6.db.delete.json'
journal.write_text('{')
staged = sd / 'Roms/REC/Game 001.nes.mainui-delete'
staged.write_bytes(b'rom')
cache = (sd / 'Roms/REC/REC_cache6.db').read_bytes()
steps, left = recovery_run(sd, 'pending', 'U')
assert steps == ['reloading', 'rebuilding the cache'], steps
assert journal.read_text() == '{'
assert (sd / 'Roms/REC/REC_cache6.db').read_bytes() == cache
assert left != recovery_run(sd, 'pending-list', '')[1]  # left the list
assert journal.read_text() == '{' and staged.exists()
# Back (C cancels the running step) leaves the list; it reopens at its top.
sd = recovery_sd('cancel')
steps, cancelled = recovery_run(sd, 'cancelled', 'UC')
assert steps == ['reloading'], steps
assert recovery_run(sd, 'grid', 'B')[1] == cancelled
assert recovery_run(sd, 'reopened', 'UCE')[1] == recovery_run(sd, 'top', '')[1]
print('Cache checks passed: 10 C scenarios, 13002-row paging, 5 SDL captures, page recovery, unchanged input databases')
