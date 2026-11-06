#!/usr/bin/env python3
"""Acquire the historical Openclipart SVG archive and build its provider index.

The Debian source archive is a reproducible CC0 Openclipart snapshot, not a
claim to index every item currently hosted by openclipart.org.
"""

import argparse
import sqlite3
import tarfile
import sys
from pathlib import Path
from urllib.request import Request, urlopen

sys.path.insert(0, str(Path(__file__).resolve().parent))
from media_index_common import ready, write_index

# The source tree is Cinter/CinterForge; generated assets live beside Cinter.
sys.path.insert(0, str(Path(__file__).resolve().parents[3]))
from cf.io.CinterIO import cinterforgeBuildsRootPath

ARCHIVE_URL = 'https://deb.debian.org/debian/pool/main/o/openclipart/openclipart_0.18+dfsg.orig.tar.gz'


def download(url, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_suffix(destination.suffix + '.partial')
    try:
        with urlopen(Request(url, headers={'User-Agent': 'CinterForge-update-data/1.0'}), timeout=90) as response:
            with temporary.open('wb') as output:
                while True:
                    chunk = response.read(1024 * 1024)
                    if not chunk:
                        break
                    output.write(chunk)
        temporary.replace(destination)
    finally:
        temporary.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', default='Databases/OpenclipartSearch/openclipart_index.db')
    parser.add_argument('--source', help='Optional existing SVG directory (for offline/test use)')
    parser.add_argument('--archive-url', default=ARCHIVE_URL)
    parser.add_argument('--check-ready', action='store_true')
    args = parser.parse_args()
    root = cinterforgeBuildsRootPath(Path(__file__).resolve().parents[4])
    output = Path(args.output)
    output = output if output.is_absolute() else root / output
    if args.check_ready:
        if not ready(output, 'openclipart'):
            raise SystemExit(1)
        try:
            with sqlite3.connect(f"file:{output.resolve().as_posix()}?mode=ro", uri=True) as connection:
                columns = {row[1] for row in connection.execute("PRAGMA table_info(assets)")}
                total_count = connection.execute("SELECT COUNT(*) FROM assets").fetchone()[0]
                svg_count = connection.execute("SELECT COUNT(*) FROM assets WHERE svg <> ''").fetchone()[0] if "svg" in columns else 0
            raise SystemExit(0 if total_count > 0 and svg_count == total_count else 1)
        except sqlite3.Error:
            raise SystemExit(1)

    cache = root / 'Intermediates/Media/Openclipart'
    source = Path(args.source).resolve() if args.source else cache / 'Assets'
    if not args.source and not any(source.rglob('*.svg')):
        archive = cache / 'openclipart.tar.gz'
        if not archive.is_file():
            print(f'[openclipart] acquiring {args.archive_url}', flush=True)
            download(args.archive_url, archive)
        source.mkdir(parents=True, exist_ok=True)
        with tarfile.open(archive, 'r:gz') as package:
            for member in package:
                if not member.isfile() or not member.name.lower().endswith('.svg'):
                    continue
                parts = Path(member.name).parts
                if 'clipart' not in parts:
                    continue
                relative = Path(*parts[parts.index('clipart') + 1:])
                if not relative.parts or '..' in relative.parts:
                    continue
                target = source / relative
                target.parent.mkdir(parents=True, exist_ok=True)
                stream = package.extractfile(member)
                if stream is None:
                    continue
                with stream, target.open('wb') as destination:
                    while True:
                        block = stream.read(1024 * 1024)
                        if not block:
                            break
                        destination.write(block)

    if not source.is_dir():
        raise FileNotFoundError(f'Openclipart acquisition did not create {source}')
    rows = []
    for path in sorted(source.rglob('*.svg')):
        relative = path.relative_to(source).as_posix()
        rows.append(
            (
                relative,
                path.stem.replace('_', ' ').replace('-', ' '),
                relative.replace('/', ' '),
                '',
                '',
                'image/svg+xml',
                'CC0-1.0',
                'Openclipart',
                'https://openclipart.org/',
            )
        )
    if not rows:
        raise RuntimeError(f'Openclipart acquisition yielded no SVGs: {source}')
    svg_content = {
        path.relative_to(source).as_posix(): path.read_text(encoding="utf-8", errors="replace")
        for path in sorted(source.rglob("*.svg"))
    }
    write_index(output, "openclipart", rows, svg_content=svg_content)


if __name__ == '__main__':
    main()
