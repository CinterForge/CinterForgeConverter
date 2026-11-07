"""Pinned browser runtime installation into shared sibling Builds (no repository vendor binaries)."""
from __future__ import annotations
import hashlib, json, os, shutil, tempfile, time
from pathlib import Path
from urllib.request import Request, urlopen


def digest(path: Path) -> str:
    """Hash a file with live byte progress when it is large enough to matter."""
    h = hashlib.sha256()
    size = path.stat().st_size
    processed = 0
    last = time.monotonic()
    if size >= 128 * 1024 * 1024:
        print(f'[CC] Verifying SHA-256: {path.name} ({size / 1048576:.1f} MiB)', flush=True)
    with path.open('rb') as source:
        while chunk := source.read(4 * 1024 * 1024):
            h.update(chunk)
            processed += len(chunk)
            now = time.monotonic()
            if size >= 128 * 1024 * 1024 and (now - last >= 3 or processed == size):
                print(f'[CC] SHA-256: {processed / 1048576:.1f} / '
                      f'{size / 1048576:.1f} MiB ({processed / size:.0%})', flush=True)
                last = now
    return h.hexdigest()


def ensure_browser(repo: Path, builds: Path, *, source: Path|None=None, offline: bool=False) -> Path:
    data=json.loads((repo/'build/browser-dependencies.json').read_text())
    target=builds/'Dependencies/Babylon'/data['version']
    target.mkdir(parents=True,exist_ok=True)
    for name,meta in data['assets'].items():
        out=target/name
        if out.is_file() and digest(out)==meta['sha256']:continue
        if out.exists():
            raise RuntimeError(f'Pinned Babylon file modified: {out}; refusing replacement')
        if source:
            candidate=source/name
            if not candidate.is_file():raise FileNotFoundError(f'Explicit Babylon source missing: {candidate}')
            if digest(candidate)!=meta['sha256']:raise RuntimeError(f'Pinned Babylon SHA mismatch: {candidate}')
            shutil.copy2(candidate,out)
        else:
            if offline:raise FileNotFoundError(f'Pinned Babylon missing under Builds: {out}')
            url=meta['url']
            if not url.startswith('https://'):raise RuntimeError('Untrusted Babylon URL')
            with tempfile.NamedTemporaryFile(dir=target, prefix='babylon-',delete=False) as tmp:
                partial=Path(tmp.name)
            try:
                with urlopen(Request(url,headers={'User-Agent':'CinterForgeConverter/2026'}),timeout=45) as response,partial.open('wb') as sink:
                    length = response.headers.get('Content-Length', '')
                    expected = int(length) if length.isdigit() else 0
                    downloaded = 0
                    last_report = time.monotonic()
                    print(f'[CC setup] Downloading browser asset: {name}', flush=True)
                    while chunk := response.read(1024 * 1024):
                        sink.write(chunk)
                        downloaded += len(chunk)
                        now = time.monotonic()
                        if now - last_report >= 2 or (expected and downloaded >= expected):
                            ratio = f' ({downloaded / expected:.0%})' if expected else ''
                            print(f'[CC setup] Browser {name}: {downloaded / 1048576:.1f} MiB{ratio}', flush=True)
                            last_report = now
                    if expected and expected != downloaded:
                        raise RuntimeError(f'Incomplete pinned Babylon download: {name}')
                if digest(partial)!=meta['sha256']:
                    raise RuntimeError(f'Babylon upstream content checksum mismatch for {name}; no unverified runtime allowed')
                partial.replace(out)
            finally:partial.unlink(missing_ok=True)
    (target/'manifest.json').write_text(json.dumps(data,sort_keys=True,indent=2)+'\n')
    return target
