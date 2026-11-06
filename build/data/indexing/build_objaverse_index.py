#========= Copyright 2025+, CinterForge, Inc. All rights reserved. ============
"""Build the local searchable Objaverse metadata index used by IFPlayer F4."""
import argparse
import json
import sqlite3
from pathlib import Path
import sys

# Standalone index generation uses lightweight shared workspace path resolution.
CINTERFORGE_SOURCE_ROOT = Path(__file__).resolve().parents[4]
SERVER_ROOT = CINTERFORGE_SOURCE_ROOT / "CinterForgeServer"
if str(SERVER_ROOT) not in sys.path:
    sys.path.insert(0, str(SERVER_ROOT))
from cf.io.CinterIO import cinterforgeDatabasesRootPath

import objaverse

BASE_DIR = Path(__file__).resolve().parent


def find_cinterforge_root():
    for candidate in Path(__file__).resolve().parents:
        if candidate.name.lower() == "cinterforge":
            return candidate

    raise RuntimeError(
        "Could not find the CinterForge repository root from this script path."
    )


CINTERFORGE_ROOT = find_cinterforge_root()

OUTPUT_DIR = cinterforgeDatabasesRootPath(CINTERFORGE_ROOT) / "ObjaverseSearch"
OUTPUT_DIR.mkdir(parents=True, exist_ok=True)

DB_PATH = OUTPUT_DIR / "objaverse_index.db"

print(f"Objaverse output directory: {OUTPUT_DIR}")
print(f"Objaverse registry path: {DB_PATH}")
STRICT_COMMERCIAL_LICENSES = {"by", "cc0"}
INDEX_SCHEMA = "cinterforge.objaverse-search-index.v1"
MIN_EXPECTED_OBJECTS = 700_000

def clean_text(value):
    if value is None:
        return ""
    return str(value).replace("\x00", " ").strip()

def names_from_list(value):
    if not isinstance(value, list):
        return ""
    names = []
    for item in value:
        if isinstance(item, dict):
            name = item.get("name") or item.get("slug")
            if name:
                names.append(str(name))
        elif item:
            names.append(str(item))
    return " ".join(names)

def license_slug_from_annotation(a):
    value = a.get("license")
    if isinstance(value, dict):
        value = value.get("slug") or value.get("label") or value.get("name") or ""
    value = clean_text(value).lower()
    if value in {"cc attribution", "creative commons attribution", "cc-by", "cc by"}:
        return "by"
    if value in {"public domain", "creative commons zero", "cc-0"}:
        return "cc0"
    return value


def creator_from_annotation(a):
    user = a.get("user")
    if isinstance(user, dict):
        return clean_text(
            user.get("displayName")
            or user.get("username")
            or user.get("name")
            or user.get("uid")
        )
    return clean_text(user)

def thumbnail_from_annotation(a):
    thumbs = a.get("thumbnails")
    if not isinstance(thumbs, dict):
        return ""
    images = thumbs.get("images")
    if not isinstance(images, list) or not images:
        return ""
    # Prefer a medium-ish image when dimensions are available.
    valid = [x for x in images if isinstance(x, dict) and x.get("url")]
    if not valid:
        return ""
    valid.sort(key=lambda x: abs(int(x.get("width", 512) or 512) - 512))
    return clean_text(valid[0].get("url"))

def current_index_ready(path):
    if not path.is_file() or path.stat().st_size < 4096:
        return False, 0
    try:
        con = sqlite3.connect(path)
        tables = {row[0] for row in con.execute("SELECT name FROM sqlite_master WHERE type IN ('table','view')")}
        if "assets" not in tables or "assets_fts" not in tables:
            con.close()
            return False, 0
        count = int(con.execute("SELECT COUNT(*) FROM assets").fetchone()[0])
        commercial = int(con.execute("SELECT COUNT(*) FROM assets WHERE commercial_ok=1").fetchone()[0])
        if count < MIN_EXPECTED_OBJECTS or commercial <= 0:
            con.close()
            return False, count
        # Older indexes predate the meta table. Stamp them in place rather than
        # throwing away a multi-gigabyte valid FTS database and rebuilding it.
        con.execute("CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT NOT NULL)")
        values = {
            "schema": INDEX_SCHEMA,
            "complete": "1",
            "row_count": str(count),
            "commercial_row_count": str(commercial),
        }
        con.executemany("INSERT OR REPLACE INTO meta(key,value) VALUES(?,?)", values.items())
        con.commit()
        con.close()
        return True, count
    except Exception:
        return False, 0


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--force", action="store_true", help="Rebuild even when the existing index validates.")
    args = parser.parse_args()

    ready, count = current_index_ready(DB_PATH)
    if ready and not args.force:
        print(f"[objaverse-index] Current index already ready: {DB_PATH} ({count:,} objects)")
        return

    print("Loading Objaverse annotations...")
    print("On the first run, Objaverse will download the metadata cache locally.")
    annotations = objaverse.load_annotations()
    print(f"Loaded {len(annotations):,} annotations.")

    if DB_PATH.exists():
        print(f"Replacing invalid or forced database: {DB_PATH}")
        DB_PATH.unlink()

    con = sqlite3.connect(DB_PATH)
    con.execute("PRAGMA journal_mode=WAL;")
    con.execute("PRAGMA synchronous=NORMAL;")

    con.execute("""
        CREATE TABLE assets (
            uid TEXT PRIMARY KEY,
            name TEXT,
            description TEXT,
            tags TEXT,
            categories TEXT,
            license TEXT,
            commercial_ok INTEGER NOT NULL,
            creator TEXT,
            viewer_url TEXT,
            source_uri TEXT,
            thumbnail_url TEXT,
            face_count INTEGER,
            vertex_count INTEGER,
            animation_count INTEGER,
            like_count INTEGER,
            view_count INTEGER,
            raw_json TEXT
        )
    """)

    # FTS5 is included in normal modern Python/SQLite builds.
    con.execute("""
        CREATE VIRTUAL TABLE assets_fts USING fts5(
            uid UNINDEXED,
            name,
            description,
            tags,
            categories,
            creator
        )
    """)

    con.execute("CREATE TABLE meta(key TEXT PRIMARY KEY, value TEXT NOT NULL)")

    insert_asset = """
        INSERT INTO assets (
            uid, name, description, tags, categories, license, commercial_ok,
            creator, viewer_url, source_uri, thumbnail_url, face_count,
            vertex_count, animation_count, like_count, view_count, raw_json
        ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    """
    insert_fts = """
        INSERT INTO assets_fts (uid, name, description, tags, categories, creator)
        VALUES (?, ?, ?, ?, ?, ?)
    """

    batch_assets = []
    batch_fts = []
    total = len(annotations)

    for i, (uid, a) in enumerate(annotations.items(), start=1):
        if not isinstance(a, dict):
            continue

        name = clean_text(a.get("name"))
        description = clean_text(a.get("description"))
        tags = names_from_list(a.get("tags"))
        categories = names_from_list(a.get("categories"))
        license_raw = license_slug_from_annotation(a)
        commercial_ok = 1 if license_raw in STRICT_COMMERCIAL_LICENSES else 0
        creator = creator_from_annotation(a)
        viewer_url = clean_text(a.get("viewerUrl"))
        source_uri = clean_text(a.get("uri"))
        thumbnail_url = thumbnail_from_annotation(a)

        batch_assets.append((
            uid,
            name,
            description,
            tags,
            categories,
            license_raw,
            commercial_ok,
            creator,
            viewer_url,
            source_uri,
            thumbnail_url,
            a.get("faceCount"),
            a.get("vertexCount"),
            a.get("animationCount"),
            a.get("likeCount"),
            a.get("viewCount"),
            json.dumps(a, ensure_ascii=False, separators=(",", ":"))
        ))

        batch_fts.append((uid, name, description, tags, categories, creator))

        if len(batch_assets) >= 5000:
            con.executemany(insert_asset, batch_assets)
            con.executemany(insert_fts, batch_fts)
            con.commit()
            batch_assets.clear()
            batch_fts.clear()
            print(f"Indexed {i:,}/{total:,}...")

    if batch_assets:
        con.executemany(insert_asset, batch_assets)
        con.executemany(insert_fts, batch_fts)
        con.commit()

    con.execute("CREATE INDEX idx_assets_license ON assets(license)")
    con.execute("CREATE INDEX idx_assets_commercial_ok ON assets(commercial_ok)")
    con.commit()

    strict_count = con.execute(
        "SELECT COUNT(*) FROM assets WHERE commercial_ok = 1"
    ).fetchone()[0]
    all_count = con.execute("SELECT COUNT(*) FROM assets").fetchone()[0]
    con.executemany(
        "INSERT OR REPLACE INTO meta(key,value) VALUES(?,?)",
        {
            "schema": INDEX_SCHEMA,
            "complete": "1",
            "row_count": str(all_count),
            "commercial_row_count": str(strict_count),
        }.items(),
    )
    con.commit()

    con.close()

    print()
    print("DONE")
    print(f"Database: {DB_PATH}")
    print(f"Indexed objects: {all_count:,}")
    print(f"Strict CC0/CC-BY candidates: {strict_count:,}")
    print("Index is ready for IFPlayer F4 Objaverse search.")

if __name__ == "__main__":
    main()

