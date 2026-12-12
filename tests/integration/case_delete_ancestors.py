# SPDX-License-Identifier: GPL-3.0-only
"""After a game is deleted inside a folder, the console's page above takes
the cache as it is now only if it was current before the deletion: with no
other writer, it reads on (and counts its folders again); after another
program changed the cache while the folder was open, it still finds the
cache changed, so its page is reloaded as before, not read on against its
old list (a 129th row added under a 128-row list, say)."""
import json
from pathlib import Path
import sqlite3
import subprocess
import tempfile
from env import BUILD  # noqa: E402

OUT = Path(tempfile.mkdtemp(prefix="delete-ancestors-", dir=BUILD))
PROBE = BUILD / "persistence-probe"


def sd(name):
    root = OUT / name
    (root / "Emu/Test").mkdir(parents=True)
    (root / "Emu/Test/config.json").write_text(json.dumps(dict(
        label="Test", rompath="../../Roms/Test", extlist="nes")))
    roms = root / "Roms/Test"
    (roms / "Folder").mkdir(parents=True)
    rows = [("Folder", "./Folder", 1, ".")]
    rows += [(f"Root {i:03}", f"./r{i:03}.nes", 0, ".") for i in range(127)]
    rows += [(f"Game {i}", f"./Folder/{i}.nes", 0, "./Folder") for i in range(3)]
    for i in range(3):
        (roms / f"Folder/{i}.nes").write_bytes(b"rom")
    with sqlite3.connect(roms / "Test_cache6.db") as db:
        db.execute("CREATE TABLE Test_roms (id INTEGER PRIMARY KEY, disp TEXT NOT NULL, "
                   "path TEXT NOT NULL, imgpath TEXT NOT NULL, type INTEGER DEFAULT 0, "
                   "ppath TEXT NOT NULL, pinyin TEXT NOT NULL, cpinyin TEXT NOT NULL)")
        db.executemany("INSERT INTO Test_roms (disp,path,imgpath,type,ppath,pinyin,cpinyin) "
                       "VALUES (?,?,'',?,?,'','')", rows)
    db.close()
    return root


def delete(root, sql="-"):
    result = subprocess.run([str(PROBE), "delete-nested", str(root), sql],
                            capture_output=True, text=True, timeout=10)
    assert result.returncode == 0, (result.returncode, result.stdout, result.stderr)
    assert not (root / "Roms/Test/Folder/0.nes").exists(), "Game 0 deleted"
    return result.stdout.split()[-1]


# MainUI's own deletion alone: the page above reads on.
assert delete(sd("alone")) == "current"
# Another writer adds a 129th row to the 128-row page first: still changed.
assert delete(sd("other"), "INSERT INTO Test_roms (disp,path,imgpath,type,ppath,pinyin,"
              "cpinyin) VALUES ('Root 127','./r127.nes','',0,'.','','')") == "changed"
print("only a page above that was current takes the cache after a deletion")
