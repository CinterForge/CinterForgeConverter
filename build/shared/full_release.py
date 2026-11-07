"""Assemble verified Converter CLI and authored Babylon.js UI into one macOS app release.

No source writes, no implicit dependencies on Server/WebApp/Steam. This is not a
CraftMaster native integration until the actual Minecraft format handlers link.
"""
from __future__ import annotations
import hashlib,json,os,shutil,stat,tempfile,time,zipfile
from pathlib import Path
from .browser import digest
from .package import SEARCH_OUTPUT, SEARCH_SOURCES, _search_ready

ENGINE_NAMES=('ffmpeg','ffprobe','magick','assimp')

def _copy_large_resource(source: Path, destination: Path, *, label: str) -> None:
    """Stage large immutable resources without a silent multi-gigabyte copy."""
    size = source.stat().st_size
    done = 0
    last_report = time.monotonic()
    print(f'[CC stage] {label}: {size / 1048576:.1f} MiB', flush=True)
    with source.open('rb') as reader, destination.open('wb') as writer:
        while chunk := reader.read(8 * 1024 * 1024):
            writer.write(chunk)
            done += len(chunk)
            now = time.monotonic()
            if now - last_report >= 3 or done == size:
                percent = done / size if size else 1
                print(f'[CC stage] {label}: {done / 1048576:.1f} / '
                      f'{size / 1048576:.1f} MiB ({percent:.0%})', flush=True)
                last_report = now
    shutil.copystat(source, destination)


def zip_tree(folder: Path, target: Path) -> None:
    """Compress the complete release with byte progress and atomic promotion."""
    target.parent.mkdir(parents=True, exist_ok=True)
    pending = target.with_suffix('.zip.partial')
    files = [file for file in sorted(folder.rglob('*')) if file.is_file()]
    if any(file.is_symlink() for file in folder.rglob('*')):
        raise RuntimeError('Cannot package symlinks in Converter release')
    size = sum(file.stat().st_size for file in files)
    done = 0
    last_report = time.monotonic()
    print(f'[CC stage] Compressing release: {size / 1048576:.1f} MiB input', flush=True)
    try:
        with zipfile.ZipFile(pending, 'w', compression=zipfile.ZIP_DEFLATED,
                             compresslevel=6, allowZip64=True) as archive:
            for file in files:
                name = file.relative_to(folder.parent).as_posix()
                info = zipfile.ZipInfo(name, date_time=(2026, 1, 1, 0, 0, 0))
                info.compress_type = zipfile.ZIP_DEFLATED
                info.external_attr = (stat.S_IFREG | (0o755 if file.stat().st_mode & stat.S_IXUSR
                                                     else 0o644)) << 16
                with file.open('rb') as reader, archive.open(info, 'w', force_zip64=True) as writer:
                    while chunk := reader.read(8 * 1024 * 1024):
                        writer.write(chunk)
                        done += len(chunk)
                        now = time.monotonic()
                        if now - last_report >= 3 or done == size:
                            percent = done / size if size else 1
                            print(f'[CC stage] Release ZIP: {done / 1048576:.1f} / '
                                  f'{size / 1048576:.1f} MiB ({percent:.0%})', flush=True)
                            last_report = now
        pending.replace(target)
    finally:
        pending.unlink(missing_ok=True)


def stage(repo:Path,builds:Path,platform:str,*,allow_partial:bool=False)->tuple[Path,dict]:
    if platform not in ('linux','mac','win'):raise RuntimeError('Native release needs a platform')
    built=builds/'CreativeSuite/Built/cfconverter'/platform/'2026/Output'
    binary=built/('Converter.exe' if platform=='win' else 'Converter')
    if not binary.is_file():raise RuntimeError(f'No native compiled Converter: {binary}')
    receipt_path=built/'build-receipt.json'
    if not receipt_path.is_file():raise RuntimeError(f'No Converter native build receipt: {receipt_path}')
    receipt=json.loads(receipt_path.read_text())
    if (receipt.get('key')!='cfconverter' or receipt.get('platform')!=platform
        or receipt.get('sha256')!=digest(binary) or receipt.get('test_status')!='passed'):
        raise RuntimeError('Native Converter binary does not match its passing Build receipt')
    if not allow_partial and not receipt.get('release_ready'):
        raise RuntimeError('Native Converter Build receipt is not release-ready for the three conversion engines')
    web=builds/'CreativeSuite/Built/cfconverter/web/2026/frontend'
    for required in ('index.html','MediaEncoder/app.js','Blockify/app.js','DataSources/index.html','vendor/babylon.js','vendor/babylonjs.loaders.min.js','ifplayer/blockify/CIFBlockify.js'):
        if not (web/required).is_file():raise RuntimeError(f'Browser build missing: {required}')
    sdk=builds/'CreativeSuite/SDKs/cfconverter'/platform
    sdk_manifest=sdk/'manifest.json'
    engines=json.loads(sdk_manifest.read_text()) if sdk_manifest.is_file() else {'engines':{},'missing':list(ENGINE_NAMES)}
    # Development uses host tools, but release cannot silently embed dynamically linked binaries.
    packaged={}
    for name in ENGINE_NAMES:
        details=engines.get('engines',{}).get(name,{})
        path=Path(details.get('path','/missing'))
        if details.get('packaged') and path.is_file() and digest(path)==details.get('sha256'):
            packaged[name]=path
    missing=sorted(set(ENGINE_NAMES)-set(packaged))
    if missing and not allow_partial:raise RuntimeError('Cannot distribute missing self-contained engines: '+', '.join(missing)+'. Supply pinned archives via build/dependencies.json; --allow-partial is development only.')
    # The authoring UI consumes ONE compact read-only SQLite catalog.
    catalog=builds/SEARCH_OUTPUT
    has_search=_search_ready(catalog)
    if has_search:
        import sqlite3
        with sqlite3.connect(f'file:{catalog.resolve().as_posix()}?mode=ro',uri=True) as database:
            has_search={name for (name,) in database.execute('SELECT name FROM providers')}==set(SEARCH_SOURCES)
    if not has_search and not allow_partial:
        raise RuntimeError(f'Missing complete Converter-owned asset search database: {catalog}')
    # A standalone macOS bundle needs a relocatable Python runtime closure.
    # A host-installed python3 is development-only, not a distributable SDK.
    runtime=sdk/'PythonRuntime'
    runtime_manifest=runtime/'manifest.json'
    python_ok=False
    if platform=='mac' and runtime_manifest.is_file():
        data=json.loads(runtime_manifest.read_text())
        files=data.get('files',{})
        python_ok=(data.get('schema')=='cinterforge.cfconverter.python-runtime.v1'
                   and data.get('complete') is True and 'bin/python3' in files
                   and bool(files) and all(
                       isinstance(name,str) and not Path(name).is_absolute()
                       and '..' not in Path(name).parts and (runtime/name).is_file()
                       and not (runtime/name).is_symlink()
                       and digest(runtime/name)==sha
                       for name,sha in files.items())
                   and {str(file.relative_to(runtime)) for file in runtime.rglob('*') if file.is_file()}
                       == set(files) | {'manifest.json'})
    if platform=='mac' and not allow_partial and not python_ok:
        raise RuntimeError('Missing verified self-contained macOS Python runtime closure under SDKs/cfconverter/mac/PythonRuntime; developer system Python is not distributable')

    dest=builds/'CreativeSuite/Staged/cfconverter'/platform/'2026'
    dest.parent.mkdir(parents=True, exist_ok=True)
    # All failure-prone packaging happens in a candidate; preserve last good Stage.
    temp_holder=tempfile.TemporaryDirectory(prefix='cfconverter-stage-',dir=dest.parent)
    candidate=Path(temp_holder.name)/'2026'
    candidate.mkdir()
    shutil.copy2(receipt_path,candidate/'build-receipt.json')
    if platform=='mac':
        app=candidate/'CinterForgeConverter.app'
        macos=app/'Contents/MacOS'; resources=app/'Contents/Resources'; macos.mkdir(parents=True);resources.mkdir(parents=True)
        host=built/'ConverterDesktop'
        if not host.is_file():raise RuntimeError(f'macOS WebKit app host missing: {host}')
        shutil.copy2(host,macos/'CinterForgeConverter')
        shutil.copy2(binary,macos/'ConverterCLI')
        shutil.copytree(web,resources/'web')
        shutil.copy2(repo/'ConverterAPI.py',resources/'ConverterAPI.py')
        shutil.copy2(repo/'ConverterLocalServer.py',resources/'ConverterLocalServer.py')
        (resources/'api').mkdir(exist_ok=True)
        shutil.copy2(repo/'api/__init__.py',resources/'api/__init__.py')
        shutil.copy2(repo/'api/asset_gallery.py',resources/'api/asset_gallery.py')
        (resources/'build').mkdir(exist_ok=True)
        shutil.copy2(repo/'build/browser-dependencies.json',resources/'build/browser-dependencies.json')
        if has_search:
            staged_catalog=resources/'Databases/ConverterSearch/converter_search.db'
            staged_catalog.parent.mkdir(parents=True,exist_ok=True)
            _copy_large_resource(catalog, staged_catalog, label='Bundling search database')
        if python_ok:
            shutil.copytree(runtime,resources/'Runtime')

        (app/'Contents/Info.plist').write_text('''<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleIdentifier</key><string>com.cinterforge.converter</string>
<key>CFBundleName</key><string>CinterForge Converter</string>
<key>CFBundleExecutable</key><string>CinterForgeConverter</string>
<key>CFBundlePackageType</key><string>APPL</string>
<key>CFBundleShortVersionString</key><string>2026.1</string>
<key>CFBundleVersion</key><string>2026.1</string>
<key>NSHighResolutionCapable</key><true/>
</dict></plist>''')
        engine_dir=macos/'Engines'
    else:
        shutil.copy2(binary,candidate/binary.name)
        shutil.copytree(web,candidate/'Web')
        shutil.copy2(repo/'ConverterAPI.py',candidate/'ConverterAPI.py')
        shutil.copy2(repo/'ConverterLocalServer.py',candidate/'ConverterLocalServer.py')
        (candidate/'api').mkdir(exist_ok=True)
        shutil.copy2(repo/'api/__init__.py',candidate/'api/__init__.py')
        shutil.copy2(repo/'api/asset_gallery.py',candidate/'api/asset_gallery.py')
        (candidate/'build').mkdir(exist_ok=True)
        shutil.copy2(repo/'build/browser-dependencies.json',candidate/'build/browser-dependencies.json')
        if has_search:
            staged_catalog=candidate/'Databases/ConverterSearch/converter_search.db'
            staged_catalog.parent.mkdir(parents=True,exist_ok=True)
            _copy_large_resource(catalog, staged_catalog, label='Bundling search database')

        engine_dir=candidate/'Engines'
    engine_dir.mkdir(parents=True)
    for name,path in packaged.items():shutil.copy2(path,engine_dir/name)
    if platform == 'mac' and not allow_partial:
        # Verify the actual read-only catalog staged inside the application;
        # never certify a release merely because Builds has a valid database.
        if not _search_ready(staged_catalog):
            raise RuntimeError('Bundled uncompressed Converter search database failed validation')
        if digest(staged_catalog) != digest(catalog):
            raise RuntimeError('Staged Converter search database differs from Setup input')
    # Authored CraftMaster is part of the full repo. Never assert that C++ source equals executable capabilities.
    record={'schema':'cinterforge.converter.release.v2','platform':platform,
            'native_converter':True,'blockify_js':True,'blockify_ui':True,
            'ffmpeg_packaged':all(k in packaged for k in ('ffmpeg','ffprobe')),
            'imagemagick_packaged':'magick' in packaged,'assimp_packaged':'assimp' in packaged,
            'craftmaster_map_generation_linked':False,'java_to_bedrock_linked':False,
            'complete_for_kevin':False,'search_catalog_packaged':has_search,
            'python_runtime_packaged':python_ok if platform=='mac' else False,
            'local_api':True,'requires_python_runtime':True,'missing_packaged_engines':missing,
            'binary_sha256':digest(binary),'browser_source':str(web),
            'note':'CraftMaster map + Java->Bedrock implementations remain authored source, not linked into this Converter build.'}
    (candidate/'manifest.json').write_text(json.dumps(record,sort_keys=True,indent=2)+'\n')
    (candidate/'README.txt').write_text('CinterForge Converter 2026 — Blockify JavaScript + native media Converter.\n'
          'Mac: open CinterForgeConverter.app; choose a model in Blockify.\n'
          'CraftMaster map/Bedrock source is included in the full repository but not linked into this distributable.\n'
          'This build is not a complete Kevin release until CraftMaster and engine closure are verified.\n')
    release_zip = builds / f'CreativeSuite/Zipped/CinterForgeConverter-{platform}-2026.zip'
    zip_tree(candidate, release_zip)
    if platform == 'mac':
        # This is an observation, not a claim that the whole app fits a search-only budget.
        size_mib = release_zip.stat().st_size / (1024 * 1024)
        print(f'[CC stage] Complete compressed macOS app archive: {size_mib:.1f} MiB', flush=True)
    previous=dest.with_name('2026.previous-stage')
    if previous.exists():
        raise RuntimeError(f'Unreconciled Converter Stage: {previous}')
    if dest.exists():dest.rename(previous)
    try: candidate.rename(dest)
    except Exception:
        if previous.exists() and not dest.exists():previous.rename(dest)
        raise
    finally:
        temp_holder.cleanup()
    if previous.exists():shutil.rmtree(previous)
    return dest,record
