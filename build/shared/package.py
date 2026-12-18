#!/usr/bin/env python3
"""Build cfconverter's Web UI and package verified native Converter binaries.

CraftMaster is a Minecraft format-handler collection, NOT a CLI executable.
Only the Converter executable is staged as a native backend. A platform release
is produced only after the actual platform build and smoke test have passed.
All generated state lives in sibling Builds, never in this source repository.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import shutil
import sqlite3
import stat
import zlib
from urllib.parse import quote, urlsplit
import tempfile
import time
import zipfile

VERSION = '2026'
KEY = 'cfconverter'
SCHEMA = 'cinterforge.cfconverter.v1'
PLATFORMS = {'mac': 'Converter', 'linux': 'Converter', 'win': 'Converter.exe'}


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


def _zip_tree(source: Path, output: Path) -> None:
    output.parent.mkdir(parents=True, exist_ok=True)
    pending = output.with_suffix('.zip.partial')
    try:
        with zipfile.ZipFile(pending, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
            files = sorted(p for p in source.rglob('*') if p.is_file())
            if not files:
                raise RuntimeError(f'Empty Converter release: {source}')
            for p in files:
                if p.is_symlink():
                    raise RuntimeError(f'Symlink not allowed in release: {p}')
                entry = zipfile.ZipInfo(source.name + '/' + p.relative_to(source).as_posix(), (2026, 1, 1, 0, 0, 0))
                entry.compress_type = zipfile.ZIP_DEFLATED
                entry.external_attr = (stat.S_IFREG | (0o755 if p.stat().st_mode & stat.S_IXUSR else 0o644)) << 16
                with p.open('rb') as reader, archive.open(entry, 'w', force_zip64=True) as writer:
                    shutil.copyfileobj(reader, writer, length=1024 * 1024)
        pending.replace(output)
    finally:
        pending.unlink(missing_ok=True)


def build_web(repo: Path, builds: Path, *, browser: Path | None = None, archive: bool = True) -> Path:
    """Stage the restored MediaEncoder, Blockify and asset-search UI with its local API.

    Installer UI and installers remain owned by CinterForgeOS, not this package.
    """
    frontend = repo / 'web'
    modules = ('CIFBlockify.js', 'CIFBlockifyPreview.js',
               'CIFBlockifyBatch.js', 'CIFBlockifyMinecraftServer.js')
    for name in modules:
        if not (frontend / 'ifplayer' / 'blockify' / name).is_file():
            raise RuntimeError(f'Missing Converter Blockify source: {name}')
    backend = repo / 'ConverterAPI.py'
    if not backend.is_file():
        raise RuntimeError(f'Missing Converter backend: {backend}')
    compile(backend.read_bytes(), str(backend), 'exec')
    for file in frontend.rglob('*'):
        if file.is_symlink():
            raise RuntimeError(f'Symlink forbidden in Converter source: {file}')
    has_ui = all((frontend / name).is_file() for name in ('index.html','MediaEncoder/app.js','formats.html'))
    dest = builds / 'CreativeSuite/Built/cfconverter/web' / VERSION
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent, prefix='cfconverter-web-') as tmp:
        candidate = Path(tmp) / VERSION
        shutil.copytree(frontend, candidate / 'frontend')
        shutil.copy2(backend, candidate / 'ConverterAPI.py')
        shutil.copy2(repo / 'ConverterLocalServer.py', candidate / 'ConverterLocalServer.py')
        (candidate / 'api').mkdir(exist_ok=True)
        shutil.copy2(repo / 'api/__init__.py', candidate / 'api/__init__.py')
        shutil.copy2(repo / 'api/asset_gallery.py', candidate / 'api/asset_gallery.py')
        shutil.copy2(repo / 'api/suite_formats.py', candidate / 'api/suite_formats.py')
        (candidate / 'build').mkdir(exist_ok=True)
        shutil.copy2(repo / 'build/browser-dependencies.json', candidate / 'build/browser-dependencies.json')
        if browser is not None:
            (candidate / 'frontend/vendor').mkdir(parents=True, exist_ok=True)
            for asset in ('babylon.js', 'babylonjs.loaders.min.js'):
                shutil.copy2(browser / asset, candidate / 'frontend/vendor' / asset)
        manifest = {'schema': SCHEMA, 'key': KEY, 'version': VERSION,
                    'frontend': 'frontend' if has_ui else None,
                    'blockify_browser_modules': list(modules),
                    'standalone_frontend': has_ui,
                    'backend': 'ConverterAPI.py', 'server': 'ConverterLocalServer.py',
                    'source_files': {file.relative_to(candidate).as_posix(): digest(file)
                                     for file in sorted(candidate.rglob('*')) if file.is_file()}}
        (candidate / 'manifest.json').write_text(json.dumps(manifest, sort_keys=True, indent=2)+'\n')
        previous = dest.with_name(dest.name+'.previous-build')
        if previous.exists():
            raise RuntimeError(f'Unreconciled Converter build: {previous}')
        if dest.exists():
            dest.rename(previous)
        try:
            candidate.rename(dest)
        except Exception:
            if previous.exists() and not dest.exists(): previous.rename(dest)
            raise
        if previous.exists(): shutil.rmtree(previous)
    if archive:
        _zip_tree(dest, builds / f'CreativeSuite/Zipped/CinterForgeConverter-Web-{VERSION}.zip')
    print(f'[cfconverter] BUILT restored Converter UI + local API: {dest}', flush=True)
    return dest


def package_platform(repo: Path, builds: Path, platform: str, *, profile: str = 'full') -> Path:
    """Stage a real native Converter executable with a native build/test receipt.

    FFmpeg, Assimp, ImageMagick, and CraftMaster Minecraft formats are engines
    exposed by Converter, not separate user-facing executables. Build validation
    happens in the owning platform pipeline before this packaging step.
    """
    if platform not in PLATFORMS:
        raise ValueError(f'Unknown Converter target: {platform}')
    if profile != 'full':
        raise ValueError(f'Unknown Converter package profile: {profile}')
    executable = PLATFORMS[platform]
    built = builds / 'CreativeSuite/Built/cfconverter' / platform / VERSION / 'Output'
    binary = built / executable
    provenance = built / 'build-receipt.json'
    if not binary.is_file() or binary.is_symlink() or not provenance.is_file():
        raise RuntimeError(f'cfconverter {platform} requires a verified native Converter build: {binary}, {provenance}')
    record = json.loads(provenance.read_text())
    if (record.get('key') != KEY or record.get('platform') != platform or
            record.get('sha256') != digest(binary) or record.get('test_status') != 'passed'):
        raise RuntimeError(f'Unverified Converter executable/receipt for {platform}: {provenance}')
    with binary.open('rb') as handle:
        header = handle.read(256)
    if platform == 'linux':
        native_format = header.startswith(b'\x7fELF')
    elif platform == 'mac':
        native_format = header[:4] in (b'\xcf\xfa\xed\xfe', b'\xfe\xed\xfa\xcf',
                                        b'\xca\xfe\xba\xbe', b'\xbe\xba\xfe\xca')
    else:
        pe_offset = int.from_bytes(header[0x3c:0x40], 'little') if len(header) >= 0x40 else -1
        native_format = (header.startswith(b'MZ') and 0 <= pe_offset <= len(header) - 4
                         and header[pe_offset:pe_offset+4] == b'PE\x00\x00')
    if not native_format:
        raise RuntimeError(f'Invalid native Converter binary format for {platform}: {binary}')
    if platform != 'win' and not binary.stat().st_mode & stat.S_IXUSR:
        raise RuntimeError(f'Converter is not executable: {binary}')
    if profile != 'full':
        raise ValueError(f'Unknown Converter package profile: {profile}')
    # Host PATH is permitted for development smoke, not distributable releases.
    # SDK assets must be independently cached and pinned under Builds.
    sdk = builds / 'CreativeSuite/SDKs/cfconverter' / platform
    sdk_manifest = sdk / 'manifest.json'
    if not sdk_manifest.is_file():
        raise RuntimeError(f'No packaged native engine manifest: {sdk_manifest}; run CC setup with pinned binaries')
    sdk_record = json.loads(sdk_manifest.read_text())
    sdk_engines = sdk_record.get('engines', {})
    for engine in ('ffmpeg','ffprobe','magick','assimp'):
        detail = sdk_engines.get(engine, {})
        path = sdk / 'Engines' / (engine + ('.exe' if platform == 'win' else ''))
        if not detail.get('packaged') or not path.is_file() or path.is_symlink() or digest(path) != detail.get('sha256'):
            raise RuntimeError(f'Unpackaged or unverified {engine} engine: {path}; use a pinned prebuilt release')
    if not record.get('release_ready', False):
        raise RuntimeError('Native Converter build is not complete: Minecraft, Assimp, ImageMagick and FFmpeg capabilities must pass acceptance')

    # A deployed Converter must ship its complete searchable catalog. It is
    # generated by Converter Setup, never acquired at application startup.
    search_db = builds / SEARCH_OUTPUT
    if not _search_ready(search_db):
        raise RuntimeError(f'cfconverter {platform} requires a complete unified search database; run setup: {search_db}')
    catalog_zip = builds / f'CreativeSuite/Zipped/CinterForgeConverter-Search-{VERSION}.zip'
    if not catalog_zip.is_file():
        raise RuntimeError(f'cfconverter {platform} requires a verified Converter Setup ZIP: {catalog_zip}')
    with zipfile.ZipFile(catalog_zip) as catalog:
        catalog_manifest = json.loads(catalog.read('ConverterSearch/manifest.json'))
    if catalog_manifest.get('schema') != SEARCH_SCHEMA or catalog_manifest.get('sha256') != digest(search_db):
        raise RuntimeError('Converter runtime search ZIP/SQLite hash mismatch; rerun cfconverter setup')
    if set(catalog_manifest.get('counts', {})) != set(SEARCH_SOURCES):
        raise RuntimeError('Incomplete Converter search catalog: all nine providers are required in a release')
    # The full Beta 1 database includes every record in all nine prepared indexes.
    # Its separate ZIP is allowed up to 2048 MiB; never drop providers to fit.
    if catalog_zip.stat().st_size > 2048 * 1024 * 1024:
        raise RuntimeError('Complete search database exceeds the 2048 MiB Beta 1 ZIP budget')
    destination = builds / 'CreativeSuite/Staged/cfconverter' / platform / VERSION
    destination.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=destination.parent, prefix='cfconverter-backend-') as temp:
        candidate = Path(temp) / VERSION
        candidate.mkdir()
        shutil.copy2(binary, candidate / executable)
        shutil.copy2(provenance, candidate / 'build-receipt.json')
        shutil.copy2(repo / 'ConverterAPI.py', candidate / 'ConverterAPI.py')
        (candidate / 'api').mkdir(exist_ok=True)
        shutil.copy2(repo / 'api/__init__.py', candidate / 'api/__init__.py')
        shutil.copy2(repo / 'api/asset_gallery.py', candidate / 'api/asset_gallery.py')
        shutil.copy2(repo / 'api/suite_formats.py', candidate / 'api/suite_formats.py')
        (candidate / 'build').mkdir(exist_ok=True)
        shutil.copy2(repo / 'build/browser-dependencies.json', candidate / 'build/browser-dependencies.json')
        shutil.copytree(sdk / 'Engines', candidate / 'Engines')
        shutil.copy2(sdk_manifest, candidate / 'Engines/manifest.json')
        (candidate / 'Databases/ConverterSearch').mkdir(parents=True)
        shutil.copy2(search_db, candidate / 'Databases/ConverterSearch/converter_search.db')
        (candidate / 'manifest.json').write_text(json.dumps({'schema': SCHEMA, 'key': KEY,
            'version': VERSION, 'platform': platform, 'converter_sha256': digest(binary),
            'search_schema': SEARCH_SCHEMA, 'search_sha256': digest(search_db)}, indent=2)+'\n')
        previous = destination.with_name(VERSION+'.previous-stage')
        if previous.exists():
            raise RuntimeError(f'Unreconciled staged backend: {previous}')
        if destination.exists(): destination.rename(previous)
        try: candidate.rename(destination)
        except Exception:
            if previous.exists() and not destination.exists(): previous.rename(destination)
            raise
        if previous.exists(): shutil.rmtree(previous)
    _zip_tree(destination, builds / f'CreativeSuite/Zipped/CinterForgeConverter-{platform}-{VERSION}.zip')
    return destination



# The canonical provider-owned databases remain build inputs under
# Builds/Databases. Converter Setup produces ONE read-only runtime search DB.
SEARCH_SCHEMA = 'cinterforge.cfconverter.search.v2'
SEARCH_SOURCES = {
    'pd12m': 'PD12MSearch/pd12m_index.db',
    'objaverse': 'ObjaverseSearch/objaverse_index.db',
    'polyhaven': 'PolyhavenSearch/polyhaven_index.db',
    'openclipart': 'OpenclipartSearch/openclipart_index.db',
    'heroicons': 'HeroiconsSearch/heroicons_index.db',
    'lucide': 'LucideSearch/lucide_index.db',
    'kenney': 'KenneySearch/kenney_index.db',
    'incompetech': 'IncompetechSearch/incompetech_index.db',
    'mixamo': 'MixamoSearch/mixamo_index.db',
}
SEARCH_OUTPUT = 'Databases/ConverterSearch/converter_search.db'


def _search_ready(path: Path, *, progress: bool = False) -> bool:
    if not path.is_file():
        return False
    try:
        with sqlite3.connect(f'file:{path.resolve().as_posix()}?mode=ro', uri=True) as db:
            # The first full validation may scan several GiB. Give the user
            # periodic activity reports rather than silently hanging in SQLite.
            if progress:
                began = time.monotonic()
                last = began

                def report() -> int:
                    nonlocal last
                    now = time.monotonic()
                    if now - last >= 5:
                        print(f'[cfconverter setup] Validating SQLite: '
                              f'{now - began:.0f}s elapsed', flush=True)
                        last = now
                    return 0

                db.set_progress_handler(report, 100_000)
            meta = dict(db.execute('SELECT key,value FROM meta'))
            return (meta.get('schema') == SEARCH_SCHEMA and meta.get('complete') == '1'
                    and int(meta.get('count', '-1')) > 0
                    and int(db.execute('SELECT count(*) FROM assets').fetchone()[0]) == int(meta['count'])
                    and db.execute('PRAGMA quick_check(1)').fetchone()[0] == 'ok')
    except (OSError, sqlite3.Error, ValueError, KeyError):
        return False


def _source_rows(provider: str, db: sqlite3.Connection):
    """Iterate provider catalogs without materializing large PD12M/Objaverse data."""
    def columns(table):
        return {row[1] for row in db.execute(f'PRAGMA table_info({table})')}

    def pick(available, *names, fallback="''"):
        return next((name for name in names if name in available), fallback)

    if provider == 'pd12m':
        query = ("SELECT sample_id,caption,source,mime_type,license,image_url "
                 "FROM images WHERE caption <> '' AND sample_id <> ''")
        for asset_id, title, desc, mime, license_name, url in db.execute(query):
            yield (asset_id, title, desc, mime, license_name, '', url, url, '', '', '', None)
    elif provider == 'mixamo':
        available = {row[0] for row in db.execute("SELECT name FROM sqlite_master WHERE type='table'")}
        if 'animations' in available:
            for asset_id, prompt, description, search_text in db.execute(
                    'SELECT motion_id,prompt,description,text FROM animations'):
                yield (asset_id, prompt or '', description or '', 'application/x-mixamo-animation',
                       '', '', '', '', 'animation', '', search_text or '', None)
        if 'characters' in available:
            for asset_id, name in db.execute('SELECT character_id,name FROM characters'):
                yield (asset_id, name or '', '', 'model/x-mixamo-character',
                       '', '', '', '', 'character', '', '', None)
    else:
        c = columns('assets')
        if not c:
            raise RuntimeError(f'Provider {provider} has no assets table')
        if provider == 'objaverse':
            uid = pick(c, 'uid', 'id', fallback='CAST(rowid AS TEXT)')
            title = pick(c, 'name', 'title')
            desc = pick(c, 'description')
            tags = pick(c, 'tags')
            category = pick(c, 'categories')
            url = pick(c, 'viewer_url', 'source_url', 'source_uri', 'uri', 'url')
            thumb = pick(c, 'thumbnail_url', 'preview_url', 'image_url', 'thumb_url')
            licensed = ' WHERE commercial_ok=1' if 'commercial_ok' in c else ''
            query = (f'SELECT {uid},{title},{desc},{pick(c,"license")},'
                     f'{pick(c,"creator")},{url},{thumb},{tags},{category} '
                     f'FROM assets{licensed}')
            for asset_id, name, description, license_name, creator, src, preview, tag, cat in db.execute(query):
                yield (asset_id, name, description, 'model/3d', license_name, creator,
                       src, preview, 'model', cat, tag, None)
        elif provider == 'polyhaven':
            for row in db.execute('SELECT id,title,description,license,creator,source_url,'
                                  'thumbnail_url,asset_type,category,tags FROM assets'):
                asset_id, title, description, license_name, creator, src, thumb, kind, cat, tags = row
                yield (asset_id, title, description, 'image/png', license_name, creator,
                       src, thumb, kind, cat, tags, None)
        else:
            # The openclipart SVG source is zlib-compressed in the same runtime
            # DB so the existing asset preview need not download another archive.
            svg_col = 'svg' if provider == 'openclipart' and 'svg' in c else "''"
            for asset_id, title, desc, url, local_path, mime, license_name, creator, src, svg in db.execute(
                    'SELECT id,title,description,url,local_path,mime_type,license,creator,source_url,'
                    + svg_col + ' FROM assets'):
                if provider == 'openclipart':
                    url = ''  # Served from the bundled compressed SVG payload.
                if not url and local_path and provider in ('heroicons', 'lucide', 'kenney'):
                    roots = {
                        'heroicons': 'https://raw.githubusercontent.com/tailwindlabs/heroicons/master/',
                        'lucide': 'https://raw.githubusercontent.com/lucide-icons/lucide/main/',
                        'kenney': 'https://raw.githubusercontent.com/Calinou/kenney-ui-audio/master/',
                    }
                    local = Path(local_path)
                    if not local.is_absolute() and '..' not in local.parts:
                        url = roots[provider] + quote(local.as_posix(), safe='/')
                yield (asset_id, title, desc, mime, license_name, creator,
                       src or url, url, '', '', '', svg if provider == 'openclipart' else None)




def _search_header_ready(path: Path) -> bool:
    """Read minimal metadata when an already-SHA-verified file is unchanged.

    The filesystem fingerprint is authoritative only for detecting change. A
    new or modified database must still pass the full integrity/SHA checks.
    """
    try:
        with sqlite3.connect(f'file:{path.resolve().as_posix()}?mode=ro', uri=True) as db:
            meta = dict(db.execute('SELECT key,value FROM meta'))
            return (meta.get('schema') == SEARCH_SCHEMA and meta.get('complete') == '1'
                    and int(meta.get('count', '0')) > 0
                    and {name for (name,) in db.execute('SELECT name FROM providers')}
                        == set(SEARCH_SOURCES))
    except (OSError, sqlite3.Error, ValueError):
        return False


def _search_reuse_fingerprint(database: Path, catalog_zip: Path, inputs: dict) -> dict:
    """A cheap change detector *after* the initial SHA-256 validation.

    File identity, size and nanosecond mtimes detect normal changes without
    re-reading 5+ GiB on every Setup. This is not a substitute for an explicit
    integrity audit if the filesystem cannot be trusted.
    """
    def identity(path: Path) -> list[int]:
        stat = path.stat()
        return [stat.st_dev, stat.st_ino, stat.st_size, stat.st_mtime_ns]
    return {'database': identity(database), 'archive': identity(catalog_zip),
            'providers': {name: identity(path) for name, path in inputs.items()}}


def _write_search_reuse_receipt(path: Path, *, fingerprint: dict, sha256: str) -> None:
    """Write only after the catalog hash is proven, replacing atomically."""
    pending = path.with_suffix('.json.tmp')
    try:
        pending.write_text(json.dumps({'schema': 'converter-search-reuse-v1',
                                       'fingerprint': fingerprint,
                                       'sha256': sha256}, sort_keys=True) + '\n')
        pending.replace(path)
    finally:
        pending.unlink(missing_ok=True)


def _zip_search_with_progress(source: Path, archive: zipfile.ZipFile) -> None:
    """Compress the actual SQLite database with live input-byte progress."""
    size = source.stat().st_size
    copied = 0
    last_report = time.monotonic()
    name = 'ConverterSearch/converter_search.db'
    info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
    info.compress_type = zipfile.ZIP_DEFLATED
    print(f'[cfconverter setup] Compressing SQLite: {size / 1048576:.1f} MiB input', flush=True)
    with source.open('rb') as reader, archive.open(info, 'w', force_zip64=True) as writer:
        while chunk := reader.read(4 * 1024 * 1024):
            writer.write(chunk)
            copied += len(chunk)
            now = time.monotonic()
            if now - last_report >= 3 or copied == size:
                print(f'[cfconverter setup] ZIP: {copied / 1048576:.1f} / '
                      f'{size / 1048576:.1f} MiB ({copied / size:.0%})', flush=True)
                last_report = now


def build_search(builds: Path, *, providers=None, target_mib: int = 2048) -> Path:
    """Build a single compact read-only runtime DB from existing source indexes.

    No source index is altered. Every requested provider must exist; a missing
    index is a hard error, rather than silently publishing incomplete search.
    Temporary/output files are restricted to the sibling Builds directory.
    """
    if target_mib < 1:
        raise ValueError('ZIP target must be at least 1 MiB')
    providers = tuple(providers) if providers is not None else tuple(SEARCH_SOURCES)
    if not providers or len(set(providers)) != len(providers) or any(p not in SEARCH_SOURCES for p in providers):
        raise ValueError('Invalid or duplicated search provider list')
    databases = builds / 'Databases'
    inputs = {p: databases / SEARCH_SOURCES[p] for p in providers}
    missing = [str(path) for path in inputs.values() if not path.is_file()]
    if missing:
        raise FileNotFoundError('Converter Setup requires prepared source indexes: ' + '; '.join(missing))
    # Avoid rebuilding a multi-gigabyte FTS catalog on every normal Setup.
    # The separate distribution ZIP is a receipt for the exact live SQLite.
    # Producer indexes newer than the catalog invalidate this cheap reuse path.
    destination = builds / SEARCH_OUTPUT
    catalog_zip = builds / f'CreativeSuite/Zipped/CinterForgeConverter-Search-{VERSION}.zip'
    reuse_receipt = destination.with_suffix('.reuse.json')
    print('[cfconverter setup] Checking reusable search catalog...', flush=True)
    if destination.is_file() and catalog_zip.is_file():
        try:
            with zipfile.ZipFile(catalog_zip) as catalog_archive:
                receipt = json.loads(catalog_archive.read('ConverterSearch/manifest.json'))
            exact_providers = set(receipt.get('counts', {})) == set(providers)
            inputs_unchanged = all(source.stat().st_mtime_ns <= destination.stat().st_mtime_ns
                                   for source in inputs.values())
            within_budget = catalog_zip.stat().st_size <= target_mib * 1024 * 1024
            if receipt.get('schema') == SEARCH_SCHEMA and exact_providers and inputs_unchanged and within_budget:
                fingerprint = _search_reuse_fingerprint(destination, catalog_zip, inputs)
                valid_receipt = False
                if reuse_receipt.is_file():
                    cache = json.loads(reuse_receipt.read_text())
                    valid_receipt = (cache.get('schema') == 'converter-search-reuse-v1'
                                     and cache.get('fingerprint') == fingerprint
                                     and cache.get('sha256') == receipt.get('sha256'))
                if not valid_receipt:
                    # Existing first-time installs get a one-time full-file
                    # integrity verification, not another 13M-row FTS rebuild.
                    print('[cfconverter setup] Verifying existing SQLite SHA-256 '
                          '(one-time cache initialization)...', flush=True)
                    valid_receipt = (_search_ready(destination, progress=True)
                                     and receipt.get('sha256') == digest(destination))
                    if valid_receipt:
                        _write_search_reuse_receipt(reuse_receipt,
                                                    fingerprint=fingerprint,
                                                    sha256=receipt['sha256'])
                if valid_receipt and _search_header_ready(destination):
                    print(f'[cfconverter setup] Reusing verified unified catalog: {destination} '
                          f'({catalog_zip.stat().st_size / 1048576:.1f} MiB ZIP)', flush=True)
                    return destination
        except (OSError, KeyError, ValueError, zipfile.BadZipFile, json.JSONDecodeError):
            pass  # Continue with a safe rebuild, preserving the last good catalog.
    intermediate = builds / 'Intermediates/cfconverter/search'
    intermediate.mkdir(parents=True, exist_ok=True)
    destination = builds / SEARCH_OUTPUT
    destination.parent.mkdir(parents=True, exist_ok=True)
    print('[cfconverter setup] Source indexes changed; generating unified catalog...', flush=True)
    with tempfile.TemporaryDirectory(prefix='search-', dir=intermediate) as temporary:
        working = Path(temporary) / 'converter_search.db'
        db = sqlite3.connect(working)
        try:
            db.executescript("""
                PRAGMA page_size=8192;
                PRAGMA journal_mode=OFF;
                PRAGMA synchronous=OFF;
                PRAGMA temp_store=FILE;
                CREATE TABLE meta(key TEXT PRIMARY KEY,value TEXT NOT NULL) WITHOUT ROWID;
                CREATE TABLE providers(id INTEGER PRIMARY KEY,name TEXT UNIQUE NOT NULL, count INTEGER NOT NULL);
                CREATE TABLE url_bases(id INTEGER PRIMARY KEY,prefix TEXT UNIQUE NOT NULL);
                CREATE TABLE assets(
                    rowid INTEGER PRIMARY KEY,
                    provider INTEGER NOT NULL,
                    asset_id TEXT NOT NULL,
                    title TEXT NOT NULL,
                    description TEXT NOT NULL,
                    mime_type TEXT NOT NULL,
                    license TEXT NOT NULL,
                    creator TEXT NOT NULL,
                    source_base INTEGER,source_tail TEXT NOT NULL,
                    thumb_base INTEGER,thumb_tail TEXT NOT NULL,
                    kind TEXT NOT NULL,category TEXT NOT NULL
                );
                CREATE INDEX assets_provider_rowid ON assets(provider,rowid);
                CREATE TABLE svg_payloads(asset INTEGER PRIMARY KEY,deflated BLOB NOT NULL);
                CREATE VIRTUAL TABLE asset_fts USING fts5(
                    title,description,tags,content='',detail=none,columnsize=0,
                    tokenize='unicode61 remove_diacritics 2'
                );
            """)
            counts = {}
            bases = {}
            ordinal = 0
            def split_url(value):
                value = str(value or '').strip()
                parsed = urlsplit(value)
                if parsed.scheme.lower() not in ('https', 'http') or not parsed.netloc:
                    return None, ''
                prefix = f'{parsed.scheme.lower()}://{parsed.netloc}/'
                if prefix not in bases:
                    ident = len(bases) + 1
                    db.execute('INSERT INTO url_bases(id,prefix) VALUES(?,?)', (ident, prefix))
                    bases[prefix] = ident
                suffix = parsed.path.lstrip('/')
                if parsed.query:
                    suffix += '?' + parsed.query
                if parsed.fragment:
                    suffix += '#' + parsed.fragment
                return bases[prefix], suffix

            start_time = time.monotonic()
            for provider_id, provider in enumerate(providers, 1):
                source = inputs[provider]
                print(f'[cfconverter setup] Indexing {provider_id}/{len(providers)}: {provider}', flush=True)
                last_index_report = time.monotonic()
                with sqlite3.connect(f'file:{source.resolve().as_posix()}?mode=ro', uri=True) as upstream:
                    upstream.execute('PRAGMA query_only=ON')
                    batched = []
                    fts = []
                    payloads = []
                    count = 0
                    for (asset_id, title, desc, mime, license_name, creator, src, preview,
                         kind, cat, tags, svg) in _source_rows(provider, upstream):
                        if not asset_id or not title:
                            continue
                        ordinal += 1
                        count += 1
                        src_base, src_tail = split_url(src)
                        thumb_base, thumb_tail = split_url(preview)
                        title = str(title)
                        description = str(desc or '')
                        batched.append((ordinal, provider_id, str(asset_id), title, description,
                                        str(mime or ''), str(license_name or ''), str(creator or ''),
                                        src_base, src_tail, thumb_base, thumb_tail,
                                        str(kind or ''), str(cat or '')))
                        fts.append((ordinal, title, description, str(tags or '') + ' ' + str(cat or '')))
                        if svg:
                            payloads.append((ordinal, zlib.compress(str(svg).encode('utf-8'), 9)))
                        if len(batched) >= 4000:
                            db.executemany('INSERT INTO assets VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)', batched)
                            db.executemany('INSERT INTO asset_fts(rowid,title,description,tags) VALUES(?,?,?,?)', fts)
                            if payloads:
                                db.executemany('INSERT INTO svg_payloads VALUES(?,?)', payloads)
                            batched.clear(); fts.clear(); payloads.clear()
                            now = time.monotonic()
                            if now - last_index_report >= 3:
                                print(f'[cfconverter setup] {provider}: {count:,} rows, '
                                      f'{ordinal:,} total ({now - start_time:.0f}s)', flush=True)
                                last_index_report = now
                    if batched:
                        db.executemany('INSERT INTO assets VALUES(?,?,?,?,?,?,?,?,?,?,?,?,?,?)', batched)
                        db.executemany('INSERT INTO asset_fts(rowid,title,description,tags) VALUES(?,?,?,?)', fts)
                        if payloads:
                            db.executemany('INSERT INTO svg_payloads VALUES(?,?)', payloads)
                if not count:
                    raise RuntimeError(f'Provider index has zero deployable search records: {provider}: {source}')
                counts[provider] = count
                db.execute('INSERT INTO providers(id,name,count) VALUES(?,?,?)', (provider_id, provider, count))
                db.commit()
                print(f'[cfconverter setup] {provider}: {count:,} search records', flush=True)
            db.execute("INSERT INTO asset_fts(asset_fts,rank) VALUES('rank', 'bm25(1.0,0.6,0.3)')")
            print('[cfconverter setup] Optimizing full-text index (SQLite FTS5)...', flush=True)
            optimization_started = time.monotonic()
            last_optimization_report = optimization_started

            def optimization_progress() -> int:
                nonlocal last_optimization_report
                now = time.monotonic()
                if now - last_optimization_report >= 5:
                    print(f'[cfconverter setup] Optimizing FTS5: '
                          f'{now - optimization_started:.0f}s elapsed', flush=True)
                    last_optimization_report = now
                return 0

            db.set_progress_handler(optimization_progress, 100_000)
            try:
                db.execute("INSERT INTO asset_fts(asset_fts) VALUES('optimize')")
            finally:
                db.set_progress_handler(None, 0)
            print(f'[cfconverter setup] FTS5 optimized '
                  f'in {time.monotonic() - optimization_started:.1f}s', flush=True)
            db.executemany('INSERT INTO meta(key,value) VALUES(?,?)', [
                ('schema', SEARCH_SCHEMA), ('complete', '1'), ('count', str(ordinal)),
                ('providers', json.dumps(counts, sort_keys=True)),
                ('source_kind', 'metadata-only; compressed Openclipart SVG previews'),
                ('read_only', '1'),
            ])
            db.commit()
        finally:
            db.close()
        with sqlite3.connect(working) as check:
            if check.execute('PRAGMA quick_check(1)').fetchone()[0] != 'ok':
                raise RuntimeError('Unified search SQLite integrity check failed')
        if not _search_ready(working):
            raise RuntimeError('Unified search database was not complete')
        # Validate BOTH artifacts and the requested compact-size budget BEFORE
        # replacing a previously successful deployed search database.
        zip_dest = builds / f'CreativeSuite/Zipped/CinterForgeConverter-Search-{VERSION}.zip'
        manifest = {'schema': SEARCH_SCHEMA, 'version': VERSION, 'counts': counts,
                    'sha256': digest(working), 'sqlite_bytes': working.stat().st_size,
                    'target_zip_mib': target_mib}
        zip_dest.parent.mkdir(parents=True, exist_ok=True)
        partial = zip_dest.with_suffix('.zip.partial')
        try:
            with zipfile.ZipFile(partial, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9,
                                 allowZip64=True) as z:
                _zip_search_with_progress(working, z)
                z.writestr('ConverterSearch/manifest.json', json.dumps(manifest, indent=2, sort_keys=True) + '\n')
            zip_mib = partial.stat().st_size / (1024 * 1024)
            if zip_mib > target_mib:
                raise RuntimeError(f'Unified search ZIP {zip_mib:.1f} MiB exceeds the configured {target_mib} MiB budget; previous catalog preserved')
            working.replace(destination)
            partial.replace(zip_dest)
            _write_search_reuse_receipt(reuse_receipt,
                                        fingerprint=_search_reuse_fingerprint(destination, zip_dest, inputs),
                                        sha256=manifest['sha256'])
        finally:
            partial.unlink(missing_ok=True)
    print(f'[cfconverter setup] unified search DB={destination} '
          f'rows={ordinal:,} sqlite={destination.stat().st_size / 1048576:.1f} MiB '
          f'ZIP={zip_mib:.1f} MiB target={target_mib} MiB', flush=True)
    return destination

def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['web', 'platform', 'setup'])
    parser.add_argument('--platform', choices=sorted(PLATFORMS))
    parser.add_argument('--providers', nargs='+', choices=tuple(SEARCH_SOURCES), help='Explicit source subset for testing; default requires every provider')
    parser.add_argument('--target-mib', type=int, default=2048)
    parser.add_argument('--repo-root', type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument('--builds', type=Path)
    args = parser.parse_args()
    repo = args.repo_root.resolve()
    builds = (args.builds or repo.parent / 'Builds').resolve()
    if args.action == 'web':
        build_web(repo, builds)
    elif args.action == 'setup':
        build_search(builds, providers=args.providers, target_mib=args.target_mib)
    else:
        if not args.platform: parser.error('--platform is required for a platform backend')
        package_platform(repo, builds, args.platform)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
