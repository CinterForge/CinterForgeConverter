#!/usr/bin/env python3
"""Generate the canonical Data Sources catalog from the authored asset-library CSV.

This Engineering data producer does not build the Creative Suite web UI or
native applications. Those belong to the Cinter application lifecycle.
"""
from __future__ import annotations

import argparse
import csv
import json
from pathlib import Path
import sys

# Source-checkout tools share the filesystem authority in CinterFileIO.
CINTERFORGE_SOURCE_ROOT = Path(__file__).resolve().parents[4]
SERVER_ROOT = CINTERFORGE_SOURCE_ROOT / "CinterForgeServer"
if str(SERVER_ROOT) not in sys.path:
    sys.path.insert(0, str(SERVER_ROOT))
from cf.io.CinterIO import cinterforgeBuildsRootPath
from urllib.parse import urlparse

COLUMNS = (
    "Name", "Media Type", "Description", "Icon URL", "Product Page",
    "Browse Assets", "License URL", "License", "Support URL",
)


def valid_http_url(value: str) -> bool:
    parsed = urlparse(value)
    return parsed.scheme in {"http", "https"} and bool(parsed.netloc)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--repo-root", type=Path, default=Path(__file__).resolve().parents[4])
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()

    root = args.repo_root.expanduser().resolve()
    script_dir = Path(__file__).resolve().parent
    source = script_dir.parent / "input" / "Asset Libraries.csv"
    with source.open(encoding="utf-8-sig", newline="") as stream:
        reader = csv.DictReader(stream)
        if tuple(reader.fieldnames or ()) != COLUMNS:
            raise ValueError("Data Sources CSV has incorrect columns")
        providers = list(reader)

    if len(providers) != 9 or len({row["Name"] for row in providers}) != 9:
        raise ValueError("Data Sources must contain exactly nine distinct providers")

    for row in providers:
        for column in ("Icon URL", "Product Page", "Browse Assets"):
            if not valid_http_url(row[column]):
                raise ValueError(f"{row['Name']}: invalid {column}")

    output = (args.output or cinterforgeBuildsRootPath(root) / "DataSources").resolve()
    output.mkdir(parents=True, exist_ok=True)
    catalog = [{key: row[key] for key in COLUMNS} for row in providers]
    (output / "data_sources.json").write_text(
        json.dumps(catalog, indent=2) + "\n",
        encoding="utf-8",
    )

    print(
        f"[data-sources] generated catalog {output} "
        f"sources={len(providers)}",
        flush=True,
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
