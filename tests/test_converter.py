#!/usr/bin/env python3
"""Offline source/packaging and WSGI safety tests for cfconverter."""
from __future__ import annotations

from io import BytesIO
import hashlib
import json
import os
import stat
import shutil
import sqlite3
from pathlib import Path
import subprocess
import tempfile
import unittest
from unittest.mock import patch
import zipfile

import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from build.shared.package import build_web, package_platform, build_search, _search_ready, SEARCH_SOURCES
from api import converter as api

HERE = Path(__file__).resolve().parents[1]


def wsgi(route: str, method: str = 'GET', body: bytes = b'', content_type: str = '', builds: Path | None = None):
    result = []
    environ = {'PATH_INFO': route, 'REQUEST_METHOD': method,
               'CONTENT_LENGTH': str(len(body)), 'CONTENT_TYPE': content_type,
               'wsgi.input': BytesIO(body), 'HTTP_HOST': '127.0.0.1:20380'}
    if builds:
        environ['cfconverter.builds_root'] = str(builds)
    output = api.application(environ, lambda status, headers: result.append((status, dict(headers))))
    return int(result[0][0].split()[0]), result[0][1], b''.join(output)


class ConverterTests(unittest.TestCase):
    def setUp(self):
        temp_root = HERE.parent / 'Builds/Intermediates/cfconverter/tests'
        temp_root.mkdir(parents=True, exist_ok=True)
        self.t = tempfile.TemporaryDirectory(prefix='cfconverter-test-', dir=temp_root)
        self.addCleanup(self.t.cleanup)
        self.root = Path(self.t.name)
        self.builds = self.root / 'Builds'

    def prepare_search_indexes(self):
        """Small real SQLite schemas matching all nine producer contracts."""
        for provider, relative in SEARCH_SOURCES.items():
            source = self.builds / 'Databases' / relative
            source.parent.mkdir(parents=True, exist_ok=True)
            with sqlite3.connect(source) as db:
                if provider == 'pd12m':
                    db.executescript("""CREATE TABLE images(sample_id TEXT,caption TEXT,source TEXT,mime_type TEXT,license TEXT,image_url TEXT);
                        INSERT INTO images VALUES('pd-one','Blue mountain','Photo archive','image/jpeg','CC0-1.0','https://pd12m.s3.amazonaws.com/test/image.jpg');""")
                elif provider == 'objaverse':
                    db.executescript("""CREATE TABLE assets(uid TEXT,name TEXT,description TEXT,tags TEXT,categories TEXT,license TEXT,creator TEXT,viewer_url TEXT,thumbnail_url TEXT,commercial_ok INTEGER);
                        INSERT INTO assets VALUES('ob-one','Blue dragon','dragon','creature','model','by','Author','https://sketchfab.com/models/test','https://sketchfab.com/test.jpg',1);
                        INSERT INTO assets VALUES('ob-no','Private model','private','secret','model','NC','Author','https://example.org/private','',0);""")
                elif provider == 'polyhaven':
                    db.executescript("""CREATE TABLE assets(id TEXT,title TEXT,description TEXT,license TEXT,creator TEXT,source_url TEXT,thumbnail_url TEXT,asset_type TEXT,category TEXT,tags TEXT);
                        INSERT INTO assets VALUES('ph-one','Blue rock','stone','CC0','Maker','https://polyhaven.com/a/rock','https://polyhaven.com/rock.png','texture','terrain','rock');""")
                elif provider == 'mixamo':
                    db.executescript("""CREATE TABLE animations(motion_id TEXT,prompt TEXT,description TEXT,text TEXT);
                        CREATE TABLE characters(character_id TEXT,name TEXT);
                        INSERT INTO animations VALUES('mx-one','Blue walk','walking','walk cycle');
                        INSERT INTO characters VALUES('mx-two','Blue model');""")
                else:
                    db.executescript("""CREATE TABLE assets(id TEXT,title TEXT,description TEXT,url TEXT,local_path TEXT,mime_type TEXT,license TEXT,creator TEXT,source_url TEXT,svg TEXT);
                        INSERT INTO assets VALUES('item-one','Blue icon','square icon','https://example.org/blue.svg','','image/svg+xml','CC0','Artist','https://example.org/blue.svg','<svg xmlns="http://www.w3.org/2000/svg"></svg>');""")
        return self.builds / 'Databases' / SEARCH_SOURCES['pd12m']

    def test_converter_setup_reuses_owned_indexes_without_server_or_network(self):
        from build.shared.providers import ensure
        self.prepare_search_indexes()
        ensure(HERE, self.builds, prepared_only=True)
        missing = self.builds / 'Databases' / SEARCH_SOURCES['heroicons']
        missing.unlink()
        with self.assertRaisesRegex(FileNotFoundError, '--acquire-providers'):
            ensure(HERE, self.builds)
        self.assertTrue((HERE / 'build/data/indexing/build_heroicons_index.py').is_file())
        self.assertNotIn('CinterForgeServer', (HERE/'build/shared/providers.py').read_text())

    def test_mac_setup_reuses_indexes_with_legacy_provider_validator(self):
        """Normal Setup must not require the newer acquisition-only argument.

        This guards against the real HOPE-DEV failure: ensure() got an
        unexpected keyword argument 'acquire', despite all nine indexes being
        present. A default Setup must not invoke provider acquisition.
        """
        from types import SimpleNamespace
        from build.shared import lifecycle

        checks = []

        def existing_validator(repo, builds, *, prepared_only=False):
            checks.append((repo, builds, prepared_only))

        args = SimpleNamespace(offline_browser=True, allow_partial=False,
                               prepared_only=False, acquire_providers=False,
                               target_mib=2048, dependencies=None)
        with patch.object(lifecycle, 'ensure', side_effect=existing_validator), \
             patch.object(lifecycle, 'build_search') as search, \
             patch.object(lifecycle, 'install', return_value={'engines': {}, 'missing': []}):
            lifecycle.setup(HERE, self.builds, 'mac', args)

        self.assertEqual(checks, [(HERE, self.builds, False)])
        search.assert_called_once_with(self.builds, target_mib=2048)

    def test_engine_installer_uses_current_source_not_cached_bytecode(self):
        import py_compile
        from build.shared import lifecycle
        source = self.root / 'build/shared/engines.py'
        source.parent.mkdir(parents=True)
        source.write_text('def install(*args, **kwargs): return "old"\n')
        py_compile.compile(str(source), doraise=True)
        original = source.stat()
        source.write_text('def install(*args, **kwargs): return "new"\n')
        os.utime(source, ns=(original.st_atime_ns, original.st_mtime_ns))
        self.assertEqual(lifecycle.install(self.root, self.builds, 'mac'), 'new')

    def test_engine_failure_precedes_catalog_processing(self):
        from types import SimpleNamespace
        from build.shared import lifecycle
        args = SimpleNamespace(offline_browser=True, allow_partial=False,
                               prepared_only=False, acquire_providers=False,
                               target_mib=2048, dependencies=None)
        with patch.object(lifecycle, 'install', side_effect=RuntimeError('Assimp missing')), \
             patch.object(lifecycle, 'ensure') as ensure, \
             patch.object(lifecycle, 'build_search') as search:
            with self.assertRaisesRegex(RuntimeError, 'Assimp missing'):
                lifecycle.setup(HERE, self.builds, 'mac', args)
        ensure.assert_not_called()
        search.assert_not_called()

    def test_provider_acquisition_is_explicitly_opted_in(self):
        """The acquisition keyword is used only for --acquire-providers."""
        from types import SimpleNamespace
        from build.shared import lifecycle

        args = SimpleNamespace(offline_browser=True, allow_partial=False,
                               prepared_only=False, acquire_providers=True,
                               target_mib=2048, dependencies=None)
        with patch.object(lifecycle, 'ensure') as ensure_providers, \
             patch.object(lifecycle, 'build_search'), \
             patch.object(lifecycle, 'install', return_value={'engines': {}, 'missing': []}):
            lifecycle.setup(HERE, self.builds, 'mac', args)

        ensure_providers.assert_called_once_with(HERE, self.builds, acquire=True)

    def write_content_packs_fixture(self):
        """Two real local models and one absent model in the authored CSV format."""
        import csv
        assets = self.builds / 'Assets'
        source = assets / 'ContentPacks/assets/AssetMigration.csv'
        source.parent.mkdir(parents=True, exist_ok=True)
        (assets / 'Animated').mkdir(parents=True, exist_ok=True)
        # Minimal valid GLB v2 with one JSON chunk, no visual geometry.
        import struct
        payload = b'{"asset":{"version":"2.0"}}'
        payload += b' ' * (-len(payload) % 4)
        model = b'glTF' + struct.pack('<II', 2, 20 + len(payload)) + \
                struct.pack('<I4s', len(payload), b'JSON') + payload
        (assets / 'Animated/solid.glb').write_bytes(model)
        (assets / 'Animated/voxel.glb').write_bytes(model)
        columns = ['Asset Name', 'Minecraft Name', 'Command Name', 'Pack Name',
                   'Top Level Folder', 'UCI', 'Source Format', 'Blockify Resolution', 'Notes']
        entries = [
            ('Solid', 'Solid character', 'solid', 'Wild Kingdom', 'SOLID', '0', 'Animated/solid.glb'),
            ('Voxel', 'Voxel creature', 'voxel', 'Wild Kingdom', 'VOXEL', '32', 'Animated/voxel.glb'),
            ('Absent', 'Missing model', 'missing', 'City Stories', 'MISSING', '96', 'Animated/missing.glb'),
        ]
        with source.open('w', newline='', encoding='utf-8') as handle:
            writer = csv.DictWriter(handle, fieldnames=columns)
            writer.writeheader()
            for name, minecraft, command, pack, uci, resolution, path in entries:
                writer.writerow({'Asset Name': name, 'Minecraft Name': minecraft,
                                'Command Name': command, 'Pack Name': pack,
                                'Top Level Folder': 'Animated', 'UCI': uci,
                                'Source Format': 'glb', 'Blockify Resolution': resolution,
                                'Notes': 'Source Path: ' + path})
        return source

    def test_content_pack_spreadsheet_plan_reports_real_readiness(self):
        self.write_content_packs_fixture()
        code, _, body = wsgi('/creative-suite/media-encoder/api/packs/plan', builds=self.builds)
        self.assertEqual(code, 200)
        plan = json.loads(body)
        self.assertEqual((plan['total'], plan['available'], plan['missing'], plan['solid']), (3,2,1,1))
        self.assertEqual(plan['rows'][0]['kind'], 'solid')
        self.assertEqual(plan['rows'][1]['model_url'], '/assets/Animated/voxel.glb')
        self.assertIsNone(plan['rows'][2]['model_url'])
        self.assertEqual({pack['name'] for pack in plan['packs']}, {'Wild Kingdom', 'City Stories'})

    def test_spreadsheet_solid_pack_draft_preserves_original_glb(self):
        self.write_content_packs_fixture()
        code, _, body = wsgi('/creative-suite/media-encoder/api/packs/solid',
            method='POST', content_type='application/json', builds=self.builds,
            body=json.dumps({'uci':'SOLID'}).encode())
        self.assertEqual(code, 201, body)
        result = json.loads(body)
        self.assertFalse(result['publishable'])
        self.assertEqual(result['kind'], 'solid')
        path = self.builds / 'Intermediates/Packs/ConverterImports' / (result['id'] + '.zip')
        with zipfile.ZipFile(path) as archive:
            self.assertEqual(archive.read('Solid/source.glb'), (self.builds/'Assets/Animated/solid.glb').read_bytes())
            pack = json.loads(archive.read('pack.json'))
            self.assertEqual(pack['project']['pack_name'], 'Wild Kingdom')
            self.assertEqual(pack['project']['resolution'], 0)
            manifest = json.loads(archive.read('source-manifest.json'))
            self.assertEqual(manifest['files']['Solid/source.glb'], hashlib.sha256(archive.read('Solid/source.glb')).hexdigest())
        code, _, body = wsgi('/creative-suite/media-encoder/api/packs/solid',
            method='POST', content_type='application/json', builds=self.builds,
            body=json.dumps({'uci':'VOXEL'}).encode())
        self.assertEqual(code, 400)
        self.assertIn(b'JavaScript Blockify', body)

    def test_spreadsheet_blockify_draft_retains_pack_and_uci(self):
        self.write_content_packs_fixture()
        payload = {'blockify': {'schema':'cinterforge-blockify-v3',
                   'dimensions': {'width':2,'height':2,'depth':2},
                   'base_voxels':[{'x':0,'y':0,'z':0,'r':100,'g':20,'b':0}],
                   'voxel_edits':[], 'resolution':32},
                   'source': {'provider':'other','asset_id':'spoofed'},
                   'project': {'uci':'VOXEL', 'pack_name':'untrusted browser name'}}
        code, _, body = wsgi('/creative-suite/media-encoder/api/blockify/draft',
                             method='POST', content_type='application/json',
                             builds=self.builds, body=json.dumps(payload).encode())
        self.assertEqual(code, 201, body)
        path = self.builds / 'Intermediates/Packs/ConverterImports' / (json.loads(body)['id']+'.zip')
        with zipfile.ZipFile(path) as archive:
            pack = json.loads(archive.read('pack.json'))
            source = json.loads(archive.read('Source/provenance.json'))
            self.assertEqual(pack['project']['pack_name'], 'Wild Kingdom')
            self.assertEqual(pack['project']['uci'], 'VOXEL')
            self.assertEqual(source['provider'], 'shared-assets')
            self.assertEqual(source['asset_id'], 'VOXEL')
            self.assertNotIn('spoofed', str(source))

    def test_spreadsheet_csv_import_is_explicit_validated_and_backed_up(self):
        source = self.write_content_packs_fixture()
        original = source.read_bytes()
        code, _, body = wsgi('/creative-suite/media-encoder/api/packs/spreadsheet',
                             method='POST', content_type='text/csv; charset=utf-8',
                             builds=self.builds, body=original)
        self.assertEqual(code, 200, body)
        self.assertFalse(json.loads(body)['changed'])
        self.assertEqual(source.read_bytes(), original)
        modified = original.replace(b'Voxel creature', b'Blue creature')
        code, _, body = wsgi('/creative-suite/media-encoder/api/packs/spreadsheet',
                             method='POST', content_type='text/csv',
                             builds=self.builds, body=modified)
        self.assertEqual(code, 200, body)
        self.assertTrue(json.loads(body)['changed'])
        self.assertEqual(source.read_bytes(), modified)
        old_hash = hashlib.sha256(original).hexdigest()[:16]
        backup = source.parent / ('AssetMigration.backup-' + old_hash + '.csv')
        self.assertEqual(backup.read_bytes(), original)
        broken = modified.replace(b'Animated/voxel.glb', b'../../private.glb')
        code, _, body = wsgi('/creative-suite/media-encoder/api/packs/spreadsheet',
                             method='POST', content_type='text/csv', builds=self.builds,
                             body=broken)
        self.assertEqual(code, 400, body)
        self.assertEqual(source.read_bytes(), modified)

    def test_converter_generates_babylon_pack_review_pages_from_actual_drafts(self):
        from api.asset_gallery import generate_pack_reviews
        self.write_content_packs_fixture()
        status, _, body = wsgi('/creative-suite/media-encoder/api/packs/solid',
            method='POST', content_type='application/json', builds=self.builds,
            body=json.dumps({'uci':'SOLID'}).encode())
        self.assertEqual(status, 201, body)
        payload = {'blockify': {'schema':'cinterforge-blockify-v3',
                   'dimensions': {'width':2,'height':2,'depth':2},
                   'base_voxels':[{'x':0,'y':0,'z':0,'r':255,'g':0,'b':0}],
                   'voxel_edits':[], 'resolution':32},
                   'source':{}, 'project': {'uci':'VOXEL'}}
        status, _, body = wsgi('/creative-suite/media-encoder/api/blockify/draft',
            method='POST', content_type='application/json', builds=self.builds,
            body=json.dumps(payload).encode())
        self.assertEqual(status, 201, body)
        report = generate_pack_reviews(self.builds)
        self.assertEqual(report['assets'], 2)
        self.assertEqual(report['spreadsheet_assets'], 3)
        self.assertEqual(report['missing_sources'], 1)
        root = self.builds / 'Assets/PackReviews'
        self.assertTrue((root / 'index.html').is_file())
        self.assertTrue((root / 'Viewer/CIFBlockifyBatch.js').is_file())
        page = (root / 'Wild Kingdom/index.html').read_text()
        self.assertIn('Babylon preview', page)
        self.assertIn('../Viewer/CIFBlockifyBatch.js', page)
        self.assertIn('../../_viewer/babylon.js', page) if report['viewer'] == 'pinned-local' else self.assertIn('https://cdn.babylonjs.com/babylon.js',page)
        gallery = root / 'Wild Kingdom/Gallery'
        solid_key = 'asset-' + hashlib.sha256(b'SOLID').hexdigest()[:24]
        voxel_key = 'asset-' + hashlib.sha256(b'VOXEL').hexdigest()[:24]
        self.assertEqual((gallery/(solid_key+'.glb')).read_bytes(), (self.builds/'Assets/Animated/solid.glb').read_bytes())
        self.assertIn('base_voxels', (gallery/(voxel_key+'.js')).read_text())
        assets = (gallery/'assets.js').read_text()
        self.assertIn('Solid character', assets)
        self.assertIn('Voxel creature', assets)
        self.assertEqual(len(list(gallery.glob('*.glb'))),1)
        self.assertFalse(json.loads((root/'generated.json').read_text())['publishable'])
        # Rebuild is reproducible, and both independent source models stay untouched.
        self.assertEqual(generate_pack_reviews(self.builds)['assets'],2)

    def test_pack_review_does_not_replace_last_good_output_on_hash_mismatch(self):
        from api.asset_gallery import generate_pack_reviews
        self.write_content_packs_fixture()
        status, _, body = wsgi('/creative-suite/media-encoder/api/packs/solid',
            method='POST', content_type='application/json', builds=self.builds,
            body=json.dumps({'uci':'SOLID'}).encode())
        self.assertEqual(status, 201, body)
        path = self.builds / 'Intermediates/Packs/ConverterImports' / (json.loads(body)['id']+'.zip')
        before = generate_pack_reviews(self.builds)
        receipt = (self.builds/'Assets/PackReviews/generated.json').read_bytes()
        # A maliciously altered draft cannot replace a previously generated gallery.
        with zipfile.ZipFile(path, 'a') as archive:
            archive.writestr('Solid/source.glb', b'glTF' + bytes(32))
        with self.assertRaisesRegex(ValueError,'checksum mismatch'):
            generate_pack_reviews(self.builds)
        self.assertEqual((self.builds/'Assets/PackReviews/generated.json').read_bytes(), receipt)
        self.assertEqual(before['assets'],1)

    def test_pack_review_route_serves_browser_gallery_on_localhost(self):
        import threading
        import urllib.request
        from ConverterLocalServer import serve
        self.write_content_packs_fixture()
        server = serve(HERE / 'web', self.builds)
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        url = f'http://127.0.0.1:{server.server_port}'
        with urllib.request.urlopen(url+'/pack-reviews') as response:
            self.assertEqual(response.status, 200)
            self.assertIn(b'Content Pack authoring reviews', response.read())
        with urllib.request.urlopen(url+'/assets/PackReviews/Wild%20Kingdom/index.html') as response:
            self.assertEqual(response.status, 200)
            self.assertIn(b'Pack Review', response.read())
        status, _, body = wsgi('/creative-suite/media-encoder/api/packs/reviews',
            method='POST', builds=self.builds)
        self.assertEqual(status, 200, body)
        self.assertEqual(json.loads(body)['assets'], 0)

    def test_spreadsheet_rejects_unsafe_models_and_broken_inputs(self):
        source = self.write_content_packs_fixture()
        value = source.read_text(encoding='utf-8')
        source.write_text(value.replace('Animated/missing.glb', 'Animated/../secret.glb'), encoding='utf-8')
        status, _, body = wsgi('/creative-suite/media-encoder/api/packs/plan', builds=self.builds)
        self.assertEqual(status, 400)
        self.assertIn(b'Invalid ContentPacks model path', body)
        source.write_text(value, encoding='utf-8')
        (self.builds / 'Assets/Animated/escape.glb').symlink_to(self.root / 'private.glb')
        source.write_text(value.replace('Animated/missing.glb', 'Animated/escape.glb'), encoding='utf-8')
        status, _, body = wsgi('/creative-suite/media-encoder/api/packs/plan', builds=self.builds)
        self.assertEqual(status, 400)
        self.assertIn(b'symlink', body)

    def test_blockify_creates_private_plugins_draft_and_downloads_it(self):
        body = {'blockify': {'schema':'cinterforge-blockify-v3',
                            'dimensions':{'width':2,'height':2,'depth':2},
                            'base_voxels':[{'x':0,'y':0,'z':0,'r':255,'g':0,'b':0}],
                            'voxel_edits':[], 'resolution':16},
                'source':{'provider':'objaverse','asset_id':'ob-one',
                          'title':'Blue dragon','license':'by','creator':'Author',
                          'source_url':'https://sketchfab.com/models/test'}}
        code, _, raw = wsgi('/creative-suite/media-encoder/api/blockify/draft',
                             method='POST', body=json.dumps(body).encode(),
                             content_type='application/json', builds=self.builds)
        self.assertEqual(code,201,raw)
        created=json.loads(raw)
        self.assertEqual(created['status'],'authoring')
        self.assertFalse(created['publishable'])
        path=self.builds / 'Intermediates/Packs/ConverterImports' / (created['id']+'.zip')
        self.assertTrue(path.is_file())
        with zipfile.ZipFile(path) as archive:
            self.assertEqual(set(archive.namelist()), {'pack.json','Blockify/base.blockify.json',
                              'Source/provenance.json','source-manifest.json'})
            pack=json.loads(archive.read('pack.json'))
            self.assertFalse(pack['publishable'])
            self.assertEqual(pack['owner'],'CinterForgePlugins')
            self.assertTrue(pack['requires_plugins_build_stage_test'])
            self.assertEqual(json.loads(archive.read('Source/provenance.json'))['asset_id'],'ob-one')
            manifest=json.loads(archive.read('source-manifest.json'))
            for filename, sha in manifest['files'].items():
                self.assertEqual(hashlib.sha256(archive.read(filename)).hexdigest(),sha)
        status, headers, data=wsgi(created['download'],builds=self.builds)
        self.assertEqual(status,200)
        self.assertEqual(headers['Content-Type'],'application/zip')
        self.assertEqual(data,path.read_bytes())
        invalid={**body, 'source':{'source_url':'file:///etc/passwd'}}
        status,_,data=wsgi('/creative-suite/media-encoder/api/blockify/draft',
                           method='POST',body=json.dumps(invalid).encode(),builds=self.builds)
        self.assertEqual(status,400)
        self.assertIn(b'HTTP(S)',data)
        invalid={**body,'blockify':{**body['blockify'],'base_voxels':[]}}
        status,_,data=wsgi('/creative-suite/media-encoder/api/blockify/draft',
                           method='POST',body=json.dumps(invalid).encode(),builds=self.builds)
        self.assertEqual(status,400)
        self.assertEqual(len(list(path.parent.glob('*.zip'))),1)

    def test_mac_stage_packages_single_catalog_and_preserves_previous_stage(self):
        from build.shared.full_release import stage
        self.prepare_search_indexes()
        db=build_search(self.builds)
        vendor=self.root/'vendor'
        vendor.mkdir()
        for name in ('babylon.js','babylonjs.loaders.min.js'):
            (vendor/name).write_text('/* test-only browser dependency */')
        build_web(HERE,self.builds,browser=vendor,require_all_platforms=False)
        built=self.builds/'CreativeSuite/Built/cfconverter/mac/2026/Output'
        built.mkdir(parents=True)
        binary=built/'Converter'
        binary.write_bytes(b'test-only-native-converter')
        (built/'ConverterDesktop').write_bytes(b'test-only-native-host')
        (built/'build-receipt.json').write_text(json.dumps({
            'key':'cfconverter','platform':'mac','sha256':hashlib.sha256(binary.read_bytes()).hexdigest(),
            'test_status':'passed','release_ready':False}))
        staged,record=stage(HERE,self.builds,'mac',allow_partial=True)
        bundled=staged/'CinterForgeConverter.app/Contents/Resources/Databases/ConverterSearch/converter_search.db'
        self.assertEqual(bundled.read_bytes(),db.read_bytes())
        self.assertTrue((staged/'CinterForgeConverter.app/Contents/Resources/api/asset_gallery.py').is_file())
        self.assertTrue(record['search_catalog_packaged'])
        self.assertFalse(record['python_runtime_packaged'])
        self.assertFalse(record['complete_for_kevin'])
        before=hashlib.sha256(bundled.read_bytes()).hexdigest()
        with self.assertRaisesRegex(RuntimeError,'not release-ready'):
            stage(HERE,self.builds,'mac',allow_partial=False)
        self.assertEqual(before,hashlib.sha256(bundled.read_bytes()).hexdigest())

    def test_native_bundle_search_uses_embedded_uncompressed_sqlite(self):
        """A Finder-launched app must never borrow a Builds or environment DB."""
        import ConverterAPI as canonical
        self.prepare_search_indexes()
        db = build_search(self.builds)
        resources = self.root / 'CinterForgeConverter.app/Contents/Resources'
        bundled = resources / 'Databases/ConverterSearch/converter_search.db'
        bundled.parent.mkdir(parents=True)
        shutil.copy2(db, bundled)
        with patch.object(canonical, '__file__', str(resources / 'ConverterAPI.py')):
            with patch.dict(os.environ, {'CFCONVERTER_SEARCH_DB': str(self.root / 'wrong.db')}):
                resolved = canonical._search_db({'cfconverter.builds_root': str(self.root / 'missing-builds')})
                self.assertEqual(resolved, bundled)
                results = canonical._search_results({'cfconverter.builds_root': str(self.root / 'missing-builds')},
                                                    'blue', 'pd12m', 10)
                self.assertEqual(results['sources'][0]['results'][0]['id'], 'pd-one')
                bundled.unlink()
                with self.assertRaises(FileNotFoundError):
                    canonical._search_results({'cfconverter.builds_root': str(self.builds)},
                                              'blue', 'pd12m', 10)

    def test_mac_stage_large_database_copy_and_zip_progress(self):
        from build.shared.full_release import _copy_large_resource, zip_tree
        root = self.root / 'staged'
        root.mkdir()
        src = self.root / 'source.db'
        src.write_bytes(b'a' * (1024 * 1024 + 17))
        target = root / 'bundled.db'
        _copy_large_resource(src, target, label='Test DB')
        self.assertEqual(hashlib.sha256(src.read_bytes()).digest(),
                         hashlib.sha256(target.read_bytes()).digest())
        dest = self.root / 'release.zip'
        zip_tree(root, dest)
        with zipfile.ZipFile(dest) as archive:
            self.assertEqual(archive.read('staged/bundled.db'), src.read_bytes())

    def test_media_encoder_upload_reports_real_byte_progress(self):
        source = (HERE / 'web/MediaEncoder/app.js').read_text()
        self.assertIn('new XMLHttpRequest()', source)
        self.assertIn('transfer.upload.addEventListener("progress"', source)
        self.assertIn('uploadWithProgress(form, file, index + 1, files.length)', source)
        self.assertNotIn('request("/upload", {method:"POST"', source)

    def test_mac_setup_provisions_missing_imagemagick_without_claiming_portability(self):
        """An absent developer `magick` is installed by Setup; not bundled."""
        from build.shared import engines
        bin_folder = self.root / 'tools'
        bin_folder.mkdir()
        for name in ('ffmpeg', 'ffprobe', 'assimp', 'magick'):
            executable = bin_folder / name
            executable.write_text('#!/bin/sh\nexit 0\n')
            executable.chmod(0o755)
        installed = False

        def lookup(names):
            return bin_folder / 'magick' if installed and 'magick' in names else None

        class InstalledBrew:
            def __init__(self, command, **kwargs):
                nonlocal installed
                self.assert_brew_command(command, kwargs)
                installed = True
                self.stdout = iter(['==> Installing imagemagick-full\n'])

            def assert_brew_command(self, command, kwargs):
                self_test.assertEqual(command, ['/opt/homebrew/bin/brew', 'install', '--no-ask', 'imagemagick-full'])
                self_test.assertEqual(kwargs['stdin'], subprocess.DEVNULL)
                self_test.assertEqual(kwargs['stderr'], subprocess.STDOUT)
                for name in ('HOMEBREW_NO_AUTO_UPDATE', 'HOMEBREW_NO_ASK',
                             'HOMEBREW_NO_ENV_HINTS'):
                    self_test.assertEqual(kwargs['env'][name], '1')

            def __enter__(self):
                return self

            def __exit__(self, *_):
                pass

            def wait(self):
                return 0

        self_test = self
        def which(name):
            return str(bin_folder / name) if name in ('ffmpeg','ffprobe','assimp') else None

        with patch.object(engines.sys, 'platform', 'darwin'), \
             patch.object(engines, '_existing_mac_engine', side_effect=lookup), \
             patch.object(engines, '_homebrew_executable', return_value='/opt/homebrew/bin/brew'), \
             patch.object(engines.subprocess, 'Popen', side_effect=InstalledBrew) as install, \
             patch.object(engines.shutil, 'which', side_effect=which):
            result = engines.install(HERE, self.builds, 'mac', strict=True)
        install.assert_called_once()
        self.assertEqual(result['missing'], [])
        self.assertEqual(Path(result['engines']['magick']['path']), bin_folder / 'magick')
        self.assertFalse(result['engines']['magick']['packaged'])

    def test_mac_setup_provisions_missing_assimp_cli_once_and_reuses_keg(self):
        from build.shared import engines
        bin_folder = self.root / 'sdk/bin'
        bin_folder.mkdir(parents=True)
        for name in ('ffmpeg', 'ffprobe', 'magick'):
            (bin_folder / name).write_text('#!/bin/sh\nexit 0\n')
            (bin_folder / name).chmod(0o755)
        keg = self.root / 'brew/Cellar/assimp/6/bin/assimp'
        def lookup(names):
            return keg if 'assimp' in names and keg.is_file() else None
        def which(name):
            return str(bin_folder / name) if (bin_folder / name).is_file() else None
        class InstalledBrew:
            stdout = iter(['==> Installing assimp\n'])
            def __init__(self, command, **kwargs):
                self_test.assertEqual(command, ['/opt/homebrew/bin/brew', 'install', '--no-ask', 'assimp'])
                self_test.assertEqual(kwargs['stdin'], subprocess.DEVNULL)
                self_test.assertEqual(kwargs['env']['HOMEBREW_NO_AUTO_UPDATE'], '1')
                keg.parent.mkdir(parents=True)
                keg.write_text('#!/bin/sh\nexit 0\n')
                keg.chmod(0o755)
            def __enter__(self): return self
            def __exit__(self, *_): pass
            def wait(self): return 0
        self_test = self
        with patch.object(engines.sys, 'platform', 'darwin'), \
             patch.object(engines, '_existing_mac_engine', side_effect=lookup), \
             patch.object(engines, '_homebrew_executable', return_value='/opt/homebrew/bin/brew'), \
             patch.object(engines.subprocess, 'Popen', side_effect=InstalledBrew) as provision, \
             patch.object(engines.shutil, 'which', side_effect=which):
            first = engines.install(HERE, self.builds, 'mac', strict=True)
            second = engines.install(HERE, self.builds, 'mac', strict=True)
        provision.assert_called_once()
        self.assertEqual(first, second)
        self.assertEqual(first['missing'], [])
        self.assertEqual(first['engines']['assimp']['path'], str(keg))
        self.assertFalse(first['engines']['assimp']['packaged'])

    def test_mac_assimp_keg_detected_without_shell_path(self):
        from build.shared import engines
        keg = self.root / 'brew/Cellar/assimp/6/bin/assimp'
        keg.parent.mkdir(parents=True)
        keg.write_text('#!/bin/sh\nexit 0\n')
        keg.chmod(0o755)
        with patch.object(engines.sys, 'platform', 'darwin'), \
             patch.object(engines, '_homebrew_executable', return_value='/opt/homebrew/bin/brew'), \
             patch.object(engines.subprocess, 'run', return_value=subprocess.CompletedProcess([], 0, str(keg.parent.parent)+'\n', '')) as query:
            self.assertEqual(engines._existing_mac_engine(('assimp',)), keg)
        self.assertEqual(query.call_args.args[0], ['/opt/homebrew/bin/brew', '--prefix', '--installed', 'assimp'])

    def test_mac_imagemagick_outdated_clt_reports_actionable_error(self):
        """Do not collapse Homebrew's known CLT failure into a generic exit 1."""
        from build.shared import engines

        class FailedBrew:
            stdout = iter([
                '==> Downloading imagemagick-full\n',
                'Error: Your Command Line Tools are too outdated.\n',
                'Update them from Software Update in System Settings.\n',
            ])

            def __enter__(self):
                return self

            def __exit__(self, *_):
                return None

            def wait(self):
                return 1

        with patch.object(engines.sys, 'platform', 'darwin'), \
             patch.object(engines, '_homebrew_executable', return_value='/opt/homebrew/bin/brew'), \
             patch.object(engines.subprocess, 'Popen', return_value=FailedBrew()):
            with self.assertRaisesRegex(RuntimeError, 'Command Line Tools are outdated') as error:
                engines._provision_mac_imagemagick()
        self.assertIn('Software Update', str(error.exception))
        self.assertIn('will be reused', str(error.exception))

    def test_mac_imagemagick_homebrew_unexpected_failure_includes_log_tail(self):
        from build.shared import engines

        class FailedBrew:
            stdout = iter(['Error: bottle unavailable for this platform\n'])

            def __enter__(self):
                return self

            def __exit__(self, *_):
                return None

            def wait(self):
                return 7

        with patch.object(engines.sys, 'platform', 'darwin'), \
             patch.object(engines, '_homebrew_executable', return_value='/opt/homebrew/bin/brew'), \
             patch.object(engines.subprocess, 'Popen', return_value=FailedBrew()):
            with self.assertRaisesRegex(RuntimeError, 'bottle unavailable') as error:
                engines._provision_mac_imagemagick()
        self.assertIn('exit 7', str(error.exception))

    def test_search_reuse_skips_second_full_db_hash_and_rebuild(self):
        """A verified filesystem receipt avoids rereading multi-GiB search data."""
        from build.shared import package
        self.prepare_search_indexes()
        first = build_search(self.builds)
        marker = first.with_suffix('.reuse.json')
        self.assertTrue(marker.is_file())
        with patch.object(package, 'digest', side_effect=AssertionError('Unnecessary rehash')):
            self.assertEqual(build_search(self.builds), first)
        # Existing pre-upgrade catalogs are verified once, then fast-reused.
        marker.unlink()
        with patch.object(package, 'digest', wraps=package.digest) as digest_once:
            self.assertEqual(build_search(self.builds), first)
            digest_once.assert_called_once_with(first)
        with patch.object(package, 'digest', side_effect=AssertionError('Unnecessary rehash')):
            self.assertEqual(build_search(self.builds), first)

    def test_search_reuse_invalidates_when_provider_changes(self):
        """Editing an upstream index forces FTS reconstruction, not stale reuse."""
        self.prepare_search_indexes()
        first = build_search(self.builds)
        old_mtime = first.stat().st_mtime_ns
        source = self.builds / 'Databases' / SEARCH_SOURCES['pd12m']
        with sqlite3.connect(source) as db:
            db.execute("INSERT INTO images VALUES('pd-two','Red hill','New','image/jpeg','CC0','https://a.example/two.jpg')")
        os.utime(source, ns=(old_mtime + 2_000_000_000, old_mtime + 2_000_000_000))
        second = build_search(self.builds)
        self.assertEqual(first, second)
        with sqlite3.connect(second) as db:
            self.assertEqual(db.execute('SELECT COUNT(*) FROM assets').fetchone()[0], 11)

    def test_pinned_dependency_download_reports_bytes_and_rejects_truncation(self):
        from build.shared import engines
        class FakeResponse(BytesIO):
            def __init__(self, payload, reported):
                super().__init__(payload)
                self.headers = {'Content-Length': str(reported)}
        destination = self.root / 'engine.archive'
        with patch.object(engines, 'urlopen', return_value=FakeResponse(b'abc', 3)):
            engines._download_pinned_archive('https://example.test/archive', destination, 'magick')
        self.assertEqual(destination.read_bytes(), b'abc')
        with patch.object(engines, 'urlopen', return_value=FakeResponse(b'abc', 5)):
            with self.assertRaisesRegex(RuntimeError, 'Truncated magick download'):
                engines._download_pinned_archive('https://example.test/archive', destination, 'magick')

    def test_mac_setup_locates_existing_imagemagick_without_shell_path(self):
        """Existing Homebrew SDKs can be used for development, not claimed portable."""
        from build.shared import engines
        sdk = self.root / 'homebrew/opt/imagemagick'
        binary = sdk / 'bin/magick'
        binary.parent.mkdir(parents=True)
        binary.write_bytes(b'#!/bin/sh\nexit 0\n')
        binary.chmod(0o755)
        detected_brew = lambda name: '/usr/local/bin/brew' if name == 'brew' else None
        def existing_formula(command, **_):
            if command[-1] == 'imagemagick-full':
                return subprocess.CompletedProcess(command, 1, '', 'not installed')
            return subprocess.CompletedProcess(command, 0, str(sdk)+'\n', '')
        with patch.object(engines.sys, 'platform', 'darwin'):
            with patch.object(engines.shutil, 'which', side_effect=detected_brew):
                with patch.object(engines.subprocess, 'run', side_effect=existing_formula):
                    self.assertEqual(engines._existing_mac_engine(('magick', 'convert')), binary)
        # A dynamically linked Homebrew executable cannot be bundled by copying it.
        self.assertEqual(engines._existing_mac_engine(('magick', 'convert')), None)


    def test_mac_existing_full_keg_wins_over_standard_and_missing_path(self):
        """The full formula is keg-only; don't require PATH or a brew link."""
        from build.shared import engines
        installed = self.root / 'brew/Cellar/imagemagick-full/7.1.2/bin/magick'
        installed.parent.mkdir(parents=True)
        installed.write_text('#!/bin/sh\nexit 0\n')
        installed.chmod(0o755)
        regular = self.root / 'brew/Cellar/imagemagick/7.1.2/bin/magick'
        regular.parent.mkdir(parents=True)
        regular.write_text('#!/bin/sh\nexit 0\n')
        regular.chmod(0o755)

        commands = []
        def brew_prefix(command, **_):
            commands.append(command)
            return subprocess.CompletedProcess(command, 0,
                str(installed.parent.parent) + '\n' if command[-1] == 'imagemagick-full'
                else str(regular.parent.parent) + '\n', '')
        with patch.object(engines.sys, 'platform', 'darwin'), \
             patch.object(engines, '_homebrew_executable', return_value='/opt/homebrew/bin/brew'), \
             patch.object(engines.subprocess, 'run', side_effect=brew_prefix), \
             patch.object(engines.shutil, 'which', return_value=None):
            self.assertEqual(engines._existing_mac_engine(('magick', 'convert')), installed)
        self.assertEqual(commands[0], ['/opt/homebrew/bin/brew', '--prefix', '--installed', 'imagemagick-full'])

    def test_mac_keg_prefix_must_be_installed_not_merely_predicted(self):
        """Do not accept Homebrew's uninstalled formula destination as installed."""
        from build.shared import engines
        completed = subprocess.CompletedProcess([], 1, '', 'not installed')
        with patch.object(engines.sys, 'platform', 'darwin'), \
             patch.object(engines, '_homebrew_executable', return_value='/opt/homebrew/bin/brew'), \
             patch.object(engines.subprocess, 'run', return_value=completed):
            self.assertIsNone(engines._existing_mac_engine(('magick',)))

    def test_search_budget_is_two_gib_across_entry_points(self):
        """The separate search ZIP limit is 2048 MiB; the embedded DB is raw."""
        import inspect
        from build.shared import package
        self.assertEqual(inspect.signature(package.build_search).parameters['target_mib'].default, 2048)
        self.assertIn('default=2048', (HERE / 'build.py').read_text())
        self.assertIn('2048 * 1024 * 1024', (HERE / 'build/shared/package.py').read_text())
        self.assertIn('2048 * 1024 * 1024', (HERE / 'build.py').read_text())

    def test_mac_gui_resolves_setup_engines_without_finder_path(self):
        swift = (HERE/'web/desktop/ConverterDesktop.swift').read_text()
        self.assertIn('CreativeSuite/SDKs/cfconverter/mac/manifest.json', swift)
        for name in ('FFMPEG','FFPROBE','MAGICK','ASSIMP'):
            self.assertIn('CFCONVERTER_'+name, swift)
        self.assertIn('isExecutableFile(atPath: declared)', swift)

    def test_frontend_routes_use_single_blockify_and_canonical_api(self):
        from api import converter as compatibility
        import ConverterAPI as canonical
        self.assertIs(compatibility._search_results,canonical._search_results)
        self.assertIn('Export Pack authoring draft',(HERE/'web/Blockify/index.html').read_text())
        for file in ('web/MediaEncoder/app.js', 'web/DataSources/index.html'):
            source = (HERE/file).read_text()
            self.assertIn('/assets-library/asset?candidate=1', source)
            self.assertIn('CINTERFORGE_DESKTOP_HOST', source)
            self.assertNotIn('Open in Blockify', source)
            self.assertNotIn('Use in Blockify', source)

    def test_single_compact_index_all_providers_search_and_local_svg(self):
        source = self.prepare_search_indexes()
        before = hashlib.sha256(source.read_bytes()).hexdigest()
        database = build_search(self.builds)
        self.assertTrue(_search_ready(database))
        self.assertEqual(before, hashlib.sha256(source.read_bytes()).hexdigest())
        with sqlite3.connect(database) as conn:
            self.assertEqual(conn.execute('SELECT count(*) FROM providers').fetchone()[0], 9)
            self.assertEqual(conn.execute('SELECT count(*) FROM assets').fetchone()[0], 10)
            self.assertEqual(conn.execute('SELECT count(*) FROM svg_payloads').fetchone()[0], 1)
        payload = api._search_results({'cfconverter.builds_root': str(self.builds)}, 'blue', '', 12)
        self.assertEqual(len(payload['sources']), 9)
        pd12m = payload['sources'][0]['results'][0]
        self.assertEqual(pd12m['source_url'], 'https://pd12m.s3.amazonaws.com/test/image.jpg')
        self.assertEqual(payload['sources'][1]['results'][0]['thumbnail_url'], 'https://sketchfab.com/test.jpg')
        self.assertNotIn('Private model', str(payload))
        openclipart = next(x for x in payload['sources'] if x['provider']=='openclipart')
        preview_url = openclipart['results'][0]['thumbnail_url']
        status, headers, svg = wsgi(preview_url, builds=self.builds)
        self.assertEqual(status, 200)
        self.assertTrue(headers['Content-Security-Policy'].startswith('sandbox'))
        self.assertIn(b'<svg', svg)
        result = []
        environ = {'PATH_INFO': '/creative-suite/media-encoder/api/search',
                   'REQUEST_METHOD': 'GET', 'QUERY_STRING': 'q=blue&source=pd12m&limit=1',
                   'cfconverter.builds_root': str(self.builds)}
        output = api.application(environ, lambda status, headers: result.append(status))
        self.assertEqual(result[0].split()[0], '200')
        self.assertEqual(json.loads(b''.join(output))['sources'][0]['results'][0]['id'], 'pd-one')
        output = self.builds / 'CreativeSuite/Zipped/CinterForgeConverter-Search-2026.zip'
        with zipfile.ZipFile(output) as archive:
            self.assertEqual(archive.namelist(), ['ConverterSearch/converter_search.db', 'ConverterSearch/manifest.json'])
            self.assertIn('converter_search.db', archive.namelist()[0])

    def test_objaverse_open_acquires_verified_catalog_model(self):
        import ConverterAPI as owner
        import gzip
        import struct
        import time
        self.prepare_search_indexes()
        uid = 'a' * 32
        source = self.builds / 'Databases' / SEARCH_SOURCES['objaverse']
        with sqlite3.connect(source) as db:
            db.execute("UPDATE assets SET uid=? WHERE uid='ob-one'", (uid,))
        build_search(self.builds)
        model = self.root / 'fixture.glb'
        payload = b'{"asset":{"version":"2.0"}}'
        payload += b' ' * (-len(payload) % 4)
        model.write_bytes(struct.pack('<4sII', b'glTF', 2, 20+len(payload)) + struct.pack('<I4s', len(payload), b'JSON') + payload)
        base = '/creative-suite/media-encoder/api/search/objaverse/'
        relative = 'glbs/000-000/'+uid+'.glb'
        index_bytes = gzip.compress(json.dumps({uid: relative}).encode())
        index_url = owner.OBJAVERSE_BASE+owner.OBJAVERSE_PATHS_REVISION+'/object-paths.json.gz'
        model_url = owner.OBJAVERSE_BASE+'main/'+relative
        requests = []
        responses = {index_url:index_bytes, model_url:model.read_bytes()}

        class Response(BytesIO):
            def __init__(self, data):
                super().__init__(data)
                self.headers = {'Content-Length':str(len(data))}

        def open_request(request, timeout):
            requests.append(request.full_url)
            return Response(responses[request.full_url])

        def start_and_poll():
            status, _, body = wsgi(base+uid+'/start', method='POST', body=b'{}', content_type='application/json', builds=self.builds)
            self.assertEqual(status, 200, body)
            for _ in range(200):
                status, _, body = wsgi(base+uid+'/status', builds=self.builds)
                self.assertEqual(status, 200, body)
                receipt = json.loads(body)
                if receipt['state'] != 'downloading':
                    return receipt
                time.sleep(.01)
            self.fail('Objaverse worker did not finish')

        # Exercise the actual downloader and mapping parser with the SDK
        # explicitly unavailable, just as in the shipped stdlib bootstrap.
        with patch.dict(sys.modules, {'objaverse': None}), patch.dict(owner.OBJAVERSE_PREVIEWS, clear=True), \
                patch.object(owner, 'OBJAVERSE_PATHS_SHA256', hashlib.sha256(index_bytes).hexdigest()), \
                patch.object(owner, 'build_opener') as opener:
            opener.return_value.open.side_effect = open_request
            receipt = start_and_poll()
            self.assertEqual(receipt['state'], 'ready', receipt)
            self.assertEqual(receipt['sha256'], hashlib.sha256(model.read_bytes()).hexdigest())
            self.assertEqual(receipt['metadata']['creator'], 'Author')
            self.assertEqual(requests, [index_url,model_url])
            status, _, body = wsgi(base+uid+'/model', builds=self.builds)
            self.assertEqual((status,body), (200,model.read_bytes()))
            self.assertEqual(start_and_poll()['state'], 'ready')
            self.assertEqual(requests, [index_url,model_url])
            status, _, body = wsgi(base+'b'*32+'/start', method='POST', body=b'{}', content_type='application/json', builds=self.builds)
            self.assertEqual(status, 404, body)
            # A changed cached model marks the receipt failed and retry uses
            # the verified index, not another download of the full map.
            cached = owner.OBJAVERSE_PREVIEWS[uid]['path']
            cached.write_bytes(b'broken')
            status, _, _ = wsgi(base+uid+'/model', builds=self.builds)
            self.assertNotEqual(status, 200)
            responses[model_url] = b'not a GLB'
            self.assertEqual(start_and_poll()['state'], 'failed')
            self.assertFalse(list(cached.parent.glob('*.part')))
            responses[model_url] = model.read_bytes()
            self.assertEqual(start_and_poll()['state'], 'ready')
            self.assertEqual(requests, [index_url,model_url,model_url,model_url])

    def test_objaverse_rejects_invalid_index_and_paths(self):
        import ConverterAPI as owner
        import gzip
        uid = 'a'*32
        cache = self.root / 'objaverse'
        cache.mkdir()
        index = cache / 'object-paths.json.gz'
        for value in ('https://example.org/model.glb', 'glbs/000-000/'+'b'*32+'.glb', '../'+uid+'.glb'):
            data = gzip.compress(json.dumps({uid:value}).encode())
            index.write_bytes(data)
            with patch.object(owner, 'OBJAVERSE_PATHS_SHA256', hashlib.sha256(data).hexdigest()):
                with self.assertRaisesRegex(ValueError, 'Invalid Objaverse GLB path'):
                    owner._objaverse_model_path(cache, uid, lambda *args:None)
        with self.assertRaisesRegex(ValueError, 'SHA-256 mismatch'):
            owner._objaverse_verify_paths(index)

    def test_objaverse_download_size_limit_and_atomic_cleanup(self):
        import ConverterAPI as owner
        path = self.root / 'model.glb'
        path.write_bytes(b'previous valid file')
        class Response(BytesIO):
            headers = {}  # chunked response without advertised length
        with patch.object(owner, 'build_opener') as opener:
            opener.return_value.open.return_value = Response(b'x'*17)
            with self.assertRaisesRegex(ValueError, 'exceeds size limit'):
                owner._objaverse_download(owner.OBJAVERSE_BASE+'fixture', path, 16, lambda p:None, lambda *args:None)
        self.assertEqual(path.read_bytes(), b'previous valid file')
        self.assertFalse(list(path.parent.glob('*.part')))

    def test_search_missing_provider_does_not_replace_good_database(self):
        source = self.prepare_search_indexes()
        database = build_search(self.builds)
        before = hashlib.sha256(database.read_bytes()).hexdigest()
        source.unlink()
        with self.assertRaises(FileNotFoundError):
            build_search(self.builds)
        self.assertEqual(before, hashlib.sha256(database.read_bytes()).hexdigest())
        self.assertTrue(_search_ready(database))
        with self.assertRaisesRegex(ValueError, 'Unknown search provider'):
            api._search_results({'cfconverter.builds_root': str(self.builds)}, 'blue', 'unknown', 10)

    def test_cc_setup_uses_existing_nine_indexes_and_single_runtime_db(self):
        self.prepare_search_indexes()
        completed = subprocess.run([str(HERE / 'CC'), 'setup', 'linux',
                                    '--builds', str(self.builds), '--prepared-only',
                                    '--allow-partial','--offline-browser'], capture_output=True, text=True)
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        self.assertTrue(_search_ready(self.builds / 'Databases/ConverterSearch/converter_search.db'))
        self.assertTrue((self.builds / 'CreativeSuite/Zipped/CinterForgeConverter-Search-2026.zip').is_file())
        manifest = self.builds / 'CreativeSuite/SDKs/cfconverter/linux/manifest.json'
        self.assertTrue(manifest.is_file())
        state = json.loads(manifest.read_text())
        self.assertIn('assimp', set(state['missing']) | set(state['engines']))

    def test_cc_setup_does_not_manufacture_absent_search_databases(self):
        completed = subprocess.run([str(HERE / 'CC'), 'setup', 'linux',
                                    '--builds', str(self.builds), '--prepared-only',
                                    '--allow-partial','--offline-browser'], capture_output=True, text=True)
        self.assertEqual(completed.returncode, 0)
        self.assertIn('Search indexes unavailable', completed.stdout)
        self.assertFalse((self.builds / 'Databases/ConverterSearch/converter_search.db').exists())

    @unittest.skipUnless(os.name == 'posix' and __import__('sys').platform.startswith('linux')
                         and shutil.which('cmake') and shutil.which('c++'), 'native Linux compiler unavailable')
    def test_cc_native_linux_compiles_and_smokes_real_converter(self):
        completed = subprocess.run([str(HERE / 'CC'), 'build', 'linux',
                                    '--builds', str(self.builds),'--allow-partial','--offline-browser'], capture_output=True, text=True)
        self.assertEqual(completed.returncode, 0, completed.stdout + completed.stderr)
        binary = self.builds / 'CreativeSuite/Built/cfconverter/linux/2026/Output/Converter'
        self.assertTrue(binary.is_file())
        receipt = json.loads((binary.parent / 'build-receipt.json').read_text())
        self.assertEqual(receipt['test_status'], 'passed')
        self.assertFalse(receipt['release_ready'], 'Until Minecraft handlers are linked, no complete release')
        self.assertIn('FFmpeg', receipt['native_build_smoke']['engines'])
        self.assertIn('ImageMagick', receipt['native_build_smoke']['engines'])
        # The normal Build must write the capability receipt without any
        # separate lifecycle operation. A partial fixture is not a release.
        caps = json.loads((binary.parent.parent / 'caps.json').read_text())
        self.assertEqual(caps['platform'], 'linux')
        self.assertTrue(caps['formats'])

    def test_assimp_export_info_reads_extensions_not_exporter_ids(self):
        from api import suite_formats as formats

        replies = {
            'listext': '*.dae;*.obj;*.fbx',
            'listexport': 'collada\nobjnomtl\nplyb\n',
            'collada': 'collada\ndae\nCOLLADA - Digital Asset Exchange Schema\n',
            'objnomtl': 'fileExtension: obj\ndescription: Wavefront OBJ',
            'plyb': 'plyb\nStanford Polygon Library (binary)\nply\n',
        }
        with patch.object(formats, '_execute', side_effect=lambda command: replies[command[-1]]):
            rows, error = formats._assimp('/installed/assimp')
        self.assertIsNone(error)
        self.assertEqual({row['name'] for row in rows if row['write']}, {'DAE', 'OBJ', 'PLY'})
        self.assertEqual({row['name'] for row in rows if row['read']}, {'DAE', 'OBJ', 'FBX'})
        with self.assertRaisesRegex(RuntimeError, 'actual stdout.*unrecognized response'):
            formats._assimp_export_info('collada', 'unrecognized response')

    def test_caps_capture_native_engines_and_combine_three_platforms(self):
        from api import suite_formats as formats
        receipts = {}
        for target in formats.PLATFORMS:
            engines = {}
            for name, key in formats.ENGINES.items():
                binary = self.root / target / key
                binary.parent.mkdir(parents=True, exist_ok=True)
                binary.write_bytes((target + key).encode())
                binary.chmod(0o755)
                engines[key] = {'path': str(binary), 'sha256': hashlib.sha256(binary.read_bytes()).hexdigest()}
            receipt = self.builds / 'CreativeSuite/SDKs/cfconverter' / target / 'manifest.json'
            receipt.parent.mkdir(parents=True, exist_ok=True)
            receipt.write_text(json.dumps({'schema': 'cinterforge.cfconverter.engines.v1',
                                          'platform': target, 'engines': engines}))
            def query(command):
                self.assertEqual(Path(command[0]).parent.name, target)
                if command[1:] == ['-hide_banner', '-formats']:
                    return ' DE wav WAVE audio\n'
                if command[1:] == ['identify', '-list', 'format']:
                    return ' PNG* PNG rw- Portable Network Graphics\n'
                if command[1:] == ['listext']:
                    return '*.obj;*.fbx'
                if command[1:] == ['listexport']:
                    return 'obj\nply\n'
                if command[1:] == ['exportinfo', 'obj']:
                    return 'file extension: obj\ndescription: Wavefront OBJ'
                if command[1:] == ['exportinfo', 'ply']:
                    return 'file extension: ply\ndescription: Stanford Polygon'
                self.fail(str(command))
            with patch.object(formats, 'host_platform', return_value=target), \
                 patch.object(formats, '_execute', side_effect=query), \
                 patch.dict(os.environ, {}, clear=True):
                path = formats.cache_reference(self.builds, target)
                self.assertEqual(path, formats.caps_path(self.builds, target))
            receipts[target] = path.read_bytes()
            data = json.loads(receipts[target])
            self.assertTrue(data['complete'])
            self.assertEqual(data['counts'], {'FFmpeg': 1, 'ImageMagick': 1, 'Assimp': 3})
            self.assertNotIn(str(self.root), receipts[target].decode())
            for previous, content in receipts.items():
                self.assertEqual(formats.caps_path(self.builds, previous).read_bytes(), content)
        with patch.object(formats, '_execute', side_effect=AssertionError('Web build must not run native engines')):
            combined = formats.combine_references(self.builds, require_all=True)
            output = build_web(HERE, self.builds)
        self.assertEqual(set(combined['platforms']), set(formats.PLATFORMS))
        self.assertEqual(json.loads((output / 'frontend/formats.json').read_text()), combined)
        with patch.object(formats, 'host_platform', return_value='mac'):
            with self.assertRaisesRegex(RuntimeError, 'matching native host'):
                formats.cache_reference(self.builds, 'win')
        formats.caps_path(self.builds, 'win').unlink()
        with self.assertRaisesRegex(RuntimeError, 'Missing win Converter caps'):
            formats.combine_references(self.builds, require_all=True)
        self.assertEqual(set(formats.combine_references(self.builds, require_all=False)['platforms']), {'mac', 'linux'})

    def test_caps_reject_incomplete_native_receipt(self):
        from api import suite_formats as formats
        with patch.object(formats, 'host_platform', return_value='linux'):
            with self.assertRaisesRegex(RuntimeError, 'Missing native Converter Setup engine receipt'):
                formats.cache_reference(self.builds, 'linux')
        self.assertFalse(formats.caps_path(self.builds, 'linux').exists())

    def test_key_frontend_and_api_zip(self):
        output = build_web(HERE, self.builds, require_all_platforms=False)
        self.assertEqual(json.loads((output / 'manifest.json').read_text())['key'], 'cfconverter')
        self.assertTrue(json.loads((output / 'manifest.json').read_text())['standalone_frontend'])
        for name in ('CIFBlockify.js', 'CIFBlockifyPreview.js',
                     'CIFBlockifyBatch.js', 'CIFBlockifyMinecraftServer.js'):
            self.assertTrue((output / 'frontend/ifplayer/blockify' / name).is_file())
        with zipfile.ZipFile(self.builds / 'CreativeSuite/Zipped/CinterForgeConverter-Web-2026.zip') as archive:
            self.assertIn('2026/ConverterAPI.py', archive.namelist())
            self.assertIn('2026/frontend/MediaEncoder/app.js', archive.namelist())
            self.assertIn('2026/frontend/DataSources/index.html', archive.namelist())
            self.assertIn('2026/ConverterLocalServer.py', archive.namelist())
            self.assertIn('2026/api/asset_gallery.py', archive.namelist())
            self.assertIn('2026/build/browser-dependencies.json', archive.namelist())
            self.assertIn('2026/frontend/ifplayer/blockify/CIFBlockify.js', archive.namelist())

    def test_local_server_serves_restored_ui_and_wires_existing_backend(self):
        import threading
        import urllib.request
        from ConverterLocalServer import serve
        self.prepare_search_indexes()
        build_search(self.builds)
        server = serve(HERE / 'web', self.builds)
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        url = f'http://127.0.0.1:{server.server_port}'
        for path, marker in (('/',b'Media Encoder'),('/MediaEncoder/',b'FFmpeg'),
                             ('/Blockify/',b'Blockify'),('/DataSources/',b'search-form')):
            with urllib.request.urlopen(url + path) as response:
                self.assertEqual(response.status,200)
                self.assertIn(marker,response.read())
        asset = self.builds / 'Assets' / 'RangeFixture.png'
        asset.parent.mkdir(parents=True, exist_ok=True)
        asset.write_bytes(b'0123456789')
        for path, payload in (('/index.html', (HERE / 'web/index.html').read_bytes()),
                              ('/assets/RangeFixture.png', asset.read_bytes())):
            for value, expected, content_range in (('bytes=0-3', payload[:4], f'bytes 0-3/{len(payload)}'),
                                                   ('bytes=-3', payload[-3:], f'bytes {len(payload)-3}-{len(payload)-1}/{len(payload)}')):
                request = urllib.request.Request(url + path, headers={'Range': value})
                with urllib.request.urlopen(request) as response:
                    self.assertEqual(response.status, 206)
                    self.assertEqual(response.headers['Content-Range'], content_range)
                    self.assertEqual(response.headers['Accept-Ranges'], 'bytes')
                    self.assertEqual(response.read(), expected)
            request = urllib.request.Request(url + path, method='HEAD', headers={'Range': 'bytes=0-3'})
            with urllib.request.urlopen(request) as response:
                self.assertEqual(response.status, 200)
                self.assertEqual(int(response.headers['Content-Length']), len(payload))
                self.assertEqual(response.read(), b'')
            request = urllib.request.Request(url + path, headers={'Range': f'bytes={len(payload)}-'})
            with self.assertRaises(urllib.error.HTTPError) as caught:
                urllib.request.urlopen(request)
            self.assertEqual(caught.exception.code, 416)
            self.assertEqual(caught.exception.headers['Content-Range'], f'bytes */{len(payload)}')
            caught.exception.close()
        with urllib.request.urlopen(url + '/creative-suite/media-encoder/api/search?q=blue&source=pd12m') as response:
            self.assertEqual(response.status,200)
            self.assertEqual(json.loads(response.read())['sources'][0]['results'][0]['id'],'pd-one')
        for disallowed in ('/creative-suite/api/install','/api/install', '/creative-suite/api/download-model'):
            with self.assertRaises(urllib.error.HTTPError) as caught:
                urllib.request.urlopen(url + disallowed)
            self.assertEqual(caught.exception.code,404)
        # DNS-rebinding prevention: wrong Host must never expose local APIs.
        req=urllib.request.Request(url+'/creative-suite/media-encoder/api/jobs',headers={'Host':'malicious.example'})
        with self.assertRaises(urllib.error.HTTPError) as caught:
            urllib.request.urlopen(req)
        self.assertEqual(caught.exception.code,403)

    def test_no_second_native_blockify_engine(self):
        cpp=(HERE/'src/Converter.cpp').read_text()
        self.assertNotIn('command=="blockify"',cpp)
        self.assertTrue((HERE/'web/ifplayer/blockify/CIFBlockify.js').is_file())
        with self.assertRaisesRegex(ValueError,'Unknown Converter package profile'):
            package_platform(HERE,self.builds,'linux',profile='blockify')

    def test_platform_package_requires_real_binary_and_pass_receipt(self):
        with self.assertRaisesRegex(RuntimeError, 'verified native Converter build'):
            package_platform(HERE, self.builds, 'linux')
        self.prepare_search_indexes()
        build_search(self.builds)
        folder = self.builds / 'CreativeSuite/Built/cfconverter/linux/2026/Output'
        folder.mkdir(parents=True)
        executable = folder / 'Converter'
        executable.write_bytes(b'\x7fELF' + bytes(252))
        executable.chmod(0o755)
        receipt = {'key': 'cfconverter', 'platform': 'linux',
                   'sha256': hashlib.sha256(executable.read_bytes()).hexdigest(), 'test_status': 'passed', 'release_ready': True}
        (folder / 'build-receipt.json').write_text(json.dumps(receipt))
        sdk = self.builds / 'CreativeSuite/SDKs/cfconverter/linux'
        (sdk / 'Engines').mkdir(parents=True)
        manifest = {'engines': {}}
        for engine in ('ffmpeg','ffprobe','magick','assimp'):
            path = sdk / 'Engines' / engine
            path.write_bytes(b'\x7fELF' + bytes(252))
            manifest['engines'][engine] = {'packaged': True, 'sha256': hashlib.sha256(path.read_bytes()).hexdigest()}
        (sdk / 'manifest.json').write_text(json.dumps(manifest))
        built = package_platform(HERE, self.builds, 'linux')
        self.assertTrue((built / 'Converter').is_file())
        with zipfile.ZipFile(self.builds / 'CreativeSuite/Zipped/CinterForgeConverter-linux-2026.zip') as archive:
            self.assertTrue(any(x.endswith('/Converter') for x in archive.namelist()))
            entry = next(x for x in archive.infolist() if x.filename.endswith('/Converter'))
            self.assertTrue((entry.external_attr >> 16) & stat.S_IXUSR)
            self.assertIn('2026/Databases/ConverterSearch/converter_search.db', archive.namelist())
            self.assertIn('2026/Engines/ffmpeg', archive.namelist())
            self.assertGreater(archive.getinfo('2026/Databases/ConverterSearch/converter_search.db').file_size, 4096)
        # A shell script with a passing receipt must NOT be packaged as a native binary.
        executable.write_text('#!/bin/sh\necho fake\n')
        receipt['sha256'] = hashlib.sha256(executable.read_bytes()).hexdigest()
        (folder / 'build-receipt.json').write_text(json.dumps(receipt))
        with self.assertRaisesRegex(RuntimeError, 'Invalid native Converter binary'):
            package_platform(HERE, self.builds, 'linux')
        receipt['sha256'] = '0' * 64
        (folder / 'build-receipt.json').write_text(json.dumps(receipt))
        with self.assertRaisesRegex(RuntimeError, 'Unverified Converter'):
            package_platform(HERE, self.builds, 'linux')

    def test_api_local_health_and_rejection_without_converter(self):
        with patch.dict(os.environ, {'CFCONVERTER_EXECUTABLE': str(self.root/'missing')}):
            status, headers, body = wsgi('/creative-suite/media-encoder/api/health', builds=self.builds)
            self.assertEqual(status, 200)
            self.assertFalse(json.loads(body)['converter'])
            status, _, body = wsgi('/creative-suite/media-encoder/api/start', 'POST', builds=self.builds)
            self.assertEqual(status, 503)
            self.assertIn('not installed', json.loads(body)['error'])
            self.assertFalse((self.builds / 'CreativeSuite/CFOS/Converter/Jobs').exists())

    def test_api_upload_persists_only_within_builds_and_rejects_bad_origin(self):
        boundary = 'test-boundary'
        payload = (f'--{boundary}\r\nContent-Disposition: form-data; name="file"; filename="../../a.wav"\r\n'
                   f'Content-Type: audio/wav\r\n\r\nHELLO\r\n'
                   f'--{boundary}\r\nContent-Disposition: form-data; name="settings"\r\n\r\n'
                   f'{{"preset":"flac"}}\r\n--{boundary}--\r\n').encode()
        status, _, body = wsgi('/creative-suite/media-encoder/api/upload', 'POST', payload,
                               'multipart/form-data; boundary='+boundary, self.builds)
        self.assertEqual(status, 200, body)
        result = json.loads(body)['job']
        self.assertEqual(result['filename'], 'a.wav')
        jobfile = self.builds / 'CreativeSuite/CFOS/Converter/Jobs' / result['id'] / 'input/source.wav'
        self.assertEqual(jobfile.read_bytes(), b'HELLO')

    def test_no_host_builds_or_remote_public_registry_api(self):
        status, _, body = wsgi('/creative-suite/media-encoder/api/health')
        self.assertEqual(status, 503)
        self.assertIn('requires guest-local', json.loads(body)['error'])
        status, _, body = wsgi('/api/initialize', builds=self.builds)
        self.assertEqual(status, 404)


if __name__ == '__main__':
    unittest.main()
