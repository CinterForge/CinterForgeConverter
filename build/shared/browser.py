"""Pinned browser runtime installation into shared sibling Builds (no repository vendor binaries)."""
from __future__ import annotations
import hashlib, json, os, shutil, tempfile
from pathlib import Path
from urllib.request import Request, urlopen


def digest(path: Path) -> str:
    h=hashlib.sha256()
    with path.open('rb') as src:
        for chunk in iter(lambda:src.read(1024*1024),b''):h.update(chunk)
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
                    shutil.copyfileobj(response,sink)
                if digest(partial)!=meta['sha256']:
                    raise RuntimeError(f'Babylon upstream content checksum mismatch for {name}; no unverified runtime allowed')
                partial.replace(out)
            finally:partial.unlink(missing_ok=True)
    (target/'manifest.json').write_text(json.dumps(data,sort_keys=True,indent=2)+'\n')
    return target
