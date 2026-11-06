"""Acquire pinned prebuilt conversion engines into sibling Builds, never source.

An engine may be supplied by a trusted machine-wide SDK installation, or a
versioned archive with an explicitly pinned SHA-256 in the platform manifest.
Nothing is fetched when a valid already-staged executable is present.
"""
from __future__ import annotations

import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import tarfile
import tempfile
from urllib.request import urlopen, Request
import zipfile

ENGINES = {'ffmpeg': ('ffmpeg',), 'ffprobe': ('ffprobe',),
           'magick': ('magick', 'convert'), 'assimp': ('assimp',)}


def hash_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open('rb') as src:
        for chunk in iter(lambda: src.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()


def _extract(src: Path, target: Path) -> None:
    """Permit only regular archive files, with no absolute/traversing paths."""
    def safe(name: str) -> Path:
        rel = Path(name.replace('\\', '/'))
        if rel.is_absolute() or any(p in ('', '..') for p in rel.parts) or ':' in rel.parts[0]:
            raise RuntimeError(f'Unsafe engine archive path: {name}')
        return rel
    if zipfile.is_zipfile(src):
        with zipfile.ZipFile(src) as bundle:
            for member in bundle.infolist():
                rel = safe(member.filename)
                if member.is_dir():
                    continue
                mode = member.external_attr >> 16
                if stat.S_ISLNK(mode):
                    raise RuntimeError('Engine archives may not contain symlinks')
                output = target / rel
                output.parent.mkdir(parents=True, exist_ok=True)
                with bundle.open(member) as data, output.open('wb') as sink:
                    shutil.copyfileobj(data, sink)
                if mode & stat.S_IXUSR:
                    output.chmod(0o755)
    elif tarfile.is_tarfile(src):
        with tarfile.open(src) as bundle:
            for member in bundle:
                rel = safe(member.name)
                if member.isdir():
                    continue
                if not member.isfile():
                    raise RuntimeError(f'Non-regular file in engine archive: {member.name}')
                output = target / rel
                output.parent.mkdir(parents=True, exist_ok=True)
                with bundle.extractfile(member) as data, output.open('wb') as sink:
                    shutil.copyfileobj(data, sink)
                if member.mode & stat.S_IXUSR:
                    output.chmod(0o755)
    else:
        raise RuntimeError(f'Unsupported engine archive: {src}')


def install(repo: Path, builds: Path, platform: str, *, manifest: Path | None = None,
            strict: bool = True) -> dict:
    """Resolve all external engines; only download artifacts with pinned hashes.

    Manifest format: {"platforms":{"linux":{"ffmpeg":{"url":"https://...",
    "sha256":"...","binary":"path/inside/archive"}}}}.
    """
    target = builds / 'CreativeSuite/SDKs/cfconverter' / platform / 'Engines'
    target.mkdir(parents=True, exist_ok=True)
    manifest = manifest or repo / 'build/dependencies.json'
    pins = json.loads(manifest.read_text()).get('platforms', {}).get(platform, {}) if manifest.is_file() else {}
    results = {}
    missing = []
    for engine, names in ENGINES.items():
        filename = names[0] + ('.exe' if platform == 'win' else '')
        destination = target / filename
        candidate = next((p for p in [destination] if p.is_file()), None)
        if candidate is None and (entry := pins.get(engine)):
            url, sha = entry.get('url', ''), entry.get('sha256', '')
            if not url.startswith('https://') or len(sha) != 64 or any(c not in '0123456789abcdef' for c in sha.lower()):
                raise RuntimeError(f'{engine} dependency must have a trusted HTTPS URL and pinned SHA-256')
            downloads = builds / 'CreativeSuite/SDKs/cfconverter/downloads'
            downloads.mkdir(parents=True, exist_ok=True)
            archive = downloads / (sha + '.archive')
            if not archive.exists() or hash_file(archive) != sha:
                with tempfile.NamedTemporaryFile(prefix='engine-', dir=downloads, delete=False) as stream:
                    partial = Path(stream.name)
                try:
                    with urlopen(Request(url, headers={'User-Agent': 'CinterForgeConverter/2026'}), timeout=90) as response, partial.open('wb') as out:
                        shutil.copyfileobj(response, out)
                    if hash_file(partial) != sha:
                        raise RuntimeError(f'Pinned SHA-256 mismatch: {engine}')
                    partial.replace(archive)
                finally:
                    partial.unlink(missing_ok=True)
            with tempfile.TemporaryDirectory(prefix='unpack-', dir=downloads) as temp:
                unpacked = Path(temp)
                _extract(archive, unpacked)
                binary = entry.get('binary', '')
                src = unpacked / binary
                if not binary or not src.is_file() or not src.resolve().is_relative_to(unpacked.resolve()):
                    raise RuntimeError(f'Missing pinned engine binary {engine}: {binary}')
                shutil.copy2(src, destination)
                destination.chmod(0o755)
            candidate = destination
        if candidate is None:
            # Existing installed SDKs are allowed for developer builds; their
            # identity is recorded and no download is claimed. Production
            # artifact closure must be independently verified at Stage/Test.
            binary = next((shutil.which(name + ('.exe' if platform == 'win' else '')) for name in names
                           if shutil.which(name + ('.exe' if platform == 'win' else ''))), None)
            if binary:
                candidate = Path(binary)
                # Do NOT copy a dynamically linked executable out of its SDK
                # and pretend its shared-library closure travels with it.
        if candidate is None:
            missing.append(engine)
        else:
            results[engine] = {'path': str(candidate.resolve()), 'sha256': hash_file(candidate),
                               'packaged': candidate.parent == target}
    record = {'schema': 'cinterforge.cfconverter.engines.v1', 'platform': platform,
              'engines': results, 'missing': missing}
    (target.parent / 'manifest.json').write_text(json.dumps(record, indent=2, sort_keys=True) + '\n')
    if strict and missing:
        raise RuntimeError(f'Missing {platform} Converter engines: {", ".join(missing)}. Pin prebuilt archives in {manifest}')
    return record
