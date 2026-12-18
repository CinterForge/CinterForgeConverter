"""Acquire pinned prebuilt conversion engines into sibling Builds, never source.

An engine may be supplied by a trusted machine-wide SDK installation, or a
versioned archive with an explicitly pinned SHA-256 in the platform manifest.
Nothing is fetched when a valid already-staged executable is present.
"""
from __future__ import annotations

from collections import deque
import hashlib
import json
import os
from pathlib import Path
import shutil
import stat
import subprocess
import sys
import tarfile
import tempfile
import time
from urllib.request import urlopen, Request
import zipfile

ENGINES = {'ffmpeg': ('ffmpeg',), 'ffprobe': ('ffprobe',),
           'magick': ('magick', 'convert'), 'assimp': ('assimp',)}


def hash_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open('rb') as src:
        for chunk in iter(lambda: src.read(1024 * 1024), b''):
            h.update(chunk)
    return h.hexdigest()


def _extract(src: Path, target: Path) -> None:
    """Permit only regular archive files, with no absolute/traversing paths."""
    def safe(name: str) -> Path:
        rel = Path(name.replace('\\', '/'))
        if rel.is_absolute() or any(p in ('', '..') for p in rel.parts) or ':' in rel.parts[0]:
            raise RuntimeError(f'Unsafe engine archive path: {name}')
        return rel
    if zipfile.is_zipfile(src):
        with zipfile.ZipFile(src) as bundle:
            for member in bundle.infolist():
                rel = safe(member.filename)
                if member.is_dir():
                    continue
                mode = member.external_attr >> 16
                if stat.S_ISLNK(mode):
                    raise RuntimeError('Engine archives may not contain symlinks')
                output = target / rel
                output.parent.mkdir(parents=True, exist_ok=True)
                with bundle.open(member) as data, output.open('wb') as sink:
                    shutil.copyfileobj(data, sink)
                if mode & stat.S_IXUSR:
                    output.chmod(0o755)
    elif tarfile.is_tarfile(src):
        with tarfile.open(src) as bundle:
            for member in bundle:
                rel = safe(member.name)
                if member.isdir():
                    continue
                if not member.isfile():
                    raise RuntimeError(f'Non-regular file in engine archive: {member.name}')
                output = target / rel
                output.parent.mkdir(parents=True, exist_ok=True)
                with bundle.extractfile(member) as data, output.open('wb') as sink:
                    shutil.copyfileobj(data, sink)
                if member.mode & stat.S_IXUSR:
                    output.chmod(0o755)
    else:
        raise RuntimeError(f'Unsupported engine archive: {src}')


def _existing_mac_engine(names: tuple[str, ...]) -> Path | None:
    """Locate a Mac developer SDK, including Homebrew's unlinked full formula.

    Prefer ``imagemagick-full`` before a regular Homebrew ImageMagick.
    The formula is keg-only, so searching PATH alone misses its executable.
    These are *developer* tools: Stage must separately verify a portable
    binary and its dependent libraries and delegates for the installed app.
    """
    if sys.platform != 'darwin':
        return None

    # Try installed keg-only formulae first, then system-global SDKs.  Homebrew
    # --prefix without --installed can return a path for an UNINSTALLED formula.
    candidates = []
    is_imagemagick = any(name in ('magick', 'convert') for name in names)
    if is_imagemagick:
        for prefix in ('/opt/homebrew', '/usr/local'):
            candidates.extend(Path(prefix) / 'opt/imagemagick-full/bin' / name
                              for name in names)

    if 'assimp' in names:
        for prefix in ('/opt/homebrew', '/usr/local'):
            candidates.extend(Path(prefix) / 'opt/assimp/bin' / name for name in names)

    brew = _homebrew_executable()
    formulae = (('imagemagick-full', 'imagemagick') if is_imagemagick
                else ('assimp',) if 'assimp' in names else ())
    if brew:
        for formula in formulae:
            try:
                result = subprocess.run(
                    [brew, '--prefix', '--installed', formula], text=True,
                    capture_output=True, timeout=15, check=False)
            except (OSError, subprocess.TimeoutExpired):
                continue
            if result.returncode == 0 and result.stdout.strip():
                candidates.extend(Path(result.stdout.strip()) / 'bin' / name
                                  for name in names)

    for prefix in ('/opt/homebrew', '/usr/local', '/opt/local',
                   '/opt/homebrew/opt/imagemagick', '/usr/local/opt/imagemagick'):
        candidates.extend(Path(prefix) / 'bin' / name for name in names)

    return next((path for path in candidates
                 if path.is_file() and os.access(path, os.X_OK)), None)



def _homebrew_executable() -> str | None:
    """Find Homebrew on a Finder-launched or terminal-launched developer Mac."""
    found = shutil.which('brew')
    if found:
        return found
    return next((str(path) for path in
                 (Path('/opt/homebrew/bin/brew'), Path('/usr/local/bin/brew'))
                 if path.is_file() and os.access(path, os.X_OK)), None)


def _provision_mac_sdk(label: str, formula: str, names: tuple[str, ...]) -> Path | None:
    """Install the *developer SDK* only; never mark Homebrew files portable.

    Releases must independently stage and verify all dependent dylibs, modules,
    and architecture slices. Installing into Homebrew is not a release closure.
    """
    if sys.platform != 'darwin':
        return None
    brew = _homebrew_executable()
    if not brew:
        raise RuntimeError(f'{label} is missing and Homebrew was not found. '
                           'Install Homebrew or provide a SHA-256 pinned macOS engine archive.')
    print(f'[CC setup] {label} missing; installing the macOS developer SDK '
          '(Homebrew output follows; automatic updates disabled)', flush=True)
    command = [brew, 'install', '--no-ask', formula]
    # Setup runs unattended as part of `CC all mac`. It must not stop at
    # Homebrew's interactive confirmation or update the entire tap first.
    # The explicit --no-ask flag handles recent Homebrew confirmation prompts.
    # Homebrew's own output remains visible so long downloads/builds show progress.
    brew_environment = os.environ.copy()
    brew_environment.update({
        'HOMEBREW_NO_AUTO_UPDATE': '1',
        'HOMEBREW_NO_ASK': '1',
        'HOMEBREW_NO_ENV_HINTS': '1',
    })
    try:
        with subprocess.Popen(
            command, stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT, text=True, bufsize=1,
            env=brew_environment,
        ) as process:
            # Retain only a short diagnostic tail rather than accumulating an
            # unbounded log in memory during lengthy dependency installation.
            recent_output = deque(maxlen=100)
            assert process.stdout is not None
            for line in process.stdout:
                print(line, end='', flush=True)
                recent_output.append(line.rstrip())
            exit_code = process.wait()
    except OSError as exc:
        raise RuntimeError(f'Unable to launch Homebrew for {label}: {exc}') from exc
    if exit_code:
        output = '\n'.join(recent_output)
        if ('command line tools' in output.lower()
                and ('outdated' in output.lower() or 'too old' in output.lower())):
            raise RuntimeError(
                f'{label} developer Setup is blocked: the macOS Xcode Command '
                'Line Tools are outdated. Update them in System Settings > '
                'General > Software Update, or install the appropriate Command '
                'Line Tools from https://developer.apple.com/download/all/; '
                'then rerun ./CC setup mac. The verified search catalog will '
                'be reused; this does not require rebuilding its 13 million rows.'
            )
        raise RuntimeError(
            f'{label} Homebrew installation failed (exit {exit_code}): '
            f'{" ".join(command)}. Last output:\n' + '\n'.join(list(recent_output)[-12:])
        )
    installed = _existing_mac_engine(names)
    if installed is None:
        raise RuntimeError(f'Homebrew installed {formula}, but no executable {names[0]} was '
                           f'found in its keg. Check `brew --prefix --installed {formula}`.')
    print(f'[CC setup] {label} developer SDK available: {installed}', flush=True)
    return installed


def _provision_mac_imagemagick() -> Path | None:
    return _provision_mac_sdk('ImageMagick', 'imagemagick-full', ('magick', 'convert'))


def _provision_mac_assimp() -> Path | None:
    # The managed Conda package has the C API but no CLI on macOS ARM64.
    # Use a genuine separately installed developer CLI, not a copied dylib.
    return _provision_mac_sdk('Assimp CLI', 'assimp', ('assimp',))


def _download_pinned_archive(url: str, target: Path, engine: str) -> None:
    """Stream a pinned dependency with byte/percentage progress and no partial reuse."""
    with urlopen(Request(url, headers={'User-Agent': 'CinterForgeConverter/2026'}), timeout=90) as response:
        length = response.headers.get('Content-Length', '')
        total = int(length) if length.isdigit() else 0
        done = 0
        last = time.monotonic()
        print(f'[CC setup] Downloading {engine}: '
              + (f'{total / 1048576:.1f} MiB expected' if total else 'size unknown'), flush=True)
        with target.open('wb') as output:
            while chunk := response.read(4 * 1024 * 1024):
                output.write(chunk)
                done += len(chunk)
                now = time.monotonic()
                if now - last >= 2 or (total and done >= total):
                    percentage = f' ({done / total:.0%})' if total else ''
                    print(f'[CC setup] Download {engine}: {done / 1048576:.1f} MiB'
                          f'{percentage}', flush=True)
                    last = now
        if total and done != total:
            raise RuntimeError(f'Truncated {engine} download: {done} of {total} bytes')
        print(f'[CC setup] Downloaded {engine}: {done / 1048576:.1f} MiB', flush=True)


def install(repo: Path, builds: Path, platform: str, *, manifest: Path | None = None,
            strict: bool = True) -> dict:
    """Resolve all external engines; only download artifacts with pinned hashes.

    Manifest format: {"platforms":{"linux":{"ffmpeg":{"url":"https://...",
    "sha256":"...","binary":"path/inside/archive"}}}}.
    """
    target = builds / 'CreativeSuite/SDKs/cfconverter' / platform / 'Engines'
    target.mkdir(parents=True, exist_ok=True)
    manifest = manifest or repo / 'build/dependencies.json'
    pins = json.loads(manifest.read_text()).get('platforms', {}).get(platform, {}) if manifest.is_file() else {}
    results = {}
    missing = []
    for engine, names in ENGINES.items():
        filename = names[0] + ('.exe' if platform == 'win' else '')
        destination = target / filename
        candidate = next((p for p in [destination] if p.is_file()), None)
        if candidate is None and (entry := pins.get(engine)):
            url, sha = entry.get('url', ''), entry.get('sha256', '')
            if not url.startswith('https://') or len(sha) != 64 or any(c not in '0123456789abcdef' for c in sha.lower()):
                raise RuntimeError(f'{engine} dependency must have a trusted HTTPS URL and pinned SHA-256')
            downloads = builds / 'CreativeSuite/SDKs/cfconverter/downloads'
            downloads.mkdir(parents=True, exist_ok=True)
            archive = downloads / (sha + '.archive')
            if not archive.exists() or hash_file(archive) != sha:
                with tempfile.NamedTemporaryFile(prefix='engine-', dir=downloads, delete=False) as stream:
                    partial = Path(stream.name)
                try:
                    _download_pinned_archive(url, partial, engine)
                    if hash_file(partial) != sha:
                        raise RuntimeError(f'Pinned SHA-256 mismatch: {engine}')
                    partial.replace(archive)
                finally:
                    partial.unlink(missing_ok=True)
            with tempfile.TemporaryDirectory(prefix='unpack-', dir=downloads) as temp:
                unpacked = Path(temp)
                _extract(archive, unpacked)
                binary = entry.get('binary', '')
                src = unpacked / binary
                if not binary or not src.is_file() or not src.resolve().is_relative_to(unpacked.resolve()):
                    raise RuntimeError(f'Missing pinned engine binary {engine}: {binary}')
                shutil.copy2(src, destination)
                destination.chmod(0o755)
            candidate = destination
        if candidate is None:
            # Existing installed SDKs are allowed for developer builds; their
            # identity is recorded and no download is claimed. Production
            # artifact closure must be independently verified at Stage/Test.
            binary = next((shutil.which(name + ('.exe' if platform == 'win' else '')) for name in names
                           if shutil.which(name + ('.exe' if platform == 'win' else ''))), None)
            if not binary and platform == 'mac':
                mac_binary = _existing_mac_engine(names)
                binary = str(mac_binary) if mac_binary is not None else None
            if binary:
                candidate = Path(binary)
                # Do NOT copy a dynamically linked executable out of its SDK
                # and pretend its shared-library closure travels with it.
        if candidate is None and platform == 'mac' and engine == 'magick' and strict:
            # Setup must provision a usable Mac development engine. Stage still
            # refuses to call a Homebrew binary a self-contained release.
            candidate = _provision_mac_imagemagick()
        if candidate is None and platform == 'mac' and engine == 'assimp' and strict:
            candidate = _provision_mac_assimp()
        if candidate is None:
            missing.append(engine)
        else:
            results[engine] = {'path': str(candidate.resolve()), 'sha256': hash_file(candidate),
                               'packaged': candidate.parent == target}
    record = {'schema': 'cinterforge.cfconverter.engines.v1', 'platform': platform,
              'engines': results, 'missing': missing}
    (target.parent / 'manifest.json').write_text(json.dumps(record, indent=2, sort_keys=True) + '\n')
    if strict and missing:
        raise RuntimeError(
            f'Missing {platform} Converter engines: {", ".join(missing)}. '
            f'Checked installed SDK executables and pinned archives in {manifest}. '
            'For a self-contained release, supply hashes and a complete portable '
            'engine/library closure; developer Homebrew binaries alone are not distributable.')
    return record
