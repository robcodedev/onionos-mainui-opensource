# SPDX-License-Identifier: GPL-3.0-only
"""MainUI --rebuild-cache rebuilds ROM list caches for another program, such
as EmulationStation, without a screen: --system Emu/FC or RApp/FBNEO, more
than one, or --all. The caches are those MainUI builds itself, with its
writer, lock and publication; consoles sharing a ROM folder are built once,
and never over a collection's database or differently set aliases. One JSON
line a cache on stdout, diagnostics on stderr; exit 0 all rebuilt, 1 a
failure, 2 invalid arguments with nothing written, 3 busy. Pending deletions
and SQLite's own files are left alone, a missing ROM folder keeps the old
cache, and nothing else on the card changes."""
import fcntl
import hashlib
import json
import os
from pathlib import Path
import shutil
import signal
import sqlite3
import subprocess
import tempfile
from env import BUILD

ROOT = Path(__file__).resolve().parents[2]
OUT = Path(tempfile.mkdtemp(prefix="rebuild-cache-", dir=BUILD))
SD = OUT / "sd"
EXE = os.environ.get("MAINUI_TEST_EXE", str(BUILD / "MainUI-dev"))


def console(folder, rompath, extlist="nes", **more):
    (SD / folder).mkdir(parents=True, exist_ok=True)
    config = dict(label=folder.split("/")[-1], rompath=rompath, imgpath=rompath + "/Imgs",
                  launch="launch.sh", extlist=extlist, **more)
    (SD / folder / "config.json").write_text(json.dumps(config))


def files(folder, names):
    for name in names:
        (SD / folder / name).parent.mkdir(parents=True, exist_ok=True)
        (SD / folder / name).write_bytes(b"rom")


def rebuild(*args, env=None):
    result = subprocess.run([EXE, "--rebuild-cache", "--sd-root", str(SD), *args], cwd=ROOT,
                            capture_output=True, text=True, timeout=120, env=env)
    lines = [json.loads(line) for line in result.stdout.splitlines()]
    return result.returncode, lines, result.stderr


def rebuild_bound(source, target, *args):
    """rebuild() with folder source also at target, as Roms/COLL is also
    Roms/coll on FAT: a bind mount in a namespace of its own. None where
    such namespaces are not allowed."""
    if subprocess.run(["unshare", "-rm", "true"], capture_output=True).returncode:
        return None
    target.mkdir()
    try:
        result = subprocess.run(
            ["unshare", "-rm", "sh", "-c", 'mount --bind "$1" "$2" && shift 2 && exec "$@"', "sh",
             str(source), str(target), EXE, "--rebuild-cache", "--sd-root", str(SD), *args],
            cwd=ROOT, capture_output=True, text=True, timeout=120)
    finally:
        target.rmdir()
    return result.returncode, [json.loads(line) for line in result.stdout.splitlines()]


def rows(cache, table):
    with sqlite3.connect(cache) as db:
        data = db.execute(f'SELECT disp,path,imgpath,type,ppath FROM "{table}" ORDER BY id').fetchall()
        indexes = sorted(row[0] for row in db.execute(
            "SELECT name FROM sqlite_master WHERE type='index' AND name LIKE 'mainui%'"))
    db.close()
    return data, indexes


def tree():
    """Every file on the card but the caches: what must not change."""
    return {str(p.relative_to(SD)): p.read_bytes() for p in SD.rglob("*")
            if p.is_file() and "_cache6.db" not in p.name}


console("Emu/FC", "../../Roms/FC")
files("Roms/FC", ["Alpha.nes", "beta.nes", "Sub/Gamma.nes", "Sub/Deep/Delta.nes", "notes.txt"])
console("Emu/GB", "../../Roms/GB", extlist="gb", flatlist=1)
files("Roms/GB", ["One.gb", "Two/Three.gb"])
console("RApp/FBNEO", "../../Roms/ARCADE", extlist="zip")
files("Roms/ARCADE", ["Game.zip"])
FC, GB, ARCADE = (SD / "Roms/FC/FC_cache6.db", SD / "Roms/GB/GB_cache6.db",
                  SD / "Roms/ARCADE/ARCADE_cache6.db")
(SD / ".tmp_update/config").mkdir(parents=True)
for name in ("Roms/recentlist.json", "Roms/favourite.json"):
    (SD / name).write_text("")
before = tree()

# The caches MainUI builds itself, as it opens each console: the reference
# (FBNEO's, as a Games console on the same folder, opened the same way).
console("Emu/ARC", "../../Roms/ARCADE", extlist="zip")
reference = {}
for label, cache, table in (("FC", FC, "FC_roms"), ("GB", GB, "GB_roms"),
                            ("ARC", ARCADE, "ARCADE_roms")):
    subprocess.run([str(BUILD / "fixture-catalog"), str(SD), "rows:" + label], cwd=ROOT,
                   check=True, capture_output=True, timeout=60)
    reference[label] = rows(cache, table)
    cache.unlink()
shutil.rmtree(SD / "Emu/ARC")

# One console: one line, its rows the same as MainUI's.
code, lines, errors = rebuild("--system", "Emu/FC")
assert code == 0 and lines == [{"system": "Emu/FC", "systems": ["Emu/FC"],
                                "destination": "Roms/FC/FC_cache6.db", "status": "ok",
                                "rows": 6}], (code, lines, errors)
assert rows(FC, "FC_roms") == reference["FC"]
assert not GB.exists() and not ARCADE.exists()
# Repeated, Games and Expert together, and --all: one line a cache; a flat
# console's index as MainUI builds it.
code, lines, _ = rebuild("--system", "Emu/GB", "--system", "RApp/FBNEO", "--system", "Emu/GB")
assert code == 0 and [line["system"] for line in lines] == ["Emu/GB", "RApp/FBNEO"], lines
assert rows(GB, "GB_roms") == reference["GB"]
# FBNEO's stored paths start from its own folder, as a Refresh roms writes.
arcade, indexes = rows(ARCADE, "ARCADE_roms")
assert ([tuple(str(v).replace("/RApp/FBNEO/", "/Emu/ARC/") if isinstance(v, str) else v
               for v in row) for row in arcade], indexes) == (reference["ARC"][0],
                                                              reference["ARC"][1])
code, lines, _ = rebuild("--all")
assert code == 0 and [line["destination"] for line in lines] == [
    "Roms/FC/FC_cache6.db", "Roms/GB/GB_cache6.db", "Roms/ARCADE/ARCADE_cache6.db"], lines
assert all(line["status"] == "ok" for line in lines)
# "flatlist" as config.json says now, read with the consoles each run: the
# flat index comes and goes with it.
console("Emu/GB", "../../Roms/GB", extlist="gb")
assert rebuild("--system", "Emu/GB")[0] == 0
assert "mainui_rom_flat" not in rows(GB, "GB_roms")[1]
console("Emu/GB", "../../Roms/GB", extlist="gb", flatlist=1)
assert rebuild("--system", "Emu/GB")[0] == 0 and rows(GB, "GB_roms") == reference["GB"]
# Sorting by case, as the card's setting says.
(SD / ".tmp_update/config/.romListCaseSensitiveSort").write_text("")
subprocess.run([str(BUILD / "fixture-catalog"), str(SD), "rows:FC"], cwd=ROOT, check=True,
               capture_output=True, timeout=60)
FC.unlink()
code, _, _ = rebuild("--system", "Emu/FC")
assert code == 0
(SD / ".tmp_update/config/.romListCaseSensitiveSort").unlink()
# A gamelist, as MainUI imports it.
(SD / "Roms/FC/miyoogamelist.xml").write_text(
    "<?xml version=\"1.0\"?>\n<gameList>\n<game><path>./Sub/Gamma.nes</path>"
    "<name>Custom Gamma</name><image>./Imgs/g.png</image></game>\n</gameList>\n")
code, lines, _ = rebuild("--system", "Emu/FC")
xml_rows = rows(FC, "FC_roms")
FC.unlink()
subprocess.run([str(BUILD / "fixture-catalog"), str(SD), "rows:FC"], cwd=ROOT, check=True,
               capture_output=True, timeout=60)
assert code == 0 and xml_rows == rows(FC, "FC_roms") and lines[0]["rows"] == len(xml_rows[0])
(SD / "Roms/FC/miyoogamelist.xml").unlink()
assert {k: v for k, v in tree().items() if k in before} == before

# Invalid: nothing written, exit 2, no line.
stamp = {p: p.stat().st_mtime_ns for p in (FC, GB, ARCADE)}
for args in (("--system", "Emu/NONE"), ("--system", "../Roms"), ("--system", "Emu/FC/x"),
             ("--system", "/abs"), ("--system", "Emu/.."), ("--all", "--system", "Emu/FC"), (),
             ("--system",), ("--bogus",), ("--system", "Emu/FC", "--snapshot", "x")):
    code, lines, errors = rebuild(*args)
    assert code == 2 and lines == [] and errors, (args, code, lines)
assert {p: p.stat().st_mtime_ns for p in (FC, GB, ARCADE)} == stamp
# A game collection (externalcache), Search's and a standalone launcher are
# not MainUI's to build: exit 2.
console("Emu/COLL", "../../Roms/COLL", externalcache=1)
files("Roms/COLL", ["x.nes"])
(SD / "RApp/TOOL").mkdir(parents=True)
(SD / "RApp/TOOL/config.json").write_text(json.dumps(dict(
    label="Tool", launch="launch.sh", description="A standalone tool.")))
for system in ("Emu/COLL", "RApp/TOOL"):
    code, lines, _ = rebuild("--system", system)
    assert code == 2 and lines == [], system
assert not (SD / "Roms/COLL/COLL_cache6.db").exists()
# A collection sharing a console's ROM folder: never built over by --all.
console("Emu/SHARE", "../../Roms/COLL")
code, lines, _ = rebuild("--all")
share = [line for line in lines if line["destination"] == "Roms/COLL/COLL_cache6.db"]
assert code == 1 and share and share[0]["status"] == "error", lines
assert not (SD / "Roms/COLL/COLL_cache6.db").exists()
# Hidden, the collection still owns its database: a console on its folder
# never builds over it, named or with --all.
COLL = SD / "Roms/COLL/COLL_cache6.db"
COLL.write_bytes(b"collection")
console("Emu/COLL", "../../Roms/COLL", externalcache=1, hide=1)
for args in (("--system", "Emu/SHARE"), ("--all",)):
    code, lines, _ = rebuild(*args)
    share = [line for line in lines if line["destination"] == "Roms/COLL/COLL_cache6.db"]
    assert code == 1 and share and share[0]["status"] == "error", (args, lines)
    assert COLL.read_bytes() == b"collection", args
# Its config unreadable (a folder in its place here, as a read error), or
# any other: no cache is built, as it may be a collection's; the line
# names the file.
(SD / "Emu/COLL/config.json").rename(OUT / "COLL-config.json")
(SD / "Emu/COLL/config.json").mkdir()
for args in (("--system", "Emu/SHARE"), ("--all",)):
    code, lines, _ = rebuild(*args)
    assert code == 1 and lines and all(line["status"] == "error" and
                                       line["error"] == "Cannot read Emu/COLL/config.json"
                                       for line in lines), (args, lines)
    assert COLL.read_bytes() == b"collection", args
(SD / "Emu/COLL/config.json").rmdir()
(OUT / "COLL-config.json").rename(SD / "Emu/COLL/config.json")
(SD / "Emu/JUNK").mkdir()
(SD / "Emu/JUNK/config.json").write_text("{")
saved = FC.read_bytes()
code, lines, _ = rebuild("--system", "Emu/FC")
assert code == 1 and lines[0]["error"] == "Cannot read Emu/JUNK/config.json", lines
assert FC.read_bytes() == saved
shutil.rmtree(SD / "Emu/JUNK")
# The same folder under another name, as Roms/coll is Roms/COLL on FAT:
# the collection's still, visible or hidden.
console("Emu/SHARE", "../../Roms/coll")
for hide in (0, 1):
    console("Emu/COLL", "../../Roms/COLL", externalcache=1, hide=hide)
    bound = rebuild_bound(SD / "Roms/COLL", SD / "Roms/coll", "--system", "Emu/SHARE")
    if bound is None:
        print("skipped the second spelling: no user namespaces here")
        break
    assert bound[0] == 1 and bound[1][0]["status"] == "error", (hide, bound)
    assert COLL.read_bytes() == b"collection" and not (SD / "Roms/COLL/coll_cache6.db").exists()
shutil.rmtree(SD / "Emu/SHARE")
shutil.rmtree(SD / "Emu/COLL")
shutil.rmtree(SD / "Roms/COLL")
shutil.rmtree(SD / "RApp/TOOL")
# Two consoles on one ROM folder set alike: built once, both named; set
# otherwise: an error, the cache as it was.
console("Emu/FC2", "../../Roms/FC")
code, lines, _ = rebuild("--system", "Emu/FC2")
assert code == 0 and lines[0]["system"] == "Emu/FC2" and lines[0]["systems"] == [
    "Emu/FC", "Emu/FC2"], lines
# Built with the console named, whose folder its relative paths start
# from, so they stay usable when the other is removed.
paths = [row[1] for row in rows(FC, "FC_roms")[0] if row[3] == 0]
assert paths and all("/Emu/FC2/../../Roms/FC/" in path for path in paths), paths
code, lines, _ = rebuild("--system", "Emu/FC")
paths = [row[1] for row in rows(FC, "FC_roms")[0] if row[3] == 0]
assert code == 0 and lines[0]["system"] == "Emu/FC" and all(
    "/Emu/FC/../../Roms/FC/" in path for path in paths), (lines, paths)
code, lines, _ = rebuild("--all")
assert code == 0 and len([l for l in lines if l["destination"].startswith("Roms/FC/")]) == 1
console("Emu/FC2", "../../Roms/FC", extlist="nes|fds")
saved = FC.read_bytes()
code, lines, _ = rebuild("--system", "Emu/FC")
assert code == 1 and lines[0]["status"] == "error" and FC.read_bytes() == saved, lines
shutil.rmtree(SD / "Emu/FC2")
# Its folder spelled otherwise, as Roms/fc on FAT: one cache, set
# differently, so an error and the cache as it was.
console("Emu/FC2", "../../Roms/fc")
saved = FC.read_bytes()
bound = rebuild_bound(SD / "Roms/FC", SD / "Roms/fc", "--system", "Emu/FC2")
assert bound is None or (bound[0] == 1 and bound[1][0]["status"] == "error"), bound
assert FC.read_bytes() == saved and not (SD / "Roms/FC/fc_cache6.db").exists()
shutil.rmtree(SD / "Emu/FC2")
# The card's root given relative to where it runs: the same caches.
code, absolute, _ = rebuild("--all")
result = subprocess.run([EXE, "--rebuild-cache", "--sd-root", ".", "--all"], cwd=SD,
                        capture_output=True, text=True, timeout=120)
assert code == 0 and result.returncode == 0 and absolute and [
    json.loads(line) for line in result.stdout.splitlines()] == absolute, result
(OUT / "a-file").write_text("")
for missing in (OUT / "none", OUT / "a-file"):  # none, and a file
    result = subprocess.run([EXE, "--rebuild-cache", "--sd-root", str(missing), "--all"],
                            capture_output=True, text=True, timeout=120)
    assert result.returncode == 2 and not result.stdout, (missing, result)
saved = FC.read_bytes()

# An empty ROM folder: an empty cache in place of the old rows. A missing
# one: an error, the old cache kept.
moved = OUT / "FC-files"
(SD / "Roms/FC").rename(moved)
(SD / "Roms/FC").mkdir()
shutil.copy(moved / "FC_cache6.db", FC)
code, lines, _ = rebuild("--system", "Emu/FC")
assert code == 0 and lines[0]["rows"] == 0 and rows(FC, "FC_roms")[0] == []
shutil.rmtree(SD / "Roms/FC")
code, lines, _ = rebuild("--system", "Emu/FC")
assert code == 1 and lines[0]["status"] == "error" and "missing" in lines[0]["error"], lines
moved.rename(SD / "Roms/FC")
saved = FC.read_bytes()

# Busy: another writer holds the cache's lock. GB is rebuilt meanwhile;
# exit 3, the busy cache as it was.


def lock_path(target):
    value = 14695981039346656037
    for byte in str(target).encode():
        value = ((value ^ byte) * 1099511628211) % (1 << 64)
    return Path(f"/tmp/mainui-locks/{value:016x}.lock")


Path("/tmp/mainui-locks").mkdir(mode=0o700, exist_ok=True)
fc_target = Path(os.path.realpath(SD)) / "Roms/FC/FC_cache6.db"
with open(lock_path(fc_target), "w") as held:
    fcntl.flock(held, fcntl.LOCK_EX)
    code, lines, _ = rebuild("--system", "Emu/FC", "--system", "Emu/GB")
    assert code == 3, (code, lines)
    assert [line["status"] for line in lines] == ["busy", "ok"], lines
    assert lines[0]["error"] == "Another catalog writer is active" and "rows" not in lines[0]
    # With a failure besides: 1.
    shutil.rmtree(SD / "Roms/ARCADE")
    code, lines, _ = rebuild("--all")
    assert code == 1 and sorted(line["status"] for line in lines) == ["busy", "error", "ok"]
    (SD / "Roms/ARCADE").mkdir()
    (SD / "Roms/ARCADE/Game.zip").write_bytes(b"rom")
assert FC.read_bytes() == saved

# A pending deletion, and SQLite's own files beside the cache: left as they
# are, the cache too, an error.
journal = Path(str(FC) + ".delete.json")
journal.write_text('{"pending": true}')
code, lines, _ = rebuild("--system", "Emu/FC")
assert code == 1 and "deletion" in lines[0]["error"] and journal.read_text() == '{"pending": true}'
journal.unlink()
for suffix in ("-wal", "-shm", "-journal"):
    sidecar = Path(str(FC) + suffix)
    sidecar.write_bytes(b"x")
    code, lines, _ = rebuild("--system", "Emu/FC")
    assert code == 1 and "SQLite" in lines[0]["error"] and sidecar.read_bytes() == b"x", suffix
    sidecar.unlink()
assert FC.read_bytes() == saved

# Faults before publishing: the old cache as it was, readable; after them a
# rebuild works and leaves no build files. A failed folder flush after
# publishing: published, with a warning.
PROBE = BUILD / "persistence-probe"
assert rebuild("--all")[0] == 0
for phase in ("cache-populated", "cache-prepared"):
    env = dict(os.environ, MAINUI_TEST_FAULT=phase)
    old = {p: p.read_bytes() for p in (FC, GB, ARCADE)}
    result = subprocess.run([str(PROBE), "rebuild", str(SD)], env=env, capture_output=True,
                            text=True, timeout=120)
    assert result.returncode == 77, (phase, result.returncode)
    assert {p: p.read_bytes() for p in (FC, GB, ARCADE)} == old
    code, lines, _ = rebuild("--all")
    assert code == 0 and not list((SD / "Roms").rglob("*.building.*"))
env = dict(os.environ, MAINUI_TEST_SYNC_FAILURE="GB_cache6.db")
result = subprocess.run([str(PROBE), "rebuild", str(SD)], env=env, capture_output=True,
                        text=True, timeout=120)
lines = [json.loads(line) for line in result.stdout.splitlines()]
assert result.returncode == 0, (result.returncode, lines)
assert [line.get("warning") is not None for line in lines] == [False, True, False], lines

# Cancelled: SIGTERM while the first of many caches builds. No cache is
# started after it, each line says what became of its cache, exit 1, and
# no build file is left.
for i in range(12):
    console(f"Emu/M{i:02}", f"../../Roms/M{i:02}")
    files(f"Roms/M{i:02}", [f"Folder {f}/Game {g}.nes" for f in range(20) for g in range(40)])
for i in range(12):
    (SD / f"Roms/M{i:02}/M{i:02}_cache6.db").unlink(missing_ok=True)
process = subprocess.Popen([EXE, "--rebuild-cache", "--sd-root", str(SD), "--all"], cwd=ROOT,
                           stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)
first = process.stdout.readline()  # FC's, as soon as it is written
process.send_signal(signal.SIGTERM)
out, errors = process.communicate(timeout=120)
lines = [json.loads(line) for line in (first + out).splitlines()]
assert process.returncode == 1, (process.returncode, lines, errors)
statuses = [line["status"] for line in lines]
assert "cancelled" in statuses and len(lines) == 15, statuses
assert statuses[statuses.index("cancelled"):] == ["cancelled"] * (len(lines) - statuses.index("cancelled"))
assert not list((SD / "Roms").rglob("*.building.*"))

# Nothing else on the card changed: no session, Recents, Favorites, history.
after = tree()
assert {k: v for k, v in after.items() if k in before} == before
new = [k for k in after if k not in before and not k.startswith(("Roms/M", "Emu/M"))]
assert new == [], new
print("--rebuild-cache: MainUI's caches, without a screen, one JSON line each")
