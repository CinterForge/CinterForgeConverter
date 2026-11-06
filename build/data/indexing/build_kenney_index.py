#!/usr/bin/env python3
"""Acquire the freely mirrored Kenney UI Audio CC0 pack and index its sounds.

This is an explicit Kenney audio starter pack, not the paid All-in-1 bundle.
"""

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

PACK_URL = 'https://github.com/Calinou/kenney-ui-audio/archive/refs/heads/master.zip'
MIME = {'.ogg': 'audio/ogg', '.wav': 'audio/wav', '.mp3': 'audio/mpeg'}


def download(url, destination):
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_suffix(destination.suffix + '.partial')
    try:
        with urlopen(Request(url, headers={'User-Agent': 'CinterForge-update-data/1.0'}), timeout=90) as response:
            with temporary.open('wb') as output:
                while True:
                    block = response.read(1024 * 1024)
                    if not block:
                        break
                    output.write(block)
        temporary.replace(destination)
    finally:
        temporary.unlink(missing_ok=True)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('--output', default='Databases/KenneySearch/kenney_index.db')
    parser.add_argument('--source', help='Optional existing Kenney audio directory')
    parser.add_argument('--pack-url', default=PACK_URL)
    parser.add_argument('--check-ready', action='store_true')
    args = parser.parse_args()
    root = cinterforgeBuildsRootPath(Path(__file__).resolve().parents[4])
    output = Path(args.output)
    output = output if output.is_absolute() else root / output
    if args.check_ready:
        raise SystemExit(0 if ready(output, 'kenney') else 1)

    cache = root / 'Intermediates/Media/Kenney'
    source = Path(args.source).resolve() if args.source else cache / 'Assets'
    if not args.source and not any(path.suffix.lower() in MIME for path in source.rglob('*')):
        archive = cache / 'kenney-ui-audio.zip'
        if not archive.is_file():
            print(f'[kenney] acquiring {args.pack_url}', flush=True)
            download(args.pack_url, archive)
        source.mkdir(parents=True, exist_ok=True)
        with zipfile.ZipFile(archive) as package:
            for member in package.infolist():
                if member.is_dir() or Path(member.filename).suffix.lower() not in MIME:
                    continue
                parts = Path(member.filename).parts
                if len(parts) < 2 or '..' in parts:
                    continue
                relative = Path(*parts[1:])
                target = source / relative
                target.parent.mkdir(parents=True, exist_ok=True)
                with package.open(member) as stream, target.open('wb') as destination:
                    while True:
                        block = stream.read(1024 * 1024)
                        if not block:
                            break
                        destination.write(block)

    if not source.is_dir():
        raise FileNotFoundError(f'Kenney acquisition did not create {source}')
    rows = []
    for path in sorted(source.rglob('*')):
        if path.is_file() and path.suffix.lower() in MIME:
            relative = path.relative_to(source).as_posix()
            rows.append((relative, path.stem.replace('_', ' ').replace('-', ' '), relative.replace('/', ' '), '', relative, MIME[path.suffix.lower()], 'CC0-1.0', 'Kenney', 'https://kenney.nl/assets/ui-audio'))
    if not rows:
        raise RuntimeError(f'Kenney acquisition yielded no audio: {source}')
    write_index(output, 'kenney', rows)


if __name__ == '__main__':
    main()
