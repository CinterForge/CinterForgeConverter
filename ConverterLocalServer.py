#!/usr/bin/env python3
"""Converter-owned loopback HTTP frontend and WSGI-to-CLI bridge.

No Creative Suite installer routes, model acquisition or dataset producers.
Only a local web container may call this server; it never binds publicly.
All job output stays in the designated shared Builds tree.
"""
from __future__ import annotations

import argparse
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import mimetypes
import os
import re
import secrets
import sys
import threading
from pathlib import Path, PurePosixPath
from urllib.parse import urlsplit, unquote
from wsgiref.util import setup_testing_defaults

from ConverterAPI import MAX_UPLOAD, application


class Handler(SimpleHTTPRequestHandler):
    server_version = 'CinterForgeConverterLocal/1'

    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(args[2].frontend), **kwargs)

    def end_headers(self):
        self.send_header('X-Content-Type-Options', 'nosniff')
        self.send_header('X-Frame-Options', 'DENY')
        self.send_header('Referrer-Policy', 'no-referrer')
        self.send_header('Cache-Control', 'no-store')
        super().end_headers()

    def _host_ok(self) -> bool:
        host = self.headers.get('Host', '').lower()
        if host not in (f'127.0.0.1:{self.server.server_port}', f'localhost:{self.server.server_port}'):
            return False
        grant = getattr(self.server, 'owner_grant', '')
        return not grant or secrets.compare_digest(self.headers.get('X-Cinter-Converter-Owner', ''), grant)

    def _api(self, method: str):
        if not self._host_ok():
            self.send_error(403, 'Loopback Host required')
            return
        path = urlsplit(self.path)
        try:
            length = int(self.headers.get('Content-Length','0'))
        except ValueError:
            self.send_error(400, 'Invalid content length')
            return
        if length < 0 or length > MAX_UPLOAD + 4096:
            self.send_error(413, 'Request too large')
            return
        status_headers=[]
        def respond(status, headers):
            status_headers.append((int(status.split()[0]), headers))
        environ={}
        setup_testing_defaults(environ)
        environ.update({
            'PATH_INFO':path.path,
            'QUERY_STRING':path.query,
            'REQUEST_METHOD':method,
            'CONTENT_TYPE':self.headers.get('Content-Type',''),
            'CONTENT_LENGTH':str(length),
            'HTTP_HOST':self.headers.get('Host',''),
            'HTTP_ORIGIN':self.headers.get('Origin',''),
            'wsgi.input':self.rfile,
            'cfconverter.builds_root':str(self.server.builds),
            'cfconverter.asset_root':str(self.server.asset_root),
        })
        try:
            payload=b''.join(application(environ,respond))
            if not status_headers:
                raise RuntimeError('No API response')
            status, headers=status_headers[0]
            self.send_response(status)
            for key,value in headers:
                if key.lower() in ('connection','transfer-encoding'):continue
                self.send_header(key,value)
            self.end_headers()
            if method != 'HEAD':self.wfile.write(payload)
        except (ValueError, RuntimeError, OSError) as error:
            self.send_error(503,str(error)[:200])

    def _file_response(self, target, mime, method):
        with target.open('rb') as stream:
            size = os.fstat(stream.fileno()).st_size
            start, end, status = 0, size - 1, 200
            value = self.headers.get('Range') if method == 'GET' and not self.headers.get('If-Range') else None
            if value is not None:
                match = re.fullmatch(r'bytes=([0-9]*)-([0-9]*)', value)
                start = size
                if match and any(match.groups()):
                    first, last = match.groups()
                    try:
                        start = int(first) if first else max(0, size - int(last))
                        end = min(size - 1, int(last)) if first and last else size - 1
                    except ValueError:
                        start = size
                status = 416 if start >= size or end < start else 206
            count = 0 if status == 416 else end - start + 1
            self.send_response(status)
            self.send_header('Content-Type', mime)
            self.send_header('Accept-Ranges', 'bytes')
            self.send_header('Content-Length', str(count))
            if status == 206:
                self.send_header('Content-Range', f'bytes {start}-{end}/{size}')
            elif status == 416:
                self.send_header('Content-Range', f'bytes */{size}')
            self.end_headers()
            if method == 'GET' and count:
                stream.seek(start)
                while count:
                    data = stream.read(min(1024 * 1024, count))
                    if not data:
                        raise OSError('Asset truncated during range response')
                    self.wfile.write(data)
                    count -= len(data)

    def _frontend_file(self, method):
        root = self.server.frontend.resolve()
        raw = Path(self.translate_path(self.path))
        if raw.is_dir():
            if not urlsplit(self.path).path.endswith('/'):
                # Preserve the existing directory redirect, but never list files.
                return super().do_HEAD() if method == 'HEAD' else super().do_GET()
            raw = raw / 'index.html'
        try:
            target = raw.resolve(strict=True)
            if not target.is_relative_to(root) or not target.is_file() or any(
                    p.is_symlink() for p in [raw, *raw.parents] if p != root):
                raise ValueError('Invalid frontend path')
        except (OSError, ValueError):
            self.send_error(404, 'Frontend file not found')
            return
        self._file_response(target, self.guess_type(str(target)), method)

    def _asset_file(self, method: str):
        """Serve shared authored previews only on the Converter loopback host.

        Models, GLTF buffers, thumbnails and pinned Babylon scripts must share
        an HTTP origin; a file:// HTML gallery cannot load these reliably.
        """
        raw = urlsplit(self.path).path
        relative = unquote(raw[len('/assets/'):])
        if ('\\' in relative or '\x00' in relative or not relative
                or relative.startswith('/') or any(part in ('..', '.') for part in PurePosixPath(relative).parts)):
            self.send_error(403, 'Invalid asset path'); return
        root = self.server.asset_root
        path = root / relative
        try:
            target = path.resolve(strict=True)
            if not target.is_relative_to(root) or not target.is_file() or any(
                    part.is_symlink() for part in [path, *path.parents] if part != root):
                raise ValueError('Asset is not a regular file inside the shared library')
            size = target.stat().st_size
        except (FileNotFoundError, ValueError, OSError):
            self.send_error(404, 'Asset not found'); return
        mime = mimetypes.guess_type(target.name)[0] or 'application/octet-stream'
        if target.suffix.lower() == '.gltf': mime = 'model/gltf+json'
        if target.suffix.lower() == '.glb': mime = 'model/gltf-binary'
        self._file_response(target, mime, method)

    def _gallery(self, method: str):
        """Refresh the gallery from current manifests when opened from Converter."""
        if method == 'GET':
            try:
                from api.asset_gallery import generate
                generate(self.server.builds, asset_root=self.server.asset_root)
            except (OSError, ValueError, RuntimeError, KeyError, TypeError, ImportError, SyntaxError) as error:
                print(f'[Converter] Gallery generation failed: {error}', file=sys.stderr, flush=True)
                self.send_error(503, 'Gallery generation failed: ' + str(error)[:160]); return
        self.send_response(303)
        self.send_header('Location', '/assets/AssetGallery.html')
        self.send_header('Content-Length', '0')
        self.end_headers()

    def do_GET(self):
        if not self._host_ok():
            self.send_error(403, 'Loopback Host required')
            return
        path = urlsplit(self.path).path
        if path.startswith('/creative-suite/media-encoder/api'):
            return self._api('GET')
        if path == '/asset-gallery':return self._gallery('GET')
        if path.startswith('/assets/'):return self._asset_file('GET')
        if path == '/':self.path='/index.html'
        # Do not serve installer, parent folders, or symlinked content.
        resolved=(self.server.frontend/urlsplit(self.path).path.lstrip('/')).resolve()
        if not resolved.is_relative_to(self.server.frontend) or resolved.is_symlink():
            self.send_error(403, 'Invalid frontend path');return
        return self._frontend_file('GET')

    def do_HEAD(self):
        path = urlsplit(self.path).path
        if not self._host_ok():
            self.send_error(403, 'Loopback Host required'); return
        if path == '/asset-gallery':return self._gallery('HEAD')
        if path.startswith('/assets/'):return self._asset_file('HEAD')
        if path.startswith('/creative-suite/media-encoder/api'):
            return self._api('HEAD')
        if not self._host_ok():
            self.send_error(403, 'Loopback Host required');return
        if path == '/': self.path = '/index.html'
        return self._frontend_file('HEAD')

    def do_POST(self):
        if not urlsplit(self.path).path.startswith('/creative-suite/media-encoder/api'):
            self.send_error(404, 'Unknown Converter action');return
        return self._api('POST')


class Server(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def serve(frontend:Path,builds:Path,port:int=0,cli:Path|None=None, *, asset_root:Path|None=None)->Server:
    frontend=frontend.resolve(strict=True)
    builds=builds.resolve()
    if not frontend.is_dir() or not (frontend/'index.html').is_file():
        raise FileNotFoundError(f'Converter frontend not staged: {frontend}')
    if cli:
        cli=cli.resolve(strict=True)
        if not cli.is_file() or not os.access(cli,os.X_OK):
            raise RuntimeError(f'Converter CLI not executable: {cli}')
        os.environ['CFCONVERTER_EXECUTABLE']=str(cli)
    server=Server(('127.0.0.1',port),Handler)
    server.frontend=frontend
    server.builds=builds
    server.asset_root = (asset_root if asset_root is not None else builds / 'Assets').resolve()
    return server


def main()->int:
    parser=argparse.ArgumentParser(description='Converter local-only HTML + CLI server')
    parser.add_argument('--frontend',required=True,type=Path)
    parser.add_argument('--builds',required=True,type=Path)
    parser.add_argument('--cli',type=Path)
    parser.add_argument('--assets-root',type=Path,help='Existing user Assets library; does not change the build output root')
    parser.add_argument('--port',type=int,default=0)
    parser.add_argument('--owner-stdin', action='store_true', help='Private application-owned session')
    args=parser.parse_args()
    grant = sys.stdin.readline().strip() if args.owner_stdin else ''
    if args.owner_stdin and len(grant) < 32:
        raise RuntimeError('Missing Converter owner grant')
    with serve(args.frontend,args.builds,args.port,args.cli,asset_root=args.assets_root) as server:
        server.owner_grant = grant
        if args.owner_stdin:
            def watch_owner():
                sys.stdin.read()
                server.shutdown()
            threading.Thread(target=watch_owner, daemon=True, name='converter-owner-pipe').start()
        print(json.dumps({'converter_url':f'http://127.0.0.1:{server.server_port}/',
                          'port':server.server_port,'frontend':str(server.frontend)}),flush=True)
        try:server.serve_forever()
        except KeyboardInterrupt:pass
    return 0

if __name__=='__main__':raise SystemExit(main())
