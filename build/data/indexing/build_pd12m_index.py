#!/usr/bin/env python3
"""Build the IFPlayer-local searchable PD12M metadata index.

This is intentionally a metadata-only product index.  It never downloads the
12M training images.  If Cinter's existing ELLA-PD12M training corpus is
present, its provenance-locked ingestion database is used as the authoritative
source.  Otherwise the pinned Spawning/PD12M parquet metadata is streamed from
Hugging Face and only CC0/public-domain rows on PD12M's image hosts are indexed.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import sqlite3
import sys
from pathlib import Path
from urllib.parse import urlparse

DATASET_ID = "Spawning/PD12M"
DATASET_REVISION = "cc777e23d7ec85bc1fb62f135b2305427917a88c"
SCHEMA = "cinterforge.pd12m-search-index.v1"
APPROVED_LICENSE_URLS = {
    "https://creativecommons.org/publicdomain/zero/1.0/": "CC0-1.0",
    "http://creativecommons.org/publicdomain/zero/1.0/": "CC0-1.0",
    "https://creativecommons.org/publicdomain/mark/1.0/": "Public-Domain",
    "http://creativecommons.org/publicdomain/mark/1.0/": "Public-Domain",
}
# Resolve generated products through the shared filesystem authority.
SERVER_ROOT = Path(__file__).resolve().parents[3]
if str(SERVER_ROOT) not in sys.path:
    sys.path.insert(0, str(SERVER_ROOT))

APPROVED_IMAGE_HOSTS = {"pd12m.s3.us-west-2.amazonaws.com", "pd12m.s3.amazonaws.com"}


def root() -> Path:
    return Path(__file__).resolve().parents[4]


def normalize_license(value: object) -> tuple[str, str]:
    uri = str(value or "").strip()
    if uri and not uri.endswith("/"):
        uri += "/"
    return APPROVED_LICENSE_URLS.get(uri, ""), uri


def configure(db: sqlite3.Connection) -> None:
    db.executescript(
        """
        PRAGMA journal_mode=OFF;
        PRAGMA synchronous=OFF;
        PRAGMA temp_store=MEMORY;
        CREATE TABLE IF NOT EXISTS meta(key TEXT PRIMARY KEY, value TEXT NOT NULL);
        CREATE TABLE IF NOT EXISTS images(
          rowid INTEGER PRIMARY KEY,
          sample_id TEXT NOT NULL UNIQUE,
          caption TEXT NOT NULL,
          source TEXT NOT NULL,
          image_url TEXT NOT NULL,
          license TEXT NOT NULL,
          license_uri TEXT NOT NULL,
          width INTEGER NOT NULL DEFAULT 0,
          height INTEGER NOT NULL DEFAULT 0,
          mime_type TEXT NOT NULL DEFAULT '',
          source_hash TEXT NOT NULL DEFAULT ''
        );
        CREATE INDEX IF NOT EXISTS images_sample_id_idx ON images(sample_id);
        CREATE INDEX IF NOT EXISTS images_source_idx ON images(source);
        CREATE TABLE IF NOT EXISTS indexed_shards(
          name TEXT PRIMARY KEY,
          accepted_rows INTEGER NOT NULL DEFAULT 0
        );
        CREATE VIRTUAL TABLE IF NOT EXISTS images_fts USING fts5(
          caption, source, content='images', content_rowid='rowid', tokenize='unicode61 remove_diacritics 2'
        );
        """
    )


def set_meta(db: sqlite3.Connection, key: str, value: object) -> None:
    db.execute("INSERT OR REPLACE INTO meta(key,value) VALUES(?,?)", (key, str(value)))


def ready(index: Path) -> bool:
    if not index.is_file() or index.stat().st_size < 4096:
        return False
    try:
        db = sqlite3.connect(index)
        values = dict(db.execute("SELECT key,value FROM meta"))
        count = int(db.execute("SELECT COUNT(*) FROM images").fetchone()[0])
        db.close()
        return values.get("schema") == SCHEMA and values.get("dataset_revision") == DATASET_REVISION and values.get("complete") == "1" and count > 0
    except Exception:
        return False


def insert_rows(db: sqlite3.Connection, rows) -> int:
    before = db.total_changes
    db.executemany(
        "INSERT OR IGNORE INTO images(sample_id,caption,source,image_url,license,license_uri,width,height,mime_type,source_hash) VALUES(?,?,?,?,?,?,?,?,?,?)",
        rows,
    )
    return db.total_changes - before


def build_from_training_db(db: sqlite3.Connection, state_db: Path) -> int:
    print(f"[pd12m-index] Reusing existing Cinter ELLA-PD12M corpus metadata: {state_db}", flush=True)
    src = sqlite3.connect(state_db)
    total = int(src.execute("SELECT COUNT(*) FROM accepted").fetchone()[0])
    inserted = 0
    batch = []
    for ordinal, (record_json,) in enumerate(src.execute("SELECT record_json FROM accepted ORDER BY ordinal"), 1):
        record = json.loads(record_json)
        license_name = str(record.get("asset_license") or "")
        license_uri = str(record.get("asset_license_uri") or "")
        image_url = str(record.get("source_url") or "")
        batch.append((
            str(record.get("id") or ""), str(record.get("caption") or ""), str(record.get("source") or ""),
            image_url, license_name, license_uri, int(record.get("source_width") or record.get("width") or 0),
            int(record.get("source_height") or record.get("height") or 0), str(record.get("source_mime_type") or record.get("mime_type") or ""),
            str(record.get("source_hash") or ""),
        ))
        if len(batch) >= 10000:
            inserted += insert_rows(db, batch); batch.clear()
            if ordinal % 250000 == 0:
                print(f"[pd12m-index] indexed {ordinal:,}/{total:,}", flush=True)
    if batch:
        inserted += insert_rows(db, batch)
    src.close()
    return inserted


def build_from_metadata_repo(db: sqlite3.Connection, metadata_root: Path) -> int:
    import pyarrow.parquet as pq
    shards = sorted(metadata_root.glob("pd12m.*.parquet"))
    if not shards:
        raise RuntimeError(f"PD12M metadata checkout contains no parquet shards: {metadata_root}")
    print(f"[pd12m-index] Building from local pinned PD12M metadata checkout: {metadata_root} ({len(shards)} shards)", flush=True)
    inserted = int(db.execute("SELECT COUNT(*) FROM images").fetchone()[0])
    completed = {row[0] for row in db.execute("SELECT name FROM indexed_shards")}
    if completed:
        print(f"[pd12m-index] Resuming partial index: {len(completed):,}/{len(shards):,} metadata shards already committed, accepted rows={inserted:,}", flush=True)
    for number, parquet in enumerate(shards, 1):
        name = f"metadata/{parquet.name}"
        if name in completed:
            continue
        with parquet.open("rb") as probe:
            if probe.read(4) != b"PAR1":
                raise RuntimeError(f"PD12M metadata file is not materialized parquet (Git LFS/Xet pointer?): {parquet}")
        before_shard = int(db.execute("SELECT COUNT(*) FROM images").fetchone()[0])
        table = pq.ParquetFile(parquet)
        for batch in table.iter_batches(batch_size=10000, columns=["id","url","caption","width","height","mime_type","hash","license","source"]):
            columns = batch.to_pydict()
            rows = []
            for i in range(batch.num_rows):
                license_name, license_uri = normalize_license(columns["license"][i])
                url = str(columns["url"][i] or "").strip()
                caption = " ".join(str(columns["caption"][i] or "").split()).strip()
                sample_id = str(columns["id"][i] or "").strip()
                if not license_name or not sample_id or not caption or urlparse(url).hostname not in APPROVED_IMAGE_HOSTS:
                    continue
                rows.append((sample_id, caption, str(columns["source"][i] or ""), url, license_name, license_uri,
                             int(columns["width"][i] or 0), int(columns["height"][i] or 0), str(columns["mime_type"][i] or ""), str(columns["hash"][i] or "")))
            insert_rows(db, rows)
        after_shard = int(db.execute("SELECT COUNT(*) FROM images").fetchone()[0])
        db.execute("INSERT OR REPLACE INTO indexed_shards(name,accepted_rows) VALUES(?,?)", (name, after_shard - before_shard))
        db.commit()
        inserted = after_shard
        print(f"[pd12m-index] shard {number}/{len(shards)} indexed; accepted rows={inserted:,}", flush=True)
    names = [f"metadata/{p.name}" for p in shards]
    set_meta(db, "metadata_shard_count", len(names))
    set_meta(db, "metadata_shards_sha256", hashlib.sha256("\n".join(names).encode()).hexdigest())
    return inserted


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", type=Path, default=None)
    parser.add_argument("--force", action="store_true")
    parser.add_argument("--metadata-root", type=Path, default=None)
    parser.add_argument("--check-ready", action="store_true", help="Exit 0 only when the completed canonical search index is reusable; never build or acquire source data.")
    parser.add_argument("--has-training-source", action="store_true", help="Exit 0 only when the existing ELLA-PD12M ingestion database can build this index without a metadata snapshot.")
    args = parser.parse_args()
    from cf.io.CinterIO import cinterforgeBuildsRootPath

    project = root()
    builds_root = cinterforgeBuildsRootPath(project)
    metadata_root = args.metadata_root or (
        builds_root / "InteractiveFiction" / "MaintainerTools" / "PD12M" / "repo" / "metadata"
    )
    output = args.output or (builds_root / "Databases" / "PD12MSearch" / "pd12m_index.db")
    # Preserve explicit relative overrides as paths relative to the CinterForge source root.
    if not metadata_root.is_absolute():
        metadata_root = project / metadata_root
    if not output.is_absolute():
        output = project / output
    if args.check_ready:
        if ready(output):
            print(f"[pd12m-index] Current index already ready: {output}", flush=True)
            return 0
        return 1
    training_db = builds_root / "CinterTraining" / "ELLA-PD12M" / "state" / "ingestion.sqlite"
    if args.has_training_source:
        if not training_db.is_file():
            return 1
        try:
            src = sqlite3.connect(training_db)
            accepted = int(src.execute("SELECT COUNT(*) FROM accepted").fetchone()[0])
            src.close()
            return 0 if accepted > 0 else 1
        except Exception:
            return 1
    if ready(output) and not args.force:
        print(f"[pd12m-index] Current index already ready: {output}", flush=True); return 0
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary = output.with_suffix(".db.tmp")
    resume_partial = False
    if temporary.is_file() and not args.force:
        try:
            check = sqlite3.connect(temporary)
            partial_meta = dict(check.execute("SELECT key,value FROM meta"))
            check.close()
            resume_partial = partial_meta.get("schema") == SCHEMA and partial_meta.get("dataset_revision") == DATASET_REVISION
        except Exception:
            resume_partial = False
    if args.force or not resume_partial:
        temporary.unlink(missing_ok=True)
    elif resume_partial:
        print(f"[pd12m-index] Reusing partial index checkpoint: {temporary}", flush=True)
    db = sqlite3.connect(temporary)
    configure(db)
    set_meta(db, "schema", SCHEMA); set_meta(db, "dataset", DATASET_ID); set_meta(db, "dataset_revision", DATASET_REVISION); set_meta(db, "complete", 0)
    try:
        training_rows = 0
        if training_db.is_file():
            src = sqlite3.connect(training_db)
            try:
                training_rows = int(src.execute("SELECT COUNT(*) FROM accepted").fetchone()[0])
            finally:
                src.close()
        if training_rows > 0:
            count = build_from_training_db(db, training_db)
            set_meta(db, "source", "local-training-corpus")
        else:
            count = build_from_metadata_repo(db, metadata_root)
            set_meta(db, "source", "pinned-pd12m-metadata-checkout")
        print(f"[pd12m-index] Building FTS index for {count:,} rows…", flush=True)
        db.execute("INSERT INTO images_fts(images_fts) VALUES('rebuild')")
        set_meta(db, "row_count", count); set_meta(db, "complete", 1); db.commit()
        db.execute("PRAGMA optimize"); db.commit(); db.close()
        temporary.replace(output)
    except Exception:
        db.commit()
        db.close()
        print(f"[pd12m-index] Build interrupted; partial index preserved for resume: {temporary}", flush=True)
        raise
    print(f"[pd12m-index] Ready: {output} ({output.stat().st_size / (1024*1024):.1f} MB)", flush=True)
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
