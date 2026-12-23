#!/usr/bin/env python3
"""cfconverter: one stdlib Python WSGI bridge to the Converter CLI.

Owned by CinterForgeConverter, NOT the Hugo static site or full Python Server.
It is mounted under /creative-suite/media-encoder/api by the local WebApp
runtime. Its filesystem and subprocess operations MUST NOT be exposed through
any public Namecheap/Cloudflare handler. No shell execution or arbitrary paths.
"""
from __future__ import annotations

from contextlib import closing
from io import BytesIO
import base64
import gzip
import hashlib
import zipfile
from urllib.parse import urlsplit
from email.parser import BytesParser
from email.policy import default
from http import HTTPStatus
import json
import os
from pathlib import Path
import re
import sqlite3
import zlib
import shutil
import subprocess
import threading
import time
from urllib.parse import unquote, parse_qs
from urllib.request import Request, HTTPRedirectHandler, build_opener
from uuid import uuid4

KEY = 'cfconverter'
SCHEMA = 'cinterforge.cfconverter.api.v1'
MAX_UPLOAD = 128 * 1024 * 1024
PRESETS = {'h264': '.mp4', 'h265': '.mp4', 'webm': '.webm', 'prores': '.mov',
           'mp3': '.mp3', 'aac': '.m4a', 'wav': '.wav', 'flac': '.flac',
           'png': '.png', 'jpeg': '.jpg', 'webp': '.webp', 'tiff': '.tiff',
           'obj': '.obj', 'dae': '.dae', 'stl': '.stl', 'ply': '.ply', 'glb': '.glb'}
LOCK = threading.RLock()
RUNNING: dict[str, subprocess.Popen] = {}
# The private Converter owner uses only the Python standard library at runtime.
# Objaverse's SDK is a producer dependency, not part of Terminal's bootstrap.
OBJAVERSE_PREVIEWS: dict[str, dict] = {}
OBJAVERSE_BASE = 'https://huggingface.co/datasets/allenai/objaverse/resolve/'
# Published Objaverse v1 UID-to-GLB map (HF revision and LFS SHA-256).
OBJAVERSE_PATHS_REVISION = '898361cfae852fdb13e7cc50f93f3236f88827c6'
OBJAVERSE_PATHS_SHA256 = 'db88ff78942613f10566ec4723fb8b8f558c37ffe8e78a8fc5428a20b93886a0'
OBJAVERSE_PATHS_LIMIT = 32 * 1024 * 1024
OBJAVERSE_PATHS_LOCK = threading.Lock()
SEARCH_SCHEMA = 'cinterforge.cfconverter.search.v2'
SEARCH_RELATIVE = Path('Databases/ConverterSearch/converter_search.db')
MAX_DRAFT_UPLOAD = 32 * 1024 * 1024
SEARCH_PROVIDERS = frozenset(('pd12m', 'objaverse', 'polyhaven', 'openclipart', 'heroicons',
                              'lucide', 'kenney', 'incompetech', 'mixamo'))


def _reply(start_response, code: int, data: dict | bytes, *, binary: bool = False,
           filename: str = '', method: str = 'GET', content_type: str = ''):
    if not binary:
        payload = json.dumps(data, separators=(',', ':'), ensure_ascii=False).encode('utf-8')
    else:
        payload = data
    headers = [('Content-Type', content_type or ('application/octet-stream' if binary else 'application/json; charset=utf-8')),
               ('Cache-Control', 'no-store'), ('X-Content-Type-Options', 'nosniff'),
               ('Content-Length', str(len(payload)))]
    if filename:
        headers.append(('Content-Disposition', f'attachment; filename="{filename}"'))
    if content_type == 'image/svg+xml':
        headers.extend([('Content-Security-Policy', "sandbox; default-src 'none'; style-src 'unsafe-inline'"),
                        ('X-Frame-Options', 'DENY')])
    start_response(f'{code} {HTTPStatus(code).phrase}', headers)
    return [b'' if method == 'HEAD' else payload]


def _storage(environ: dict) -> Path:
    designated = os.environ.get('CFCONVERTER_JOB_ROOT', '').strip()
    if designated:
        return Path(designated).expanduser().resolve()
    builds = environ.get('cfconverter.builds_root')
    if builds:
        return Path(builds).resolve() / 'CreativeSuite/CFOS/Converter/Jobs'
    raise RuntimeError('Converter requires guest-local Builds or an explicit persistent job root')


def _draft_root(environ: dict) -> Path:
    """Private, non-publishable authoring handoff for Plugins Pack production."""
    builds = environ.get('cfconverter.builds_root')
    if not builds:
        raise RuntimeError('Pack authoring requires a designated Builds root')
    return Path(builds).resolve() / 'Intermediates/Packs/ConverterImports'




def _import_spreadsheet(environ: dict) -> dict:
    """Explicit CSV import: validate before atomically updating project data.

    The original sheet is retained under a content-addressed backup name.
    Missing or unsafe models do not invalidate a legitimate authoring plan;
    they remain unprocessed until they are provisioned into Builds/Assets.
    """
    from api.asset_gallery import content_pack_plan
    builds = environ.get('cfconverter.builds_root')
    if not builds:
        raise RuntimeError('Spreadsheet import requires a designated Builds root')
    if not str(environ.get('CONTENT_TYPE', '')).startswith('text/csv'):
        raise ValueError('Export your spreadsheet as UTF-8 CSV before importing')
    try:
        length = int(environ.get('CONTENT_LENGTH', '0'))
    except (ValueError, TypeError) as exc:
        raise ValueError('Invalid spreadsheet upload length') from exc
    if not 0 < length <= 4 * 1024 * 1024:
        raise ValueError('Spreadsheet CSV must be 1 byte to 4 MiB')
    raw = environ['wsgi.input'].read(length)
    if len(raw) != length:
        raise ValueError('Incomplete spreadsheet upload')
    try:
        raw.decode('utf-8-sig')
    except UnicodeDecodeError as exc:
        raise ValueError('Spreadsheet must be UTF-8 CSV') from exc
    builds_root = Path(builds).resolve()
    destination = builds_root / 'Assets/ContentPacks/assets/AssetMigration.csv'
    if any(part.is_symlink() for part in (destination.parent, *destination.parent.parents)
           if part != builds_root and part.is_relative_to(builds_root)):
        raise ValueError('ContentPacks project directory must not be a symlink')
    destination.parent.mkdir(parents=True, exist_ok=True)
    if not destination.parent.resolve().is_relative_to(builds_root):
        raise ValueError('ContentPacks project escapes Builds')
    if destination.is_symlink():
        raise ValueError('Refusing to replace symlinked spreadsheet')
    temporary = destination.with_name('AssetMigration.csv.partial')
    if temporary.exists():
        raise RuntimeError('A previous spreadsheet import needs reconciliation')
    try:
        temporary.write_bytes(raw)
        plan = content_pack_plan(Path(builds), spreadsheet_path=temporary)
        if destination.is_file() and destination.read_bytes() == raw:
            return {'ok': True, 'changed': False, 'total': plan['total'],
                    'available': plan['available'], 'missing': plan['missing']}
        if destination.is_file():
            old_hash = hashlib.sha256(destination.read_bytes()).hexdigest()[:16]
            backup = destination.with_name(f'AssetMigration.backup-{old_hash}.csv')
            if backup.is_symlink():
                raise RuntimeError('Refusing symlinked spreadsheet backup')
            if backup.exists() and backup.read_bytes() != destination.read_bytes():
                raise RuntimeError('Spreadsheet backup filename conflict')
            if not backup.exists():
                shutil.copy2(destination, backup)
        os.replace(temporary, destination)
    finally:
        temporary.unlink(missing_ok=True)
    return {'ok': True, 'changed': True, 'total': plan['total'],
            'available': plan['available'], 'missing': plan['missing']}


def _content_pack_row(environ: dict, uci: str) -> dict:
    """Resolve identity from the authored CSV, never from browser-supplied paths."""
    from api.asset_gallery import content_pack_plan
    builds = environ.get('cfconverter.builds_root')
    if not builds:
        raise RuntimeError('Content Pack authoring requires a designated Builds root')
    rows = content_pack_plan(Path(builds))['rows']
    row = next((entry for entry in rows if entry['uci'] == uci), None)
    if row is None:
        raise ValueError('Unknown ContentPacks spreadsheet UCI')
    return row


def _project_receipt(row: dict) -> dict:
    """Provenance retained across Converter authoring and Plugins review."""
    return {name: row[name] for name in ('uci', 'line', 'name', 'pack_name', 'command_name',
                                        'minecraft_name', 'source_path', 'source_format', 'resolution', 'kind')}


def _solid_draft(environ: dict) -> dict:
    """Preserve a spreadsheet's resolution-zero GLB without voxelizing it.

    This is an immutable *authoring* source archive, not an installed Pack.
    GLTF with external buffers/textures needs separate dependency handling.
    """
    from api.asset_gallery import resolve_library_asset
    try:
        length = int(environ.get('CONTENT_LENGTH', '0'))
    except (ValueError, TypeError) as exc:
        raise ValueError('Invalid solid authoring request length') from exc
    if not 0 < length <= 4096:
        raise ValueError('Solid authoring request exceeds 4 KiB')
    body = json.loads(environ['wsgi.input'].read(length))
    if not isinstance(body, dict) or not isinstance(body.get('uci'), str):
        raise ValueError('Solid authoring requires a spreadsheet UCI')
    row = _content_pack_row(environ, body['uci'])
    if row['kind'] != 'solid':
        raise ValueError('Use JavaScript Blockify for this spreadsheet asset')
    if row['source_format'] != 'glb':
        raise ValueError('A solid GLTF may reference external files; convert it to GLB first')
    source = resolve_library_asset(environ['cfconverter.builds_root'], row['source_path'])
    if not source.is_file():
        raise FileNotFoundError(f'ContentPacks source model not available: {row["source_path"]}')
    if source.stat().st_size > 256 * 1024 * 1024:
        raise ValueError('Solid GLB exceeds the 256 MiB Pack authoring limit')
    source_hash = hashlib.sha256()
    with source.open('rb') as reader:
        while part := reader.read(1024 * 1024):
            source_hash.update(part)
    with source.open('rb') as reader:
        header = reader.read(12)
    if (len(header) != 12 or header[:4] != b'glTF'
            or int.from_bytes(header[4:8], 'little') != 2
            or int.from_bytes(header[8:12], 'little') != source.stat().st_size):
        raise ValueError('Solid input is not a complete GLB v2 file')
    root = _draft_root(environ)
    root.mkdir(parents=True, exist_ok=True)
    identifier = uuid4().hex
    pack = {'schema': 'cinterforge.pack.v1', 'pack_id': 'ConverterDraft-' + identifier,
            'display_name': row['minecraft_name'] or row['name'], 'status': 'authoring',
            'publishable': False, 'producer': 'CinterForgeConverter',
            'owner': 'CinterForgePlugins', 'cards': [],
            'requires_plugins_build_stage_test': True,
            'project': _project_receipt(row),
            'payload': {'solid': 'Solid/source.glb', 'provenance': 'Source/provenance.json'}}
    provenance = {'provider': 'shared-assets', 'asset_id': row['uci'],
                  'source_name': row['name'], 'source_path': row['source_path'],
                  'license': '', 'creator': '', 'rights_review_required': True}
    files = {'pack.json': json.dumps(pack, indent=2, sort_keys=True).encode(),
             'Source/provenance.json': json.dumps(provenance, indent=2, sort_keys=True).encode()}
    manifest = {'schema': 'cinterforge.converter.pack-draft.v1', 'status': 'authoring',
                'publishable': False, 'files': {key: hashlib.sha256(data).hexdigest()
                                                  for key, data in sorted(files.items())}}
    manifest['files']['Solid/source.glb'] = source_hash.hexdigest()
    files['source-manifest.json'] = json.dumps(manifest, indent=2, sort_keys=True).encode()
    destination = root / (identifier + '.zip')
    temporary = root / (identifier + '.partial')
    try:
        with zipfile.ZipFile(temporary, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
            for name, data in sorted(files.items()):
                archive.writestr(name, data)
            archive.write(source, 'Solid/source.glb')
        # Detect a source modified during ZIP creation; do not publish a draft
        # whose recorded hash differs from its actual GLB member.
        copied_hash = hashlib.sha256()
        with zipfile.ZipFile(temporary) as checked:
            with checked.open('Solid/source.glb') as copied:
                while chunk := copied.read(1024 * 1024):
                    copied_hash.update(chunk)
        if copied_hash.hexdigest() != source_hash.hexdigest():
            raise RuntimeError('Solid source changed while preparing Pack draft')
        temporary.replace(destination)
    finally:
        temporary.unlink(missing_ok=True)
    return {'id': identifier, 'status': 'authoring', 'publishable': False,
            'kind': 'solid', 'uci': row['uci'], 'pack_name': row['pack_name'],
            'download': '/creative-suite/media-encoder/api/blockify/draft/' + identifier,
            'bytes': destination.stat().st_size}


def _draft_json(environ: dict) -> dict:
    """Validate an authored JS Blockify result before writing it to Builds.

    Converter never manufactures a Collection-ready Pack or bypasses a license
    review. Only Plugins can promote these immutable draft inputs to Pack cards.
    """
    try:
        length = int(environ.get('CONTENT_LENGTH', '0'))
    except (ValueError, TypeError):
        raise ValueError('Invalid Blockify upload length')
    if not 0 < length <= MAX_DRAFT_UPLOAD:
        raise ValueError('Blockify draft exceeds the 32 MiB upload limit')
    raw = environ['wsgi.input'].read(length)
    if len(raw) != length:
        raise ValueError('Incomplete Blockify upload')
    body = json.loads(raw)
    if not isinstance(body, dict) or not isinstance(body.get('blockify'), dict):
        raise ValueError('Blockify payload must be an object')
    blockify = body['blockify']
    if blockify.get('schema') != 'cinterforge-blockify-v3':
        raise ValueError('Unsupported Blockify schema')
    dims = blockify.get('dimensions')
    if (not isinstance(dims, dict) or any(type(dims.get(a)) is not int or not 1 <= dims[a] <= 64
                                         for a in ('width','height','depth'))
            or dims['width'] * dims['height'] * dims['depth'] > 512):
        raise ValueError('Blockify dimensions exceed the supported preview size')
    voxels = blockify.get('base_voxels')
    if not isinstance(voxels, list) or not voxels or len(voxels) > 500_000:
        raise ValueError('Blockify draft needs 1–500,000 occupied voxels')
    for voxel in voxels:
        if (not isinstance(voxel, dict) or any(type(voxel.get(key)) not in (float, int)
                or not (-1_000_000 <= voxel[key] <= 1_000_000) for key in ('x','y','z'))):
            raise ValueError('Invalid Blockify voxel coordinates')
    source = body.get('source') or {}
    if not isinstance(source, dict):
        raise ValueError('Invalid source provenance')
    provenance = {key: str(source.get(key) or '')[:1024] for key in
                  ('provider','asset_id','title','source_url','license','creator','source_name')}
    uri = provenance['source_url']
    if uri and (urlsplit(uri).scheme not in ('https','http') or not urlsplit(uri).hostname):
        raise ValueError('Source provenance URL must be HTTP(S)')
    preview = body.get('preview_png') or ''
    if preview:
        if not isinstance(preview, str) or not preview.startswith('data:image/png;base64,') or len(preview) > 4_000_000:
            raise ValueError('Invalid Pack draft preview')
        try:
            png = base64.b64decode(preview.split(',',1)[1], validate=True)
        except (ValueError, base64.binascii.Error):
            raise ValueError('Invalid PNG encoding')
        if not png.startswith(b'\x89PNG\r\n\x1a\n') or len(png) > 3_000_000:
            raise ValueError('Invalid PNG preview')
    else:
        png = b''
    project = None
    if body.get('project') is not None:
        if not isinstance(body['project'], dict):
            raise ValueError('Invalid spreadsheet project identity')
        uci = body['project'].get('uci')
        if not isinstance(uci, str):
            raise ValueError('Spreadsheet draft requires UCI')
        row = _content_pack_row(environ, uci)
        if row['kind'] != 'blockify':
            raise ValueError('Use solid authoring for resolution-zero models')
        if not row['available']:
            raise FileNotFoundError('Spreadsheet source model was not provisioned')
        project = _project_receipt(row)
        provenance.update({'provider': 'shared-assets', 'asset_id': row['uci'],
                           'title': row['minecraft_name'] or row['name'],
                           'source_name': row['source_path'], 'source_url': ''})
    return {'blockify': blockify, 'provenance': provenance, 'preview': png, 'project': project}


def _create_draft(environ: dict) -> dict:
    payload = _draft_json(environ)
    draft_id = uuid4().hex
    root = _draft_root(environ)
    root.mkdir(parents=True, exist_ok=True)
    title = _safe_name(payload['provenance']['title'] or payload['provenance']['source_name'] or 'Blockify Asset')
    pack = {'schema':'cinterforge.pack.v1', 'pack_id': 'ConverterDraft-' + draft_id,
            'display_name': title, 'status':'authoring', 'publishable':False,
            'producer':'CinterForgeConverter', 'owner':'CinterForgePlugins',
            'cards':[], 'requires_plugins_build_stage_test':True,
            **({'project': payload['project']} if payload['project'] else {}),
            'payload':{'blockify':'Blockify/base.blockify.json',
                       'provenance':'Source/provenance.json',
                       'preview':'Preview/preview.png' if payload['preview'] else None}}
    files = {'pack.json': json.dumps(pack,indent=2,sort_keys=True).encode('utf-8'),
             'Blockify/base.blockify.json':json.dumps(payload['blockify'],separators=(',',':')).encode('utf-8'),
             'Source/provenance.json':json.dumps(payload['provenance'],indent=2,sort_keys=True).encode('utf-8')}
    if payload['preview']:
        files['Preview/preview.png'] = payload['preview']
    files['source-manifest.json'] = json.dumps({'schema':'cinterforge.converter.pack-draft.v1',
        'status':'authoring', 'publishable':False,
        'files':{key:hashlib.sha256(data).hexdigest() for key,data in sorted(files.items())}},
        indent=2,sort_keys=True).encode('utf-8')
    destination = root / (draft_id + '.zip')
    temporary = root / (draft_id + '.partial')
    try:
        with zipfile.ZipFile(temporary, 'w', compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
            for name, data in sorted(files.items()):
                archive.writestr(name, data)
        temporary.replace(destination)
    finally:
        temporary.unlink(missing_ok=True)
    return {'id':draft_id, 'status':'authoring', 'publishable':False,
            'download':'/creative-suite/media-encoder/api/blockify/draft/'+draft_id,
            'bytes':destination.stat().st_size}


def _search_db(environ: dict) -> Path:
    """Return the local read-only catalog, prioritizing packaged app resources.

    A released macOS app must never depend on a developer's Builds directory or
    override an embedded database with a host environment variable. The
    requested catalog is shipped *uncompressed* and queried in place.
    """
    resources = Path(__file__).resolve().parent
    if resources.name == 'Resources' and resources.parent.name == 'Contents':
        return resources / SEARCH_RELATIVE
    explicit = os.environ.get('CFCONVERTER_SEARCH_DB', '').strip()
    if explicit:
        return Path(explicit).expanduser().resolve()
    builds = environ.get('cfconverter.builds_root')
    candidates = []
    if builds:
        candidates.append(Path(builds).resolve() / SEARCH_RELATIVE)
    # Each platform package stages its catalog next to the API bridge.
    candidates.append(Path(__file__).resolve().parent / SEARCH_RELATIVE)
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    return candidates[0]


def _search_connection(environ: dict):
    path = _search_db(environ)
    if not path.is_file():
        raise FileNotFoundError(f'Converter search database not installed: {path}')
    connection = sqlite3.connect(path.as_uri() + '?mode=ro', uri=True)
    connection.row_factory = sqlite3.Row
    try:
        schema = connection.execute("SELECT value FROM meta WHERE key='schema'").fetchone()
        ready = connection.execute("SELECT value FROM meta WHERE key='complete'").fetchone()
        if not schema or schema[0] != SEARCH_SCHEMA or not ready or ready[0] != '1':
            raise RuntimeError('Converter search database schema or completion receipt is invalid')
    except BaseException:
        connection.close()
        raise
    return connection


def _search_results(environ: dict, query: str, provider: str, limit: int) -> dict:
    if provider and provider not in SEARCH_PROVIDERS:
        raise ValueError(f'Unknown search provider: {provider}')
    # FTS5 MATCH only receives quoted tokenized terms, never raw query syntax.
    tokens = re.findall(r'[^\W_]+', query.lower(), flags=re.UNICODE)[:8]
    if not tokens:
        return {'query': query, 'sources': []}
    match = ' AND '.join('"' + token.replace('"', '') + '"*' for token in tokens)
    results_by_provider: dict[str, list[dict]] = {}
    with closing(_search_connection(environ)) as connection:
        providers = [row['name'] for row in connection.execute('SELECT name FROM providers ORDER BY id')]
        wanted = [provider] if provider else providers
        for name in wanted:
            if name not in providers:
                raise FileNotFoundError(f'Search provider not in deployed catalog: {name}')
            rows = connection.execute("""
                SELECT a.rowid, a.asset_id, a.title, a.description, a.mime_type,
                       a.license, a.creator, a.kind, a.category,
                       sb.prefix AS source_prefix, a.source_tail,
                       tb.prefix AS thumb_prefix, a.thumb_tail
                  FROM asset_fts f
                  JOIN assets a ON a.rowid=f.rowid
                  JOIN providers p ON p.id=a.provider
             LEFT JOIN url_bases sb ON sb.id=a.source_base
             LEFT JOIN url_bases tb ON tb.id=a.thumb_base
                 WHERE asset_fts MATCH ? AND p.name=? LIMIT ?
            """, (match, name, limit)).fetchall()
            items = []
            for row in rows:
                source_url = (row['source_prefix'] or '') + (row['source_tail'] or '') if row['source_prefix'] else ''
                preview_url = (row['thumb_prefix'] or '') + (row['thumb_tail'] or '') if row['thumb_prefix'] else ''
                if name == 'openclipart':
                    preview_url = f'/creative-suite/media-encoder/api/search/preview/{row["rowid"]}'
                mime = row['mime_type'] or ''
                item = {'id': row['asset_id'], 'title': row['title'],
                        'description': row['description'], 'mime_type': mime,
                        'license': row['license'], 'creator': row['creator'],
                        'source_url': source_url, 'thumbnail_url': preview_url if mime.startswith(('image/', 'model/')) or name == 'openclipart' else '',
                        'audio_url': preview_url if mime.startswith('audio/') else '',
                        'kind': row['kind'], 'category': row['category']}
                items.append(item)
            results_by_provider[name] = items
    return {'query': query, 'sources': [{'provider': name, 'results': results_by_provider[name]}
                                        for name in wanted]}


def _objaverse_catalog_model(environ: dict, uid: str) -> dict:
    if not re.fullmatch(r'[0-9a-f]{32}', uid):
        raise ValueError('Invalid Objaverse model ID')
    with closing(_search_connection(environ)) as connection:
        rows = connection.execute("""SELECT a.title,a.license,a.creator,
                   sb.prefix AS source_prefix,a.source_tail
              FROM assets a JOIN providers p ON p.id=a.provider
              LEFT JOIN url_bases sb ON sb.id=a.source_base
             WHERE p.name='objaverse' AND a.asset_id=? AND a.kind='model'""", (uid,)).fetchall()
    if len(rows) != 1:
        raise FileNotFoundError('Objaverse model not found in the prepared catalog')
    row = rows[0]
    license_name = str(row['license'] or '').strip().lower()
    if license_name not in ('by', 'cc0'):
        raise ValueError('Objaverse model license is not allowed: '+(license_name or 'unknown'))
    creator = str(row['creator'] or '')
    if license_name == 'by' and not creator.strip():
        raise ValueError('CC BY model has no catalog attribution')
    source = (row['source_prefix'] or '') + (row['source_tail'] or '')
    if urlsplit(source).scheme not in ('https','http'):
        source = ''
    return {'provider':'objaverse','asset_id':uid,'creator':creator,
            'license':license_name,'source_url':source,
            'title':str(row['title'] or uid)}


def _objaverse_glb_bytes(path: Path) -> bytes:
    if path.is_symlink() or not path.is_file() or not 12 <= path.stat().st_size <= MAX_UPLOAD:
        raise ValueError('Objaverse GLB missing or exceeds the 128 MiB preview limit')
    with path.open('rb') as stream:
        data = stream.read(MAX_UPLOAD + 1)
    if (len(data) > MAX_UPLOAD or data[:4] != b'glTF' or
            int.from_bytes(data[4:8], 'little') != 2 or
            int.from_bytes(data[8:12], 'little') != len(data)):
        raise ValueError('Objaverse did not return a complete GLB v2 model')
    return data


class _ObjaverseHTTPSRedirect(HTTPRedirectHandler):
    """Follow the provider's signed CDN redirects without downgrading TLS."""
    def redirect_request(self, req, fp, code, msg, headers, newurl):
        if urlsplit(newurl).scheme != 'https':
            raise ValueError('Objaverse download refused an insecure redirect')
        return super().redirect_request(req, fp, code, msg, headers, newurl)


def _objaverse_download(url: str, destination: Path, limit: int, verify, progress) -> None:
    """Bound, validate and atomically commit provider bytes; no runtime pip."""
    destination.parent.mkdir(parents=True, exist_ok=True)
    temporary = destination.with_name(destination.name + '.' + uuid4().hex + '.part')
    try:
        request = Request(url, headers={'User-Agent': 'CinterForgeConverter/2026',
                                        'Accept-Encoding': 'identity'})
        opener = build_opener(_ObjaverseHTTPSRedirect())
        started = time.monotonic()
        with opener.open(request, timeout=60) as response, temporary.open('xb') as output:
            length = int(response.headers.get('Content-Length') or 0)
            if length < 0 or length > limit:
                raise ValueError('Objaverse download exceeds size limit')
            received = 0
            while True:
                chunk = response.read(min(256 * 1024, limit - received + 1))
                if not chunk:
                    break
                received += len(chunk)
                if received > limit:
                    raise ValueError('Objaverse download exceeds size limit')
                if time.monotonic() - started > 300:
                    raise TimeoutError('Objaverse download exceeded five minutes')
                output.write(chunk)
                progress(received, length)
            if length and received != length:
                raise ValueError('Incomplete Objaverse download')
        verify(temporary)
        os.replace(temporary, destination)
    finally:
        temporary.unlink(missing_ok=True)


def _objaverse_verify_paths(path: Path) -> None:
    if path.is_symlink() or not path.is_file() or not 1 <= path.stat().st_size <= OBJAVERSE_PATHS_LIMIT:
        raise ValueError('Invalid Objaverse object path index')
    with path.open('rb') as source:
        if hashlib.file_digest(source, 'sha256').hexdigest() != OBJAVERSE_PATHS_SHA256:
            raise ValueError('Objaverse object path index SHA-256 mismatch')


def _objaverse_model_path(cache: Path, uid: str, progress) -> str:
    # The public catalog provides a Sketchfab viewer URL, not GLB bytes.
    # Resolve the UID with the same official v1 mapping used by the SDK.
    index = cache / 'object-paths.json.gz'
    with OBJAVERSE_PATHS_LOCK:
        try:
            _objaverse_verify_paths(index)
        except (OSError, ValueError):
            _objaverse_download(OBJAVERSE_BASE + OBJAVERSE_PATHS_REVISION + '/object-paths.json.gz',
                                index, OBJAVERSE_PATHS_LIMIT, _objaverse_verify_paths, progress)
        with gzip.open(index, 'rb') as stream:
            limit = 128 * 1024 * 1024
            raw = stream.read(limit + 1)
        if len(raw) > limit:
            raise ValueError('Objaverse object path index expands beyond size limit')
        paths = json.loads(raw)
        if not isinstance(paths, dict):
            raise ValueError('Invalid Objaverse object path index')
        path = paths.get(uid)
    if not path:
        raise FileNotFoundError('Objaverse model is absent from the v1 object path index')
    if not isinstance(path, str) or not re.fullmatch(r'glbs/[0-9]{3}-[0-9]{3}/' + re.escape(uid) + r'\.glb', path):
        raise ValueError('Invalid Objaverse GLB path in provider index')
    return path


def _objaverse_preview_worker(uid: str, record: dict, cache: Path) -> None:
    def progress(phase):
        def update(received, total):
            with LOCK:
                size = f'{received / 1048576:.1f} MiB'
                if total:
                    size += f' / {total / 1048576:.1f} MiB'
                record.update(message=f'{phase}: {size}', received=received, total=total)
        return update

    try:
        model_path = _objaverse_model_path(cache, uid, progress('Resolving Objaverse index'))
        path = cache / (uid + '.glb')
        with LOCK:
            record.update(message='Downloading Objaverse model…', received=0, total=0)
        # Fetch the model from the current dataset (not an old snapshot of model
        # bytes), so upstream removals surface as an actual HTTP failure.
        _objaverse_download(OBJAVERSE_BASE + 'main/' + model_path, path, MAX_UPLOAD,
                            _objaverse_glb_bytes, progress('Downloading Objaverse model'))
        data = _objaverse_glb_bytes(path)
        with LOCK:
            record.update(state='ready', path=path, sha256=hashlib.sha256(data).hexdigest(), size=len(data),
                          message='Objaverse model ready')
    except Exception as error:
        with LOCK:
            record.update(state='failed', message=f'{type(error).__name__}: {error}'[:500])


def _objaverse_preview(environ: dict, uid: str, action: str) -> dict | bytes:
    if action == 'start':
        metadata = _objaverse_catalog_model(environ, uid)
        with LOCK:
            record = OBJAVERSE_PREVIEWS.get(uid)
            if record is None or record['state'] == 'failed':
                record = {'state':'downloading','message':'Acquiring model from Objaverse…', 'metadata':metadata,
                          'filename':_safe_name(metadata['title'])[:120]+'.glb'}
                OBJAVERSE_PREVIEWS[uid] = record
                threading.Thread(target=_objaverse_preview_worker,
                                 args=(uid, record, _storage(environ) / 'Objaverse'), daemon=True).start()
    with LOCK:
        record = OBJAVERSE_PREVIEWS.get(uid)
        if record is None:
            raise FileNotFoundError('Objaverse preview not requested')
        record = dict(record)
    if action == 'model':
        if record['state'] != 'ready':
            raise RuntimeError(record['message'])
        try:
            data = _objaverse_glb_bytes(record['path'])
            if hashlib.sha256(data).hexdigest() != record['sha256']:
                raise ValueError('Cached Objaverse model changed')
        except (OSError, ValueError) as error:
            with LOCK:
                if OBJAVERSE_PREVIEWS.get(uid, {}).get('sha256') == record['sha256']:
                    OBJAVERSE_PREVIEWS[uid].update(state='failed', message=str(error))
            raise RuntimeError('Cached Objaverse model unavailable; retry preview') from error
        return data
    return {key:value for key,value in record.items() if key != 'path'}


def _search_preview(environ: dict, number: int) -> bytes:
    with closing(_search_connection(environ)) as connection:
        row = connection.execute("""SELECT s.deflated FROM svg_payloads s
            JOIN assets a ON a.rowid=s.asset JOIN providers p ON p.id=a.provider
            WHERE s.asset=? AND p.name='openclipart' """, (number,)).fetchone()
        if row is None:
            raise FileNotFoundError('Unknown bundled Openclipart preview')
        if len(row[0]) > 8 * 1024 * 1024:
            raise ValueError('SVG preview exceeds compressed size limit')
        decompressor = zlib.decompressobj()
        content = decompressor.decompress(row[0], 12 * 1024 * 1024 + 1)
        if len(content) > 12 * 1024 * 1024 or decompressor.unconsumed_tail:
            raise ValueError('SVG preview exceeds size limit')
        return content + decompressor.flush()


def _cli() -> Path | None:
    explicit = os.environ.get('CFCONVERTER_EXECUTABLE', '').strip()
    if explicit:
        target = Path(explicit).expanduser().resolve()
        return target if target.is_file() and os.access(target, os.X_OK) else None
    located = shutil.which('Converter') or shutil.which('Converter.exe')
    return Path(located).resolve() if located else None



def _assimp_inventory(cli: Path) -> tuple[list, str | None]:
    # Match Converter.cpp find_engine: explicit override, packaged executable,
    # then host PATH. An invalid explicit override never falls back.
    name = 'assimp.exe' if os.name == 'nt' else 'assimp'
    explicit = os.environ.get('CFCONVERTER_ASSIMP', '').strip()
    candidates = [Path(explicit)] if explicit else [cli.parent / 'Engines' / name, cli.parent / name]
    if not explicit:
        located = shutil.which(name)
        if located:
            candidates.append(Path(located))
    binary = next((p for p in candidates if p.is_file() and os.access(p, os.X_OK)), None)
    if binary is None:
        return [], 'Assimp executable not installed or executable'
    from api.suite_formats import _assimp
    try:
        return _assimp(str(binary))
    except (OSError, RuntimeError, subprocess.TimeoutExpired) as error:
        return [], f'Assimp format query failed: {error}'


def _installed_engines() -> dict:
    cli = _cli()
    if not cli:
        return {'ffmpeg': False, 'imagemagick': False, 'assimp': False, 'craftmaster': False}
    try:
        process = subprocess.run([str(cli), 'engines', '--json'], capture_output=True,
                                 text=True, timeout=4, check=True)
        engines = json.loads(process.stdout)['engines']
        return {key: bool(engines.get(source, False)) for key, source in
                [('ffmpeg', 'FFmpeg'), ('imagemagick', 'ImageMagick'),
                 ('assimp', 'Assimp'), ('craftmaster', 'CraftMaster')]}
    except (OSError, ValueError, KeyError, subprocess.SubprocessError):
        return {'ffmpeg': False, 'imagemagick': False, 'assimp': False, 'craftmaster': False}

def _safe_name(value: str) -> str:
    leaf = value.replace('\\', '/').rsplit('/', 1)[-1]
    leaf = re.sub(r'[^A-Za-z0-9._ -]', '_', leaf).strip(' .')[:128]
    return leaf if leaf and not leaf.startswith('.') else 'input.bin'


def _settings(data: dict) -> dict:
    preset = data.get('preset', 'h264')
    if preset not in PRESETS:
        raise ValueError('Unsupported output preset')
    return {'preset': preset,
            'resolution': data.get('resolution', 'source') if data.get('resolution', 'source') in ('source', '3840', '1920', '1280') else 'source',
            'quality': data.get('quality', 'balanced') if data.get('quality', 'balanced') in ('high', 'balanced', 'small') else 'balanced',
            'output_name': _safe_name(str(data.get('output_name', ''))) if data.get('output_name') else ''}


def _read_job(folder: Path) -> dict:
    return json.loads((folder / 'job.json').read_text(encoding='utf-8'))


def _write_job(folder: Path, job: dict) -> None:
    folder.mkdir(parents=True, exist_ok=True)
    target = folder / 'job.json'
    temporary = target.with_suffix('.json.partial')
    temporary.write_text(json.dumps(job, sort_keys=True, indent=2) + '\n', encoding='utf-8')
    temporary.replace(target)


def _all_jobs(storage: Path) -> list[dict]:
    result = []
    if storage.exists():
        for folder in storage.iterdir():
            if not folder.is_dir() or not re.fullmatch(r'[0-9a-f]{32}', folder.name):
                continue
            try:
                result.append(_read_job(folder))
            except (OSError, ValueError):
                continue
    return sorted(result, key=lambda j: j.get('created', 0), reverse=True)


def _get_job(storage: Path, identifier: str) -> tuple[Path, dict]:
    if not re.fullmatch(r'[0-9a-f]{32}', identifier):
        raise ValueError('Invalid job identifier')
    folder = storage / identifier
    if not folder.is_dir() or folder.is_symlink():
        raise FileNotFoundError('Unknown conversion job')
    return folder, _read_job(folder)


def _update_progress_from_event(storage: Path, identifier: str, event: dict) -> None:
    """Consume the native Converter NDJSON stream without trusting asset paths.

    A caller can display progress images or completed files only when the
    reported path resolves inside its own persisted job directory.
    """
    kind = event.get('event')
    if kind not in ('progress', 'artifact', 'error'):
        return
    folder = storage / identifier
    with LOCK:
        job = _read_job(folder)
        if job['state'] != 'running':
            return
        if kind == 'progress':
            try:
                percent = float(event.get('percent', 0))
            except (ValueError, TypeError):
                return
            if not (0 <= percent <= 100):
                return
            # Never regress displayed percentage and never claim completion
            # before verifying a produced file.
            progress = max(job.get('progress', 0), min(99, percent))
            if progress == job.get('progress', 0):
                return
            job['progress'] = progress
            job['phase'] = str(event.get('message', 'Converting'))[:120]
        elif kind == 'artifact':
            name = event.get('path')
            if not isinstance(name, str):
                return
            try:
                target = Path(name).resolve(strict=True)
                target.relative_to(folder.resolve(strict=True))
            except (OSError, ValueError):
                return
            if not target.is_file():
                return
            asset = {'kind': str(event.get('kind', 'output'))[:48],
                     'path': str(target), 'size': target.stat().st_size}
            assets = job.setdefault('artifacts', [])
            if asset not in assets:
                assets.append(asset)
        else:
            job['phase'] = str(event.get('message', 'Conversion failed'))[:200]
        _write_job(folder, job)


def _execute(storage: Path, identifier: str, command: str) -> None:
    folder = storage / identifier
    with LOCK:
        job = _read_job(folder)
        if job['state'] != 'queued':
            return
        job['state'] = 'running'
        job['progress'] = 0
        job['phase'] = 'Starting'
        job['artifacts'] = []
        _write_job(folder, job)
    log = folder / 'conversion.log'
    cli = _cli()
    if cli is None:
        with LOCK:
            job.update(state='failed', error='Converter executable not installed')
            _write_job(folder, job)
        return
    input_file = folder / 'input' / job['stored_name']
    output_file = folder / 'output' / job['output_name']
    output_file.parent.mkdir(parents=True, exist_ok=True)
    args = [str(cli), 'convert', str(input_file), str(output_file),
            '--preset', job['preset'], '--quality', job['quality']]
    if job['resolution'] != 'source':
        args.extend(['--resolution', job['resolution']])
    try:
        with log.open('w', encoding='utf-8') as output:
            proc = subprocess.Popen(args, stdin=subprocess.DEVNULL,
                                    stdout=subprocess.PIPE, stderr=output,
                                    text=True, encoding='utf-8', errors='replace',
                                    cwd=folder, close_fds=True)
            with LOCK:
                RUNNING[identifier] = proc
            assert proc.stdout is not None

            def read_events() -> None:
                for line in proc.stdout:
                    output.write(line)
                    output.flush()
                    try:
                        payload = json.loads(line)
                    except (ValueError, TypeError):
                        continue
                    if isinstance(payload, dict) and payload.get('schema') == 'cinterforge.converter.progress.v1':
                        _update_progress_from_event(storage, identifier, payload)

            reader = threading.Thread(target=read_events, daemon=True)
            reader.start()
            try:
                code = proc.wait(timeout=3600)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait()
                raise RuntimeError('Conversion exceeded the one-hour execution limit')
            reader.join(timeout=5)
        with LOCK:
            job = _read_job(folder)
            if job['state'] == 'cancelled':
                return
            if code or not output_file.is_file() or not output_file.stat().st_size:
                job.update(state='failed', error=f'Converter conversion failed (exit {code}); see conversion log')
            else:
                job.update(state='done', progress=100, phase='Completed', error='')
            _write_job(folder, job)
    except (OSError, RuntimeError) as error:
        with LOCK:
            job = _read_job(folder)
            if job['state'] != 'cancelled':
                job.update(state='failed', error=str(error)[:240])
                _write_job(folder, job)
    finally:
        with LOCK:
            RUNNING.pop(identifier, None)


def _form_file(environ: dict) -> tuple[str, bytes, dict]:
    try:
        length = int(environ.get('CONTENT_LENGTH', 0))
    except (TypeError, ValueError):
        raise ValueError('Invalid upload length')
    if not 0 < length <= MAX_UPLOAD:
        raise ValueError('Upload size outside allowed limit (128 MiB)')
    content_type = str(environ.get('CONTENT_TYPE', ''))
    if not content_type.startswith('multipart/form-data;'):
        raise ValueError('Expected multipart file upload')
    body = environ['wsgi.input'].read(length)
    if len(body) != length:
        raise ValueError('Incomplete upload')
    message = BytesParser(policy=default).parsebytes(
        b'Content-Type: ' + content_type.encode('utf-8') + b'\r\nMIME-Version: 1.0\r\n\r\n' + body)
    if not message.is_multipart():
        raise ValueError('Invalid multipart payload')
    parts = {part.get_param('name', header='content-disposition'): part for part in message.iter_parts()}
    file_part = parts.get('file')
    if file_part is None or not file_part.get_filename():
        raise ValueError('No input file supplied')
    filename = _safe_name(file_part.get_filename())
    settings_part = parts.get('settings')
    settings = json.loads(settings_part.get_content()) if settings_part else {}
    data = file_part.get_payload(decode=True)
    if not data:
        raise ValueError('Uploaded file is empty')
    return filename, data, _settings(settings)


def application(environ, start_response):
    """WSGI entry point mounted only on the guest-local Cinter Runtime."""
    method = environ.get('REQUEST_METHOD', 'GET').upper()
    route = environ.get('PATH_INFO', '/').split('?', 1)[0]
    prefix = '/creative-suite/media-encoder/api'
    if not (route == prefix or route.startswith(prefix + '/')):
        return _reply(start_response, 404, {'error': 'Unknown converter route'}, method=method)
    sub = unquote(route[len(prefix):]) or '/'
    origin = environ.get('HTTP_ORIGIN', '')
    host = environ.get('HTTP_HOST', '')
    if method == 'POST' and origin and origin not in ('http://' + host, 'https://' + host):
        return _reply(start_response, 403, {'error': 'Cross-origin conversion requests are forbidden'})
    try:
        storage = _storage(environ)
        if method in ('GET', 'HEAD') and sub in ('/', '/health'):
            return _reply(start_response, 200, {'ok': True, 'schema': SCHEMA, 'key': KEY,
                'converter': bool(_cli()), 'mode': 'local'}, method=method)
        if method == 'POST' and sub == '/packs/spreadsheet':
            return _reply(start_response, 200, _import_spreadsheet(environ), method=method)
        if method in ('GET', 'HEAD') and sub == '/packs/plan':
            from api.asset_gallery import content_pack_plan
            builds = environ.get('cfconverter.builds_root')
            if not builds:
                raise RuntimeError('Content Pack plan requires a designated Builds root')
            return _reply(start_response, 200, content_pack_plan(Path(builds)), method=method)
        if method == 'POST' and sub == '/packs/solid':
            return _reply(start_response, 201, _solid_draft(environ), method=method)
        if method == 'POST' and sub == '/packs/reviews':
            from api.asset_gallery import generate_pack_reviews
            builds = environ.get('cfconverter.builds_root')
            if not builds:
                raise RuntimeError('Pack reviews require a designated Builds root')
            return _reply(start_response, 200, {'ok': True, **generate_pack_reviews(Path(builds))}, method=method)
        if method in ('GET', 'HEAD') and sub == '/search':
            params = parse_qs(environ.get('QUERY_STRING', ''), keep_blank_values=True)
            query = params.get('q', [''])[0].strip()[:200]
            source = params.get('source', [''])[0].lower().strip()
            try:
                limit = min(50, max(1, int(params.get('limit', ['12'])[0])))
            except ValueError:
                raise ValueError('Invalid search limit')
            return _reply(start_response, 200, _search_results(environ, query, source, limit), method=method)
        provider_model = re.fullmatch(r'/search/objaverse/([0-9a-f]{32})/(start|status|model)', sub)
        if provider_model:
            uid, action = provider_model.groups()
            if (action == 'start' and method == 'POST') or (action != 'start' and method in ('GET','HEAD')):
                result = _objaverse_preview(environ, uid, action)
                return _reply(start_response, 200, result, binary=action=='model', method=method)
        preview = re.fullmatch(r'/search/preview/([1-9][0-9]*)', sub)
        if method in ('GET', 'HEAD') and preview:
            content = _search_preview(environ, int(preview.group(1)))
            # SVGs are untrusted content. Restrict scripts and cross-origin loads.
            return _reply(start_response, 200, content, binary=True, method=method,
                          content_type='image/svg+xml')
        if method == 'POST' and sub == '/gallery/refresh':
            builds = environ.get('cfconverter.builds_root')
            if not builds:
                raise RuntimeError('Gallery refresh needs the designated Builds root')
            from api.asset_gallery import generate
            asset_root = environ.get('cfconverter.asset_root')
            return _reply(start_response, 200, {'ok': True, **generate(Path(builds), asset_root=Path(asset_root) if asset_root else None),
                                                  'open': '/asset-gallery'}, method=method)
        if method == 'POST' and sub == '/blockify/draft':
            return _reply(start_response, 201, _create_draft(environ), method=method)
        draft = re.fullmatch(r'/blockify/draft/([0-9a-f]{32})', sub)
        if method in ('GET', 'HEAD') and draft:
            path = _draft_root(environ) / (draft.group(1) + '.zip')
            if not path.is_file() or path.is_symlink():
                raise FileNotFoundError('Unknown Blockify draft')
            return _reply(start_response, 200, path.read_bytes(), binary=True,
                          filename='ConverterDraft-'+draft.group(1)+'.zip', method=method,
                          content_type='application/zip')
        if method in ('GET', 'HEAD') and sub == '/jobs':
            return _reply(start_response, 200, {'key': KEY, 'jobs': _all_jobs(storage),
                'converter': bool(_cli()), **_installed_engines()}, method=method)
        if method in ('GET', 'HEAD') and sub == '/formats':
            cli = _cli()
            if cli is None:
                return _reply(start_response, 200, {'formats': [], 'counts': {},
                    'errors': {'Converter': 'Native Converter backend not installed'}})
            result = subprocess.run([str(cli), 'formats', '--json'], capture_output=True,
                                    text=True, timeout=15, check=False)
            if result.returncode:
                return _reply(start_response, 502, {'error': 'Converter format inventory failed'})
            payload = json.loads(result.stdout[:4 * 1024 * 1024])
            rows, error = _assimp_inventory(cli)
            payload['formats'] = [row for row in payload['formats'] if row['engine'] != 'Assimp'] + rows
            payload['counts']['Assimp'] = len(rows)
            if error:
                payload['errors']['Assimp'] = error
            else:
                payload['errors'].pop('Assimp', None)
            return _reply(start_response, 200, payload, method=method)
        if method == 'POST' and sub == '/upload':
            filename, data, settings = _form_file(environ)
            storage.mkdir(parents=True, exist_ok=True)
            identifier = uuid4().hex
            folder = storage / identifier
            (folder / 'input').mkdir(parents=True)
            stored = 'source' + (Path(filename).suffix.lower()[:12] or '.bin')
            (folder / 'input' / stored).write_bytes(data)
            output = settings['output_name'] or Path(filename).stem + PRESETS[settings['preset']]
            output = _safe_name(output)
            if not output.lower().endswith(PRESETS[settings['preset']]):
                output += PRESETS[settings['preset']]
            job = {'id': identifier, 'filename': filename, 'size': len(data),
                   'stored_name': stored, 'output_name': output, 'state': 'queued',
                   'progress': 0, 'error': '', 'created': time.time(), **settings}
            job['output_name'] = output
            _write_job(folder, job)
            return _reply(start_response, 200, {'job': job})
        if method == 'POST' and sub == '/start':
            if not _cli():
                return _reply(start_response, 503, {'error': 'Converter native executable not installed'})
            with LOCK:
                for job in _all_jobs(storage):
                    if job['state'] == 'queued':
                        threading.Thread(target=_execute, args=(storage, job['id'], KEY), daemon=True).start()
            return _reply(start_response, 200, {'ok': True})
        matched = re.fullmatch(r'/(settings|cancel|remove|download)/([0-9a-f]{32})', sub)
        if matched:
            action, ident = matched.groups()
            folder, job = _get_job(storage, ident)
            if action == 'download' and method in ('GET', 'HEAD'):
                if job['state'] != 'done':
                    raise ValueError('Conversion not completed')
                output = folder / 'output' / job['output_name']
                if not output.is_file() or output.is_symlink():
                    raise FileNotFoundError('Completed output missing')
                return _reply(start_response, 200, output.read_bytes(), binary=True,
                              filename=job['output_name'], method=method)
            if method == 'POST' and action == 'settings' and job['state'] == 'queued':
                values = json.loads(environ['wsgi.input'].read(min(int(environ.get('CONTENT_LENGTH') or 0), 8192)))
                settings = _settings(values)
                job.update(settings)
                job['output_name'] = settings['output_name'] or Path(job['filename']).stem + PRESETS[settings['preset']]
                _write_job(folder, job)
                return _reply(start_response, 200, {'job': job})
            if method == 'POST' and action in ('cancel', 'remove'):
                with LOCK:
                    proc = RUNNING.get(ident)
                    if proc and proc.poll() is None: proc.terminate()
                    job['state'] = 'cancelled'
                    _write_job(folder, job)
                    if action == 'remove':
                        if proc is not None and proc.poll() is None:
                            return _reply(start_response, 409, {'error': 'Wait for conversion to stop before removing'})
                        shutil.rmtree(folder)
                return _reply(start_response, 200, {'ok': True})
        return _reply(start_response, 404, {'error': 'Unknown Converter API route'}, method=method)
    except (ValueError, json.JSONDecodeError) as error:
        return _reply(start_response, 400, {'error': str(error)[:240]}, method=method)
    except FileNotFoundError as error:
        return _reply(start_response, 404, {'error': str(error)[:240]}, method=method)
    except (OSError, RuntimeError, sqlite3.Error, zlib.error, subprocess.TimeoutExpired) as error:
        return _reply(start_response, 503, {'error': str(error)[:240]}, method=method)
