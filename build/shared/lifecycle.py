#!/usr/bin/env python3
"""Single shared Setup -> Build -> Stage -> Test lifecycle for cfconverter.

Platform-specific entry scripts live in build/<platform>/{stage}.sh or .ps1.
All intermediates, SDKs, packages and receipts live under sibling Builds.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import wave
import math
import struct

_REPO = Path(__file__).resolve().parents[2]
if str(_REPO) not in sys.path:
    sys.path.insert(0, str(_REPO))
from build.shared.providers import ensure
from build.shared.package import build_web, build_search, _search_ready, SEARCH_OUTPUT

OUTPUT = {'linux': 'Converter', 'mac': 'Converter', 'win': 'Converter.exe'}


def _run(args: list[str]) -> None:
    print('[CC] ' + ' '.join(str(x) for x in args), flush=True)
    subprocess.run([str(x) for x in args], check=True)


def _host(platform: str) -> bool:
    return ((platform == 'win' and os.name == 'nt') or
            (platform == 'mac' and sys.platform == 'darwin') or
            (platform == 'linux' and sys.platform.startswith('linux')))


def _digest(path: Path) -> str:
    d = hashlib.sha256()
    with path.open('rb') as f:
        for block in iter(lambda: f.read(1024 * 1024), b''):
            d.update(block)
    return d.hexdigest()


def _exec(binary: Path, *args: str) -> list[dict]:
    cp = subprocess.run([str(binary), *args], capture_output=True, text=True, timeout=120)
    if cp.returncode:
        raise RuntimeError(f'Converter exit={cp.returncode}: {cp.stderr.strip()} {cp.stdout[-1000:]}')
    return [json.loads(line) for line in cp.stdout.splitlines() if line.strip()]


def _smoke(binary: Path, *, require_engines: bool = False, builds: Path | None = None) -> dict:
    if not _host('win' if binary.suffix.lower() == '.exe' else
                 ('mac' if sys.platform == 'darwin' else 'linux')):
        raise RuntimeError('Converter native smoke requires matching host architecture/platform')
    engines = _exec(binary, 'engines', '--json')[-1]['engines']
    formats = _exec(binary, 'formats', '--json')[-1]
    if not isinstance(formats.get('formats'), list) or not isinstance(engines, dict):
        raise RuntimeError('Converter did not return a valid formats/engines protocol')
    if require_engines and not all(engines.get(name) for name in ('FFmpeg', 'ImageMagick', 'Assimp')):
        raise RuntimeError('Converter missing required native conversion engines')
    if builds is None:
        raise ValueError('Converter smoke requires a Builds root')
    smoke_root = builds / 'Intermediates/cfconverter/smoke'
    smoke_root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(prefix='cfconverter-smoke-', dir=smoke_root) as work:
        root = Path(work)
        # Portable image conversion without external image-generation libraries.
        source = root / 'input.ppm'
        source.write_bytes(b'P6\n2 1\n255\n\xff\x00\x00\x00\xff\x00')
        if engines.get('ImageMagick'):
            result = _exec(binary, 'convert', str(source), str(root / 'image.png'))
            if not (root / 'image.png').is_file() or not any(e.get('event') == 'done' for e in result):
                raise RuntimeError('Real ImageMagick conversion failed')
        with wave.open(str(root / 'audio.wav'), 'wb') as sound:
            sound.setnchannels(1);sound.setsampwidth(2);sound.setframerate(8000)
            sound.writeframes(b''.join(struct.pack('<h', round(8000 * math.sin(i * 2 * math.pi * 440 / 8000)))
                                       for i in range(800)))
        if engines.get('Assimp'):
            # Real 3D conversion, not merely finding an `assimp` executable.
            obj = root / 'triangle.obj'
            obj.write_text('o Triangle\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n')
            ply = root / 'triangle.ply'
            result = _exec(binary, 'convert', str(obj), str(ply))
            if not ply.is_file() or ply.stat().st_size < 32 or not any(e.get('event') == 'done' for e in result):
                raise RuntimeError('Real Assimp OBJ-to-PLY conversion failed')
        if engines.get('FFmpeg'):
            result = _exec(binary, 'convert', str(root / 'audio.wav'), str(root / 'audio.flac'))
            if not (root / 'audio.flac').is_file() or not any(e.get('event') == 'artifact' for e in result):
                raise RuntimeError('Real FFmpeg conversion failed')
    return {'engines': engines, 'formats': len(formats['formats']),
            'coverage': [name for name in ('FFmpeg', 'Assimp', 'ImageMagick') if engines.get(name)]}



def install(repo: Path, builds: Path, platform: str, **kwargs) -> dict:
    # Build recipes are source, not a cached installed Python module. A stale
    # timestamp-matched .pyc must not silently select an older SDK installer.
    source = repo / 'build/shared/engines.py'
    code = source.read_bytes()
    print(f'[CC setup] Engine installer: {source} sha256={hashlib.sha256(code).hexdigest()}', flush=True)
    namespace = {'__name__': 'build.shared.engines', '__file__': str(source),
                 '__package__': 'build.shared'}
    exec(compile(code, str(source), 'exec'), namespace)
    return namespace['install'](repo, builds, platform, **kwargs)


def setup(repo: Path, builds: Path, platform: str, args) -> None:
    from build.shared.browser import ensure_browser
    # Browser assets are pinned shared dependencies, never copied from an unrelated repo.
    if not args.offline_browser:
        try:
            ensure_browser(repo, builds, offline=False)
        except Exception:
            if not args.allow_partial: raise
            print('[CC setup] Browser dependency unavailable; partial developer build only', flush=True)
    if platform == 'web':
        return
    # Fail before indexing or hashing a multi-gigabyte database when a native
    # engine is missing. A failed dependency check never invalidates the DB.
    state = install(repo, builds, platform, manifest=args.dependencies, strict=not args.allow_partial)
    print(f'[CC setup] Engine preflight: {state["engines"].keys()} missing={state["missing"]}', flush=True)
    # Converter Setup owns provider index construction and its compact runtime DB.
    # An ordinary Setup reuses prepared catalogs; acquisition requires opt-in.
    try:
        # Regular Setup only checks the already prepared provider catalogs.
        # Do not pass an acquisition-only keyword to older deployments of the
        # provider validator: it is optional and was introduced separately.
        # Actual provider acquisition must remain an explicit user request.
        if args.acquire_providers:
            ensure(repo, builds, acquire=True)
        else:
            ensure(repo, builds, prepared_only=args.prepared_only)
        build_search(builds, target_mib=args.target_mib)
    except (FileNotFoundError, RuntimeError) as error:
        if not args.allow_partial:
            raise
        print(f'[CC setup] Search indexes unavailable: {error}; partial developer build', flush=True)


def build(repo: Path, builds: Path, platform: str, args) -> None:
    from build.shared.browser import ensure_browser
    browser = builds / 'Dependencies/Babylon/9.26.1'
    vendor = browser if all((browser / f).is_file() for f in ('babylon.js','babylonjs.loaders.min.js')) else None
    if vendor is None and not args.allow_partial:
        raise RuntimeError('Pinned Babylon browser dependencies not installed; run ./CC setup web')
    if platform == 'web':
        build_web(repo, builds, browser=vendor, archive=not args.local_dev)
        return
    if not _host(platform) and not args.toolchain:
        raise RuntimeError(f'Cannot compile {platform} from this host without a configured cross-toolchain')
    folder = builds / 'CreativeSuite/Built/cfconverter' / platform / '2026/Output'
    intermediate = builds / 'Intermediates/cfconverter' / platform / '2026/cmake'
    folder.mkdir(parents=True, exist_ok=True)
    cmake = ['cmake', '-S', str(repo), '-B', str(intermediate), '-DCMAKE_BUILD_TYPE=Release']
    if platform == 'mac':
        cmake += ['-DCMAKE_OSX_ARCHITECTURES=arm64;x86_64']
    if args.toolchain:
        cmake += [f'-DCMAKE_TOOLCHAIN_FILE={args.toolchain}']
    _run(cmake)
    _run(['cmake', '--build', str(intermediate), '--config', 'Release', '--parallel', str(max(1,os.cpu_count() or 2))])
    candidates = [intermediate / OUTPUT[platform], intermediate / 'Release' / OUTPUT[platform]]
    binary = next((p for p in candidates if p.is_file()), None)
    if not binary:
        raise RuntimeError(f'CMake produced no native Converter: {candidates}')
    executable = folder / OUTPUT[platform]
    shutil.copy2(binary, executable)
    if platform != 'win':executable.chmod(executable.stat().st_mode | 0o111)
    if platform == 'mac' and _host('mac'):
        archs=subprocess.run(['xcrun','lipo','-archs',str(executable)],
                             capture_output=True,text=True,check=True).stdout.split()
        if not {'arm64','x86_64'}.issubset(set(archs)):
            raise RuntimeError(f'Converter macOS native binary must be universal arm64/x86_64; found {archs}')
        # WebKit host is a native macOS executable. It starts the local Converter
        # HTTP service and serves the recovered media and Blockify interfaces.
        swift = repo / 'web/desktop/ConverterDesktop.swift'
        host = folder / 'ConverterDesktop'
        toolchain = shutil.which('swiftc')
        if not toolchain:
            raise RuntimeError('Apple Swift compiler unavailable; install macOS Xcode toolchain')
        intermediates = builds / 'Intermediates/cfconverter/mac/2026/swift'
        intermediates.mkdir(parents=True, exist_ok=True)
        thin = []
        for arch in ('arm64', 'x86_64'):
            binary_arch = intermediates / ('ConverterDesktop-' + arch)
            _run([toolchain, '-target', arch+'-apple-macosx11.0', '-framework','Cocoa',
                  '-framework','WebKit',str(swift),'-o',str(binary_arch)])
            thin.append(binary_arch)
        _run(['xcrun','lipo','-create',*map(str,thin),'-output',str(host)])
        host.chmod(host.stat().st_mode | 0o111)

    if not _host(platform):
        raise RuntimeError(f'Cross-platform binary produced but native {platform} smoke must run on a matching host')
    smoke = _smoke(executable, require_engines=False, builds=builds)
    from api.suite_formats import cache_reference
    cache_reference(builds, platform, allow_partial=args.allow_partial)
    # Each native build can finish independently; only the public web build
    # requires the complete three-platform inventory.
    build_web(repo, builds, browser=vendor, archive=not args.local_dev)
    complete = all(smoke['engines'].get(engine) for engine in ('FFmpeg','Assimp','ImageMagick'))
    receipt = {'key':'cfconverter','platform':platform,'version':'2026','sha256':_digest(executable),
               'release_ready': complete,
               'test_status':'passed','native_build_smoke':smoke}
    (folder / 'build-receipt.json').write_text(json.dumps(receipt,indent=2,sort_keys=True)+'\n')
    print(f'[CC build] Native Converter built and basic smoke passed: {executable}', flush=True)
    if any(not smoke['engines'].get(engine) for engine in ('FFmpeg','Assimp','ImageMagick')):
        print('[CC build] WARNING: media engine requirements incomplete; native release cannot stage.',flush=True)



def stage(repo: Path, builds: Path, platform: str, args) -> None:
    if platform == 'web':
        product = builds / 'CreativeSuite/Built/cfconverter/web/2026'
        if not (product / 'manifest.json').is_file():
            raise RuntimeError('Build the Converter WebApp first')
        print(f'[CC stage] WebApp content ready for integrated Hugo build: {product}', flush=True)
        return
    from build.shared.full_release import stage as stage_native
    staged, _ = stage_native(repo, builds, platform, allow_partial=args.allow_partial)
    print(f'[CC stage] Staged Converter and browser UI: {staged}', flush=True)


def test(repo: Path, builds: Path, platform: str, args) -> None:
    if platform == 'web':
        built = builds / 'CreativeSuite/Built/cfconverter/web/2026'
        manifest = json.loads((built/'manifest.json').read_text())
        if manifest.get('key') != 'cfconverter':
            raise RuntimeError('Invalid Converter WebApp manifest')
        for expected in ('frontend/ifplayer/blockify/CIFBlockify.js',
                         'frontend/ifplayer/blockify/CIFBlockifyBatch.js',
                         'frontend/formats.json', 'ConverterAPI.py'):
            if not (built/expected).is_file():
                raise RuntimeError(f'Incomplete Converter WebApp: {expected}')
        return
    staged = builds / 'CreativeSuite/Staged/cfconverter' / platform / '2026'
    binary = (staged/'CinterForgeConverter.app/Contents/MacOS/ConverterCLI' if platform=='mac' else staged/OUTPUT[platform])
    if not binary.is_file():
        raise RuntimeError(f'Converter not staged: {binary}')
    receipt = json.loads((staged / 'build-receipt.json').read_text())
    if receipt['sha256'] != _digest(binary):
        raise RuntimeError('Staged native Converter differs from successful Build')
    search = (staged / 'CinterForgeConverter.app/Contents/Resources' / SEARCH_OUTPUT
              if platform == 'mac' else staged / SEARCH_OUTPUT)
    if not args.allow_partial:
        if not _search_ready(search):
            raise RuntimeError(f'Staged application search database failed validation: {search}')
        # Check the *packaged* catalog, not the source database under Builds.
        import sqlite3
        from build.shared.package import SEARCH_SOURCES
        with sqlite3.connect(search.as_uri() + '?mode=ro', uri=True) as catalog:
            packaged = {row[0] for row in catalog.execute('SELECT name FROM providers')}
        if packaged != set(SEARCH_SOURCES):
            raise RuntimeError('Staged application search catalog is missing providers')
    if platform == 'mac' and not args.allow_partial:
        resources = staged / 'CinterForgeConverter.app/Contents/Resources'
        runtime = resources / 'Runtime/bin/python3'
        if not runtime.is_file() or not os.access(runtime, os.X_OK):
            raise RuntimeError('Staged macOS app is missing its executable Python runtime')
        for engine in ('ffmpeg', 'ffprobe', 'magick', 'assimp'):
            if not (staged / 'CinterForgeConverter.app/Contents/MacOS/Engines' / engine).is_file():
                raise RuntimeError(f'Staged macOS app is missing bundled {engine}')
    if not _host(platform):
        raise RuntimeError(f'Cannot smoke-test {platform} binary on this host')
    smoke = _smoke(binary, builds=builds)
    receipt = {'key':'cfconverter','platform':platform,'stage':'test','result':'passed',
               'profile':'full','binary_sha256':_digest(binary),
               'search_sha256':_digest(search) if search.is_file() else None,'smoke':smoke}
    result = builds / 'CreativeSuite/Inspection/cfconverter' / platform / '2026' / 'test.json'
    result.parent.mkdir(parents=True, exist_ok=True)
    result.write_text(json.dumps(receipt,indent=2,sort_keys=True)+'\n')
    print(f'[CC test] Real native Converter package smoke passed: {result}', flush=True)


def main(argv=None) -> int:
    cli = argparse.ArgumentParser(description=__doc__)
    cli.add_argument('action', choices=('setup','build','stage','test','all'))
    cli.add_argument('platform', choices=('linux','mac','win','web'))
    cli.add_argument('--builds',type=Path)
    cli.add_argument('--offline-browser',action='store_true',help='Do not fetch Babylon browser dependencies')
    cli.add_argument('--repo-root',type=Path,default=_REPO)
    cli.add_argument('--dependencies',type=Path,help='Pinned HTTPS engine dependency manifest')
    cli.add_argument('--target-mib',type=int,default=2048,
                     help='Upper bound for the separate search ZIP; default 2048 MiB (complete Beta 1 catalog)')
    cli.add_argument('--prepared-only',action='store_true',help='Use existing source indexes only; never acquire')
    cli.add_argument('--acquire-providers',action='store_true',help='Explicitly allow Converter Setup to build missing provider indexes (may download large data)')
    cli.add_argument('--local-dev', action='store_true', help='Build local outputs without Web distribution ZIP')
    cli.add_argument('--allow-partial',action='store_true',help='Developer-only: allow unavailable optional engines')
    cli.add_argument('--toolchain',type=Path,help='CMake cross-toolchain path within Builds')
    args=cli.parse_args(argv)
    if args.prepared_only and args.acquire_providers:
        cli.error("--prepared-only and --acquire-providers are mutually exclusive")
    repo = args.repo_root.resolve()
    if not (repo / 'CC').is_file():
        cli.error(f'Not a CinterForgeConverter repository: {repo}')
    builds=(args.builds or repo.parent/'Builds').resolve()
    builds.mkdir(parents=True,exist_ok=True)
    try:
        if args.action == 'all':
            for phase in ('setup','build','stage','test'):
                globals()[phase](repo,builds,args.platform,args)
        else:
            globals()[args.action](repo,builds,args.platform,args)
    except Exception as error:
        print(f'[CC {args.action}] FAIL: {error}',file=sys.stderr,flush=True)
        return 1
    return 0


if __name__=='__main__':
    raise SystemExit(main())
