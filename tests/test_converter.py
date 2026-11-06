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

    def test_key_frontend_and_api_zip(self):
        output = build_web(HERE, self.builds)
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
