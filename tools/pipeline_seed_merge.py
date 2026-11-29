# Merges pipeline_cache.db files (Aurora schema 1) recorded by test runs into the bundled seed list
# initial_pipeline_cache.db, which the game precompiles in the background at every boot.
#
#   python tools/pipeline_seed_merge.py <out.db> <in.db>[:frame_offset] ...
#
# Rows hold only pipeline configs (GX render state), never game assets. A row present in several
# inputs keeps the smallest first_frame_used (load order). frame_offset shifts one input's frames
# (debugHeroes stage runs start near frame 0; offset them so menu pipelines still load first).
# GXCore rows recorded with MSAA are skipped: the game derives MSAA variants from the 1x row.
import os
import shutil
import sqlite3
import sys
import tempfile

SCHEMA = 1
GXCORE = 3
SCHEMA_SQL = """
CREATE TABLE IF NOT EXISTS aurora_schema(value INTEGER);
CREATE TABLE IF NOT EXISTS pipeline_cache (
  type INTEGER NOT NULL,
  hash INTEGER NOT NULL,
  config_version INTEGER NOT NULL,
  config_size INTEGER NOT NULL,
  config BLOB NOT NULL,
  first_frame_used INTEGER NOT NULL,
  PRIMARY KEY (type, hash)
);
CREATE INDEX IF NOT EXISTS pipeline_cache_load_order_idx
  ON pipeline_cache(type, config_version, first_frame_used);
"""


def read_rows(path):
    # Copy the db with its -wal so a cache still being written (or left by a killed run) reads whole.
    tmp = tempfile.mkdtemp()
    try:
        dst = os.path.join(tmp, "in.db")
        shutil.copyfile(path, dst)
        for ext in ("-wal", "-shm"):
            if os.path.exists(path + ext):
                shutil.copyfile(path + ext, dst + ext)
        con = sqlite3.connect(dst)
        try:
            ok = con.execute("SELECT 1 FROM aurora_schema WHERE value = ?", (SCHEMA,)).fetchone()
            if not ok:
                print(f"  {path}: schema distinto, se ignora")
                return []
            return con.execute(
                "SELECT type, hash, config_version, config_size, config, first_frame_used FROM pipeline_cache"
            ).fetchall()
        finally:
            con.close()
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


def main():
    if len(sys.argv) < 3:
        print(__doc__ or "usage: pipeline_seed_merge.py out.db in.db[:offset] ...")
        return 2
    out = sys.argv[1]
    con = sqlite3.connect(out)
    con.executescript(SCHEMA_SQL)
    con.execute("DELETE FROM aurora_schema")
    con.execute("INSERT INTO aurora_schema VALUES (?)", (SCHEMA,))
    before = con.execute("SELECT COUNT(*) FROM pipeline_cache").fetchone()[0]
    for arg in sys.argv[2:]:
        path, offset = arg, 0
        head, sep, tail = arg.rpartition(":")
        if sep and tail.isdigit() and len(head) > 1:
            path, offset = head, int(tail)
        if not os.path.exists(path):
            print(f"  {path}: no existe")
            continue
        rows = read_rows(path)
        added = skipped = 0
        for typ, h, ver, size, cfg, frame in rows:
            if size != len(cfg):
                skipped += 1
                continue
            if typ == GXCORE and int.from_bytes(cfg[-4:], "little") != 1:
                skipped += 1  # MSAA variant
                continue
            cur = con.execute(
                "INSERT INTO pipeline_cache VALUES (?, ?, ?, ?, ?, ?) "
                "ON CONFLICT(type, hash) DO UPDATE SET config_version = excluded.config_version, "
                "config_size = excluded.config_size, config = excluded.config, "
                "first_frame_used = MIN(pipeline_cache.first_frame_used, excluded.first_frame_used)",
                (typ, h, ver, size, cfg, frame + offset),
            )
            added += cur.rowcount
        print(f"  {path}: {len(rows)} filas ({skipped} saltadas)")
    con.commit()
    after = con.execute("SELECT COUNT(*) FROM pipeline_cache").fetchone()[0]
    by_type = con.execute("SELECT type, COUNT(*) FROM pipeline_cache GROUP BY type").fetchall()
    con.execute("VACUUM")
    con.close()
    print(f"{out}: {before} -> {after} pipelines {dict(by_type)}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
