"""Converter Setup authority for searchable provider-index generation.

The existing producer implementations still live in Server until extracted;
invoke them, never duplicate their SQL or acquisition algorithms here.
Produced databases remain under Builds/Databases and are never destroyed.
"""
from __future__ import annotations

from pathlib import Path
import sqlite3
import subprocess
import sys

from .package import SEARCH_SOURCES


def _ready(path: Path) -> bool:
    if not path.is_file() or path.stat().st_size < 4096:
        return False
    try:
        with sqlite3.connect(f'file:{path.resolve().as_posix()}?mode=ro', uri=True) as db:
            return (db.execute('PRAGMA quick_check(1)').fetchone()[0] == 'ok'
                    and db.execute("SELECT COUNT(*) FROM sqlite_master WHERE type='table'").fetchone()[0] > 0)
    except sqlite3.Error:
        return False


def ensure(repo: Path, builds: Path, *, prepared_only: bool = False) -> None:
    scripts = repo.parent / 'CinterForgeServer/cf/build_cinterforge/indexing'
    paths = {name: builds / 'Databases' / rel for name, rel in SEARCH_SOURCES.items()}
    for provider, target in paths.items():
        if _ready(target):
            print(f'[CC setup] Reusing {provider}: {target}', flush=True)
            continue
        if prepared_only:
            raise FileNotFoundError(f'{provider} source index missing: {target}')
        producer = scripts / f'build_{provider}_index.py'
        if not producer.is_file():
            raise RuntimeError(f'No producer for {provider} in canonical CinterForgeServer: {producer}')
        print(f'[CC setup] Preparing {provider} using canonical producer: {producer}', flush=True)
        args = [sys.executable, '-u', str(producer)]
        if provider in ('pd12m', 'mixamo', 'polyhaven'):
            args += ['--output', str(target)]
        # The other original producers obtain output via centralized CinterIO.
        # Do not rewrite them here or silently create a second database.
        subprocess.run(args, cwd=repo.parent, check=True)
        if not _ready(target):
            raise RuntimeError(f'{provider} producer returned without a usable index: {target}')
