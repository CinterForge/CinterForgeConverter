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
import os
from pathlib import Path
from urllib.parse import urlsplit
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
        return host in (f'127.0.0.1:{self.server.server_port}', f'localhost:{self.server.server_port}')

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

    def do_GET(self):
        if not self._host_ok():
            self.send_error(403, 'Loopback Host required')
            return
        path = urlsplit(self.path).path
        if path.startswith('/creative-suite/media-encoder/api'):
            return self._api('GET')
        if path == '/':self.path='/index.html'
        # Do not serve installer, parent folders, or symlinked content.
        resolved=(self.server.frontend/urlsplit(self.path).path.lstrip('/')).resolve()
        if not resolved.is_relative_to(self.server.frontend) or resolved.is_symlink():
            self.send_error(403, 'Invalid frontend path');return
        return super().do_GET()

    def do_HEAD(self):
        if urlsplit(self.path).path.startswith('/creative-suite/media-encoder/api'):
            return self._api('HEAD')
        if not self._host_ok():
            self.send_error(403, 'Loopback Host required');return
        return super().do_HEAD()

    def do_POST(self):
        if not urlsplit(self.path).path.startswith('/creative-suite/media-encoder/api'):
            self.send_error(404, 'Unknown Converter action');return
        return self._api('POST')


class Server(ThreadingHTTPServer):
    daemon_threads = True
    allow_reuse_address = True


def serve(frontend:Path,builds:Path,port:int=0,cli:Path|None=None)->Server:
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
    return server


def main()->int:
    parser=argparse.ArgumentParser(description='Converter local-only HTML + CLI server')
    parser.add_argument('--frontend',required=True,type=Path)
    parser.add_argument('--builds',required=True,type=Path)
    parser.add_argument('--cli',type=Path)
    parser.add_argument('--port',type=int,default=0)
    args=parser.parse_args()
    with serve(args.frontend,args.builds,args.port,args.cli) as server:
        print(json.dumps({'converter_url':f'http://127.0.0.1:{server.server_port}/',
                          'port':server.server_port,'frontend':str(server.frontend)}),flush=True)
        try:server.serve_forever()
        except KeyboardInterrupt:pass
    return 0

if __name__=='__main__':raise SystemExit(main())
