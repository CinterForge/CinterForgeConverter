"""Regression checks for shared Assets, Converter-owned gallery and loopback preview."""
from __future__ import annotations

from io import BytesIO
import json
from pathlib import Path
import tempfile
import threading
import unittest
import urllib.error
import urllib.request

from api.asset_gallery import generate
from ConverterAPI import application
from ConverterLocalServer import serve

REPO = Path(__file__).resolve().parents[1]


class AssetGalleryTests(unittest.TestCase):
    def setUp(self):
        parent = REPO.parent / 'Builds/Intermediates/cfconverter/tests'
        parent.mkdir(parents=True, exist_ok=True)
        temp = tempfile.TemporaryDirectory(prefix='asset-gallery-', dir=parent)
        self.addCleanup(temp.cleanup)
        self.builds = Path(temp.name) / 'Builds'
        self.assets = self.builds / 'Assets'
        folder = self.assets / 'Objects/CINTERASST-example'
        folder.mkdir(parents=True)
        (folder / 'solid.glb').write_bytes(b'dummy glb')
        (folder / 'block.glb').write_bytes(b'dummy block glb')
        (folder / 'thumb.png').write_bytes(b'PNG placeholder')
        (folder / 'manifest.json').write_text(json.dumps({
            'name': 'Kevin <Dragon> & Spaces',
            'uci': 'CINTERASST-example',
            'representations': {
                'solid': {'model': 'solid.glb', 'thumbnail': 'thumb.png'},
                'block_16': {'model': 'block.glb', 'thumbnail': 'thumb.png'},
            },
        }), encoding='utf-8')

    def test_gallery_renders_manifests_without_rewriting_input(self):
        manifest = self.assets / 'Objects/CINTERASST-example/manifest.json'
        before = manifest.read_bytes()
        result = generate(self.builds)
        self.assertEqual(result['assets'], 1)
        html = (self.assets/'AssetGallery.html').read_text(encoding='utf-8')
        self.assertIn('Kevin &lt;Dragon&gt; &amp; Spaces', html)
        self.assertIn('Objects/CINTERASST-example/block.glb', html)
        self.assertIn('Objects/CINTERASST-example/thumb.png', html)
        self.assertIn('babylon.js', html)
        self.assertEqual(manifest.read_bytes(), before)
        self.assertNotIn('InteractiveFiction/Assets', html)

    def test_gallery_rejects_manifest_resource_escape(self):
        manifest = self.assets / 'Objects/CINTERASST-example/manifest.json'
        data = json.loads(manifest.read_text(encoding='utf-8'))
        data['representations']['solid']['model'] = '../../secret.glb'
        manifest.write_text(json.dumps(data), encoding='utf-8')
        with self.assertRaisesRegex(ValueError, 'Unsafe relative'):
            generate(self.builds)

    def test_converter_serves_gallery_and_refresh_endpoint(self):
        server = serve(REPO / 'web', self.builds)
        worker = threading.Thread(target=server.serve_forever, daemon=True)
        worker.start()
        self.addCleanup(server.server_close)
        self.addCleanup(server.shutdown)
        url = f'http://127.0.0.1:{server.server_port}'
        with urllib.request.urlopen(url+'/asset-gallery') as response:
            self.assertEqual(response.status, 200)
            self.assertIn(b'CINTERASST-example', response.read())
        with urllib.request.urlopen(url+'/assets/Objects/CINTERASST-example/thumb.png') as response:
            self.assertEqual(response.read(), b'PNG placeholder')
        for path in ('/assets/%2e%2e/CinterForgeServer/private.txt','/assets/../../etc/passwd'):
            with self.assertRaises(urllib.error.HTTPError) as captured:
                urllib.request.urlopen(url+path)
            self.assertIn(captured.exception.code,(403,404))
        headers = {}
        def start(status, response_headers):
            headers['code'] = int(status.split()[0])
        environ = {'PATH_INFO': '/creative-suite/media-encoder/api/gallery/refresh',
                   'REQUEST_METHOD': 'POST', 'HTTP_HOST':'127.0.0.1:20380',
                   'CONTENT_LENGTH':'0', 'wsgi.input':BytesIO(),
                   'cfconverter.builds_root':str(self.builds)}
        response = b''.join(application(environ, start))
        self.assertEqual(headers['code'],200)
        self.assertEqual(json.loads(response)['assets'],1)


if __name__ == '__main__':
    unittest.main()
