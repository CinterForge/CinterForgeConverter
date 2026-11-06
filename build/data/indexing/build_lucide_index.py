#!/usr/bin/env python3
"""Acquire and index Lucide SVGs from the upstream project."""
from __future__ import annotations
import argparse
import sys
import zipfile
from pathlib import Path
from urllib.request import Request, urlopen
sys.path.insert(0, str(Path(__file__).resolve().parent))
from media_index_common import ready, write_index

# The source tree is Cinter/CinterForge; generated assets live beside Cinter.
sys.path.insert(0, str(Path(__file__).resolve().parents[3]))
from cf.io.CinterIO import cinterforgeBuildsRootPath

SOURCE_URL = 'https://github.com/lucide-icons/lucide/archive/refs/heads/main.zip'


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output", default="Databases/LucideSearch/lucide_index.db")
    parser.add_argument("--source", type=Path, help="Local SVG tree for offline testing")
    parser.add_argument("--check-ready", action="store_true")
    args = parser.parse_args()
    root = cinterforgeBuildsRootPath(Path(__file__).resolve().parents[4])
    output = Path(args.output)
    if not output.is_absolute():
        output = root / output
    if args.check_ready:
        raise SystemExit(0 if ready(output, 'lucide') else 1)
    cache = root / "Intermediates/Media/Lucide"
    assets = args.source or cache / "Assets"
    if not args.source and not any(assets.rglob("*.svg")):
        archive = cache / "lucide.zip"
        cache.mkdir(parents=True, exist_ok=True)
        if not archive.is_file():
            temporary = archive.with_suffix(".partial")
            print(f"[lucide] acquiring {SOURCE_URL}", flush=True)
            try:
                with urlopen(Request(SOURCE_URL, headers={"User-Agent": "CinterForge-update-data/1.0"}), timeout=90) as response, temporary.open("wb") as target:
                    while block := response.read(1024 * 1024):
                        target.write(block)
                temporary.replace(archive)
            finally:
                temporary.unlink(missing_ok=True)
        with zipfile.ZipFile(archive) as package:
            for member in package.infolist():
                if member.is_dir() or not member.filename.endswith(".svg"):
                    continue
                parts = Path(member.filename).parts
                # Source layout is validated by provider-specific path prefixes.
                relative = Path(*parts[1:])
                if ".." in relative.parts or not relative.parts:
                    continue
                # The upstream Lucide repository stores source SVGs directly
                # under icons/. Generated package directories are not inputs.
                if len(relative.parts) != 2 or relative.parts[0] != "icons":
                    continue
                target = assets / relative
                target.parent.mkdir(parents=True, exist_ok=True)
                with package.open(member) as stream, target.open("wb") as destination:
                    while block := stream.read(1024 * 1024):
                        destination.write(block)
    rows = []
    for path in sorted(assets.rglob("*.svg")):
        relative = path.relative_to(assets).as_posix()
        title = path.stem.replace("-", " ").replace("_", " ")
        rows.append((relative, title, relative.replace("/", " "), "", relative, "image/svg+xml", 'ISC', "Lucide contributors", 'https://lucide.dev/'))
    if not rows:
        raise RuntimeError("lucide acquisition produced no SVG files; check upstream archive layout")
    write_index(output, 'lucide', rows)

if __name__ == "__main__":
    main()
