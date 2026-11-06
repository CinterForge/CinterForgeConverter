#!/usr/bin/env python3
"""Build the independently publishable local Poly Haven catalog from the public API."""
from __future__ import annotations

import argparse
import json
import sqlite3
import tempfile
import sys
from pathlib import Path

_CINTERFORGE_SOURCE_ROOT = Path(__file__).resolve().parents[4]
_SERVER_ROOT = _CINTERFORGE_SOURCE_ROOT / "CinterForgeServer"
if str(_SERVER_ROOT) not in sys.path:
    sys.path.insert(0, str(_SERVER_ROOT))
from cf.io.CinterIO import cinterforgeDatabasesRootPath
from urllib.request import Request, urlopen

API_URL = "https://api.polyhaven.com/assets"
ASSET_TYPES = {0: "hdris", 1: "textures", 2: "models"}


def build(output: Path) -> int:
    request = Request(API_URL, headers={"User-Agent": "CinterForge/1.0 (Poly Haven catalog)"})
    with urlopen(request, timeout=120) as response:
        assets = json.load(response)
    if not isinstance(assets, dict) or not assets:
        raise RuntimeError("Poly Haven API returned no catalog assets")
    output.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.NamedTemporaryFile(dir=output.parent, suffix=".db", delete=False) as temp:
        temporary = Path(temp.name)
    try:
        with sqlite3.connect(temporary) as database:
            database.execute("CREATE TABLE assets (id TEXT PRIMARY KEY, title TEXT NOT NULL, description TEXT, category TEXT, tags TEXT, asset_type TEXT NOT NULL, thumbnail_url TEXT, source_url TEXT, license TEXT, creator TEXT, downloads INTEGER, files_hash TEXT)")
            records = []
            for asset_id, asset in assets.items():
                if not isinstance(asset, dict):
                    continue
                asset_type = ASSET_TYPES.get(asset.get("type"))
                if not asset_type:
                    raise RuntimeError(f"Unknown Poly Haven asset type for {asset_id}: {asset.get('type')!r}")
                authors = asset.get("authors") or {}
                records.append((asset_id, str(asset.get("name") or asset_id), str(asset.get("description") or ""), str(asset.get("category") or ""), json.dumps(asset.get("tags") or []), asset_type, str(asset.get("thumbnail_url") or ""), f"https://polyhaven.com/a/{asset_id}", "CC0", ", ".join(authors) if isinstance(authors, dict) else "", int(asset.get("download_count") or 0), str(asset.get("files_hash") or "")))
            if not records:
                raise RuntimeError("Poly Haven catalog contains no supported assets")
            database.executemany("INSERT INTO assets VALUES (?,?,?,?,?,?,?,?,?,?,?,?)", records)
            database.execute("CREATE INDEX assets_type ON assets(asset_type)")
            database.execute("CREATE INDEX assets_category ON assets(category)")
            database.execute("CREATE TABLE metadata (key TEXT PRIMARY KEY, value TEXT NOT NULL)")
            database.execute("INSERT INTO metadata VALUES ('source', ?)", (API_URL,))
            database.execute("INSERT INTO metadata VALUES ('count', ?)", (str(len(records)),))
            database.commit()
        temporary.replace(output)
    finally:
        temporary.unlink(missing_ok=True)
    print(f"[polyhaven] catalog ready assets={len(records)} database={output}", flush=True)
    return len(records)


def check_ready(output: Path) -> None:
    if not output.is_file():
        raise FileNotFoundError(f"Poly Haven database is missing: {output}")
    with sqlite3.connect(f"file:{output.resolve()}?mode=ro", uri=True) as database:
        count = database.execute("SELECT count(*) FROM assets").fetchone()[0]
        if count <= 0 or database.execute("PRAGMA quick_check").fetchone()[0] != "ok":
            raise RuntimeError("Poly Haven catalog is incomplete or corrupt")
    print(f"[polyhaven] ready assets={count} database={output}", flush=True)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument("--repo-root", type=Path, default=Path(__file__).resolve().parents[4])
    parser.add_argument("--output", type=Path)
    parser.add_argument("--check-ready", action="store_true")
    args = parser.parse_args()
    output = (args.output or cinterforgeDatabasesRootPath(args.repo_root) / "PolyhavenSearch" / "polyhaven_index.db").resolve()
    if args.check_ready:
        check_ready(output)
    else:
        build(output)


if __name__ == "__main__":
    main()
