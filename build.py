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
import subprocess
import sys
import zlib
from urllib.parse import quote, urlsplit
import tempfile
import zipfile

VERSION = '2026'
KEY = 'cfconverter'
SCHEMA = 'cinterforge.cfconverter.v1'
PLATFORMS = {'mac': 'Converter', 'linux': 'Converter', 'win': 'Converter.exe'}


def digest(path: Path) -> str:
    h = hashlib.sha256()
    with path.open('rb') as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(chunk)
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


def build_web(repo: Path, builds: Path) -> Path:
    """Copy the authored UI, format browser and standalone Python API to Built."""
    frontend = repo / 'web'
    for path in ('index.html', 'app.js', 'formats.html'):
        if not (frontend / path).is_file():
            raise RuntimeError(f'Missing Converter frontend source: {path}')
    # Browser-side Blockify/voxelization implementations belong to Converter,
    # not to the IFPlayer source tree. The one integrated WebApp serves these
    # classes from /creative-suite/media-encoder/ifplayer/blockify/.
    for name in ('CIFBlockify.js', 'CIFBlockifyPreview.js',
                 'CIFBlockifyBatch.js', 'CIFBlockifyMinecraftServer.js'):
        if not (frontend / 'ifplayer' / 'blockify' / name).is_file():
            raise RuntimeError(f'Missing Converter Blockify source: {name}')
    backend = repo / 'ConverterAPI.py'
    if not backend.is_file():
        raise RuntimeError(f'Missing Converter backend: {backend}')
    # A Python syntax check is meaningful for the portable bridge.
    compile(backend.read_bytes(), str(backend), 'exec')
    for file in frontend.rglob('*'):
        if file.is_symlink():
            raise RuntimeError(f'Symlink forbidden in Converter source: {file}')
    dest = builds / 'CreativeSuite/Built/cfconverter/web' / VERSION
    dest.parent.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent, prefix='cfconverter-web-') as tmp:
        candidate = Path(tmp) / VERSION
        shutil.copytree(frontend, candidate / 'frontend')
        shutil.copy2(backend, candidate / 'ConverterAPI.py')
        manifest = {'schema': SCHEMA, 'key': KEY, 'version': VERSION,
                    'frontend': 'frontend', 'backend': 'ConverterAPI.py',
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
    _zip_tree(dest, builds / f'CreativeSuite/Zipped/CinterForgeConverter-Web-{VERSION}.zip')
    print(f'[cfconverter] BUILT frontend + Python bridge: {dest}', flush=True)
    return dest


def package_platform(repo: Path, builds: Path, platform: str) -> Path:
    """Stage a real native Converter executable with a native build/test receipt.

    FFmpeg, Assimp, ImageMagick, and CraftMaster Minecraft formats are engines
    exposed by Converter, not separate user-facing executables. Build validation
    happens in the owning platform pipeline before this packaging step.
    """
    if platform not in PLATFORMS:
        raise ValueError(f'Unknown Converter target: {platform}')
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


# Build-only dependencies for provider acquisition and indexing. These belong
# to the host producer interpreter, not the shipped RuntimeEnv.
DATABASE_DEPENDENCIES = (
    ('pyarrow', 'pyarrow.parquet', 'pyarrow==19.0.1'),
    ('objaverse', 'objaverse', 'objaverse==0.1.7'),
    ('huggingface_hub', 'huggingface_hub', 'huggingface_hub==0.34.4'),
)


def setup_database_dependencies() -> None:
    """Provision missing producer modules once in the selected host Python."""
    from importlib.util import find_spec

    missing = [package for module, _, package in DATABASE_DEPENDENCIES
               if find_spec(module) is None]
    if missing:
        subprocess.run([sys.executable, '-m', 'pip', '--disable-pip-version-check',
                        '--no-input', 'install', *missing], check=True)
    verify_database_dependencies()


def verify_database_dependencies() -> None:
    """Fail before downloading metadata if the producer Python is incomplete."""
    imports = '; '.join(f'import {module}' for _, module, _ in DATABASE_DEPENDENCIES)
    subprocess.run([sys.executable, '-B', '-c', imports], check=True)
    print('[Converter databases] Host Python dependencies verified', flush=True)


def _provider_command(repo: Path, builds: Path, provider: str) -> list[str]:
    source = repo / 'build/data/indexing' / f'build_{provider}_index.py'
    if not source.is_file():
        raise FileNotFoundError(f'Missing Converter provider builder: {source}')
    return [sys.executable, '-B', str(source), '--output',
            str(builds / 'Databases' / SEARCH_SOURCES[provider])]


def _mixamo_needs_metadata_upgrade(output: Path) -> bool:
    """Recognize only a completed legacy index; corruption is not migration."""
    with sqlite3.connect(output.resolve().as_uri() + '?mode=ro', uri=True) as db:
        meta = dict(db.execute('SELECT key,value FROM meta'))
        if meta.get('schema') not in ('cinterforge.mixamo-search-index.v3',
                                     'cinterforge.mixamo-search-index.v4'):
            return False
        if meta.get('complete') != '1':
            return False
        if meta.get('schema') == 'cinterforge.mixamo-search-index.v4' and meta.get('revision') not in (None, '', 'unknown'):
            return False
        animations = db.execute('SELECT COUNT(*) FROM animations').fetchone()[0]
        characters = db.execute('SELECT COUNT(*) FROM characters').fetchone()[0]
        return animations > 2000 and characters > 50


def build_provider_indexes(repo: Path, builds: Path, *, verify_only: bool = False) -> None:
    """Build or validate each independent database using its existing owner.

    Missing indexes are acquired once. Existing indexes must pass their own
    readiness probe; corrupt inputs are never silently replaced. The two
    dataset-backed indexes acquire their original pinned source subsets only
    when necessary. No unified DB or model training is needed by Plugins.
    """
    if not verify_only:
        verify_database_dependencies()
    import os
    environment = dict(os.environ, CINTER_BUILDS_ROOT=str(builds),
                       PYTHONDONTWRITEBYTECODE='1')
    server = repo.parent / 'CinterForgeServer'
    environment['PYTHONPATH'] = os.pathsep.join([str(server), environment.get('PYTHONPATH', '')])
    # Keep the Objaverse library's cache outside source checkouts.
    environment.setdefault('XDG_CACHE_HOME', str(builds / 'Intermediates/Converter/Cache'))
    helper = repo.parent / 'CinterForgePlugins/pipeline/setup/models/huggingface_snapshot_subset.py'
    for provider, relative in SEARCH_SOURCES.items():
        output = builds / 'Databases' / relative
        command = _provider_command(repo, builds, provider)
        print(f'[Converter databases] {provider}: {output}', flush=True)
        upgrade = (not verify_only and provider == 'mixamo' and output.is_file()
                   and _mixamo_needs_metadata_upgrade(output))
        if upgrade:
            print(f'[Converter databases] Upgrading legacy Mixamo metadata index: {output}', flush=True)
        if not verify_only and (not output.is_file() or upgrade):
            if provider in ('pd12m', 'mixamo'):
                dataset = 'PD12M' if provider == 'pd12m' else 'Mixamo'
                checkout = builds / 'InteractiveFiction/MaintainerTools' / dataset / 'repo'
                if provider == 'pd12m':
                    training = subprocess.run(command + ['--has-training-source'], env=environment, cwd=repo, check=False)
                    if training.returncode not in (0, 1):
                        training.check_returncode()
                    if training.returncode == 1:
                        subprocess.run([sys.executable, '-B', str(helper), '--repo-id', 'Spawning/PD12M',
                                        '--revision', 'cc777e23d7ec85bc1fb62f135b2305427917a88c',
                                        '--local-dir', str(checkout), '--allow', 'metadata/*.parquet',
                                        '--min-files', '124'], env=environment, cwd=repo, check=True)
                    command += ['--metadata-root', str(checkout / 'metadata')]
                else:
                    subprocess.run([sys.executable, '-B', str(helper), '--repo-id', 'Linzhan/Mixamo-Animations-Characters',
                                    '--revision', '7f134bc734557b1d9516cb476d25ea1f577e45c1',
                                    '--local-dir', str(checkout), '--allow', 'characters.csv',
                                    '--record-repo-files',
                                    '--allow', 'animation_motion_frames.json', '--allow', 'animation_motion_prompts.json',
                                    '--min-files', '3', '--max-workers', '1'], env=environment, cwd=repo, check=True)
                    command += ['--repo', str(checkout)]
                    if upgrade:
                        command.append('--force')
            subprocess.run(command, env=environment, cwd=repo, check=True)
        if not output.is_file() or output.stat().st_size < 4096:
            raise RuntimeError(f'Missing or incomplete {provider} database: {output}')
        subprocess.run(_provider_command(repo, builds, provider) + ['--check-ready'],
                       env=environment, cwd=repo, check=True)


def _search_ready(path: Path) -> bool:
    if not path.is_file():
        return False
    try:
        with sqlite3.connect(f'file:{path.resolve().as_posix()}?mode=ro', uri=True) as db:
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
    intermediate = builds / 'Intermediates/cfconverter/search'
    intermediate.mkdir(parents=True, exist_ok=True)
    destination = builds / SEARCH_OUTPUT
    destination.parent.mkdir(parents=True, exist_ok=True)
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

            for provider_id, provider in enumerate(providers, 1):
                source = inputs[provider]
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
            db.execute("INSERT INTO asset_fts(asset_fts) VALUES('optimize')")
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
        # A checked, immutable SQLite file is safe to rename atomically. No
        # deletion of provider indexes, caches or training data.
        working.replace(destination)
    zip_dest = builds / f'CreativeSuite/Zipped/CinterForgeConverter-Search-{VERSION}.zip'
    manifest = {'schema': SEARCH_SCHEMA, 'version': VERSION, 'counts': counts,
                'sha256': digest(destination), 'sqlite_bytes': destination.stat().st_size,
                'target_zip_mib': target_mib}
    zip_dest.parent.mkdir(parents=True, exist_ok=True)
    partial = zip_dest.with_suffix('.zip.partial')
    try:
        with zipfile.ZipFile(partial, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=9,
                             allowZip64=True) as z:
            z.write(destination, 'ConverterSearch/converter_search.db', compress_type=zipfile.ZIP_DEFLATED)
            z.writestr('ConverterSearch/manifest.json', json.dumps(manifest, indent=2, sort_keys=True) + '\n')
        partial.replace(zip_dest)
    finally:
        partial.unlink(missing_ok=True)
    zip_mib = zip_dest.stat().st_size / (1024 * 1024)
    print(f'[cfconverter setup] unified search DB={destination} '
          f'rows={ordinal:,} sqlite={destination.stat().st_size / 1048576:.1f} MiB '
          f'ZIP={zip_mib:.1f} MiB target={target_mib} MiB', flush=True)
    if zip_mib > target_mib:
        print('[cfconverter setup] WARNING: compact search ZIP exceeds target; '
              'evaluate actual provider sizes before release', flush=True)
    return destination

def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=['web', 'platform', 'setup', 'databases', 'test-databases', 'setup-databases'])
    parser.add_argument('--platform', choices=sorted(PLATFORMS))
    parser.add_argument('--providers', nargs='+', choices=tuple(SEARCH_SOURCES), help='Explicit source subset for testing; default requires every provider')
    parser.add_argument('--target-mib', type=int, default=2048)
    parser.add_argument('--repo-root', type=Path, default=Path(__file__).resolve().parent)
    parser.add_argument('--builds', type=Path)
    args = parser.parse_args()
    repo = args.repo_root.resolve()
    builds = (args.builds or repo.parent / 'Builds').resolve()
    if args.action == 'web':
        build_web(repo, builds)
    elif args.action == 'setup-databases':
        setup_database_dependencies()
    elif args.action in ('databases', 'test-databases'):
        build_provider_indexes(repo, builds, verify_only=args.action == 'test-databases')
    elif args.action == 'setup':
        build_search(builds, providers=args.providers, target_mib=args.target_mib)
    else:
        if not args.platform: parser.error('--platform is required for a platform backend')
        package_platform(repo, builds, args.platform)
    return 0


if __name__ == '__main__':
    raise SystemExit(main())
