"""Assemble verified Converter CLI and authored Babylon.js UI into one macOS app release.

No source writes, no implicit dependencies on Server/WebApp/Steam. This is not a
CraftMaster native integration until the actual Minecraft format handlers link.
"""
from __future__ import annotations
import hashlib,json,os,shutil,stat,tempfile,zipfile
from pathlib import Path
from .browser import digest

ENGINE_NAMES=('ffmpeg','ffprobe','magick','assimp')

def zip_tree(folder:Path, target:Path)->None:
    target.parent.mkdir(parents=True,exist_ok=True)
    tmp=target.with_suffix('.zip.partial')
    with zipfile.ZipFile(tmp,'w',compression=zipfile.ZIP_DEFLATED,compresslevel=6) as archive:
        for file in sorted(folder.rglob('*')):
            if file.is_symlink():raise RuntimeError(f'Symlink in Converter release: {file}')
            if file.is_file():
                rel=file.relative_to(folder.parent)
                archive.write(file,rel.as_posix())
    tmp.replace(target)


def stage(repo:Path,builds:Path,platform:str,*,allow_partial:bool=False)->tuple[Path,dict]:
    if platform not in ('linux','mac','win'):raise RuntimeError('Native release needs a platform')
    built=builds/'CreativeSuite/Built/cfconverter'/platform/'2026/Output'
    binary=built/('Converter.exe' if platform=='win' else 'Converter')
    if not binary.is_file():raise RuntimeError(f'No native compiled Converter: {binary}')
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
    dest=builds/'CreativeSuite/Staged/cfconverter'/platform/'2026'
    if dest.exists():shutil.rmtree(dest)
    dest.mkdir(parents=True)
    shutil.copy2(built/'build-receipt.json',dest/'build-receipt.json')
    if platform=='mac':
        app=dest/'CinterForgeConverter.app'
        macos=app/'Contents/MacOS'; resources=app/'Contents/Resources'; macos.mkdir(parents=True);resources.mkdir(parents=True)
        host=built/'ConverterDesktop'
        if not host.is_file():raise RuntimeError(f'macOS WebKit app host missing: {host}')
        shutil.copy2(host,macos/'CinterForgeConverter')
        shutil.copy2(binary,macos/'ConverterCLI')
        shutil.copytree(web,resources/'web')
        shutil.copy2(repo/'ConverterAPI.py',resources/'ConverterAPI.py')
        shutil.copy2(repo/'ConverterLocalServer.py',resources/'ConverterLocalServer.py')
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
        shutil.copy2(binary,dest/binary.name)
        shutil.copytree(web,dest/'Web')
        shutil.copy2(repo/'ConverterAPI.py',dest/'ConverterAPI.py')
        shutil.copy2(repo/'ConverterLocalServer.py',dest/'ConverterLocalServer.py')
        engine_dir=dest/'Engines'
    engine_dir.mkdir(parents=True)
    for name,path in packaged.items():shutil.copy2(path,engine_dir/name)
    # Authored CraftMaster is part of the full repo. Never assert that C++ source equals executable capabilities.
    record={'schema':'cinterforge.converter.release.v2','platform':platform,
            'native_converter':True,'blockify_js':True,'blockify_ui':True,
            'ffmpeg_packaged':all(k in packaged for k in ('ffmpeg','ffprobe')),
            'imagemagick_packaged':'magick' in packaged,'assimp_packaged':'assimp' in packaged,
            'craftmaster_map_generation_linked':False,'java_to_bedrock_linked':False,
            'complete_for_kevin':False,
            'local_api':True,'requires_python_runtime':True,'missing_packaged_engines':missing,
            'binary_sha256':digest(binary),'browser_source':str(web),
            'note':'CraftMaster map + Java->Bedrock implementations remain authored source, not linked into this Converter build.'}
    (dest/'manifest.json').write_text(json.dumps(record,sort_keys=True,indent=2)+'\n')
    (dest/'README.txt').write_text('CinterForge Converter 2026 — Blockify JavaScript + native media Converter.\n'
          'Mac: open CinterForgeConverter.app; choose a model in Blockify.\n'
          'CraftMaster map/Bedrock source is included in the full repository but not linked into this distributable.\n'
          'This build is not a complete Kevin release until CraftMaster and engine closure are verified.\n')
    zip_tree(dest,builds/f'CreativeSuite/Zipped/CinterForgeConverter-{platform}-2026.zip')
    return dest,record
