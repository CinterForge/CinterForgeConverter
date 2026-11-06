#!/usr/bin/env python3
"""Local-only two-page CinterForge Creative Suite server.

Downloads installers into a managed folder; supports native macOS DMG app copies
and portable archives; Windows MSI/EXE packages use verified local extraction.
Unsupported installer formats remain staged and explicitly uninstalled.
Never reports style activation unless an actual integration was performed.
"""
from __future__ import annotations

import argparse
import importlib.util
import hashlib
import json
import mimetypes
import os
import platform
import re
import shutil
import subprocess
import sys
import threading
import time
import webbrowser
import zipfile
from http import HTTPStatus
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import parse_qs, urlparse
from urllib.request import Request, urlopen

import search_backend

ROOT = Path(__file__).resolve().parent
# Always read the maintained CSV, not the legacy Baseline/apps.json.
sys.path.insert(0, str(ROOT.parent / 'shared'))
from upstream_catalog import read_catalog
APPS = {entry['name']: entry for entry in read_catalog()}
def application_storage_root() -> Path:
    """Keep Suite-managed applications outside disposable Builds staging."""
    product_path = os.environ.get('CINTERFORGE_PRODUCT_ROOT', '').strip()
    if not product_path:
        raise RuntimeError('CINTERFORGE_PRODUCT_ROOT is required for persistent Suite applications')
    product = Path(product_path).expanduser().resolve(strict=True)
    if product.name != 'CinterForge':
        raise ValueError('Invalid CinterForge product root')
    return product / 'Applications'


def target_platform_key(value: str) -> str:
    aliases = {'macos': 'macOS', 'darwin': 'macOS', 'windows': 'Windows', 'linux': 'Linux'}
    platform_name = aliases.get(str(value).lower())
    if platform_name is None:
        raise ValueError('Unsupported target platform: ' + str(value))
    return platform_name


def installed_application_states() -> dict:
    result = {}
    for target_platform in ('macOS', 'Windows', 'Linux'):
        platform_root = STORAGE / target_platform
        if not platform_root.is_dir():
            continue
        for folder in platform_root.iterdir():
            state_file = folder / 'state.json'
            if not folder.is_dir() or folder.is_symlink() or not state_file.is_file():
                continue
            try:
                state = json.loads(state_file.read_text(encoding='utf-8'))
                if state.get('phase') == 'installed':
                    result.setdefault(folder.name, {})[target_platform] = state
            except (ValueError, OSError):
                continue
    return result


STORAGE = application_storage_root()
STYLES = ROOT / 'CFStyleGenerator' / 'Generated'
JOBS: dict[str, dict] = {}
LOCK = threading.Lock()
MAX_BYTES = 1_500_000_000

# Load the same model downloader used by --update-data; no duplicate download logic.
MODEL_SCRIPT = ROOT / "Models" / "model_catalog.py"
model_spec = importlib.util.spec_from_file_location("cinterforge_model_catalog", MODEL_SCRIPT)
model_module = importlib.util.module_from_spec(model_spec)
model_spec.loader.exec_module(model_module)
MODELS = {entry["ID"]: entry for entry in json.loads((ROOT / "models.json").read_text(encoding="utf-8"))} if (ROOT / "models.json").is_file() else {}
MODEL_JOBS: dict[str, str] = {}

def model_state(builds: Path, entry: dict) -> dict:
    target = model_module.model_destination(builds / "Models", entry)
    return {"installed": target.is_file() and target.stat().st_size > 0, "bytes": target.stat().st_size if target.is_file() else 0, "busy": MODEL_JOBS.get(entry["ID"]) == "downloading", "error": MODEL_JOBS.get(entry["ID"], "") if MODEL_JOBS.get(entry["ID"], "").startswith("ERROR") else ""}

def download_model_job(builds: Path, entry: dict) -> None:
    try:
        model_module.download_model(entry, builds / "Models")
        MODEL_JOBS[entry["ID"]] = "complete"
    except Exception as error:
        MODEL_JOBS[entry["ID"]] = f"ERROR: {error}"

# User-selected Hugging Face repositories are separate from the build-time catalog.
# Downloading does not imply that the inference runtime can execute the repository.
HF_KINDS = {"llm", "llm-lora", "image", "image-lora"}
HF_ID_PATTERN = re.compile(r"^[A-Za-z0-9][A-Za-z0-9_.-]*/[A-Za-z0-9][A-Za-z0-9_.-]*$")
HF_DOWNLOADS: dict[str, str] = {}
SELECTION_SCRIPT = ROOT / "Models" / "model_selection.py"
selection_spec = importlib.util.spec_from_file_location("cinterforge_model_selection", SELECTION_SCRIPT)
selection_module = importlib.util.module_from_spec(selection_spec)
selection_spec.loader.exec_module(selection_module)



def hf_install_root(builds: Path) -> Path:
    """Permanent product data, never generated Builds/Models."""
    explicit = os.environ.get("CINTERFORGE_PRODUCT_ROOT", "").strip()
    if not explicit:
        raise RuntimeError("CINTERFORGE_PRODUCT_ROOT must identify the outer CinterForge product directory")
    product = Path(explicit).expanduser().resolve(strict=True)
    if product.name != "CinterForge":
        raise ValueError("Invalid CinterForge product root")
    return product / "Models"


def hf_repository_path(builds: Path, repository_id: str) -> Path:
    if not HF_ID_PATTERN.fullmatch(repository_id) or ".." in repository_id:
        raise ValueError("Invalid owner/repository model ID")
    return hf_install_root(builds).joinpath(*repository_id.split("/"))


def hf_repository_info(repository_id: str) -> dict:
    if not HF_ID_PATTERN.fullmatch(repository_id) or ".." in repository_id:
        raise ValueError("Enter a Hugging Face model repository ID such as owner/repository")
    from urllib.parse import quote
    address = "https://huggingface.co/api/models/" + quote(repository_id, safe="/")
    with urlopen(Request(address, headers={"User-Agent": "CinterForge/1.0"}), timeout=30) as response:
        info = json.load(response)
    if info.get("gated"):
        raise ValueError("This repository is gated; authenticate through Hugging Face before downloading")
    return info


def hf_manifest_path(builds: Path, kind: str, repository_id: str) -> Path:
    # Legacy function name retained for callers; no manifest is written.
    if kind not in HF_KINDS:
        raise ValueError("Invalid model type")
    return hf_repository_path(builds, repository_id)


def hf_installed(builds: Path) -> list[dict]:
    """Enumerate complete repository folders, without installation manifests."""
    root = hf_install_root(builds)
    entries = []
    if not root.is_dir():
        return entries
    for owner in sorted(root.iterdir()):
        if owner.is_symlink() or not owner.is_dir():
            continue
        for repository in sorted(owner.iterdir()):
            repository_id = f"{owner.name}/{repository.name}"
            if (repository.is_symlink() or not repository.is_dir()
                    or not HF_ID_PATTERN.fullmatch(repository_id)
                    or repository.name.endswith(".installing")):
                continue
            if not any(path.is_file() for path in repository.rglob("*")):
                continue
            entries.append({"repo_id": repository_id, "kind": "repository", "base_model": "", "status": "installed"})
    return entries


def hf_download_job(builds: Path, kind: str, repository_id: str, plan: dict) -> None:
    key = kind + ":" + repository_id
    try:
        folder = hf_repository_path(builds, repository_id)
        selection_module.install(plan, folder)
        HF_DOWNLOADS[key] = "complete"
    except Exception as error:
        HF_DOWNLOADS[key] = "ERROR: " + str(error)


# Built-in catalog models are separate from user-selected Hugging Face repositories.
CATALOG_FILE = ROOT / "model_catalog.json"

def built_in_catalog():
    return json.loads(CATALOG_FILE.read_text(encoding="utf-8")) if CATALOG_FILE.is_file() else []

def built_in_install_root() -> Path:
    explicit = os.environ.get("CINTERFORGE_PRODUCT_ROOT", "").strip()
    if not explicit:
        raise RuntimeError("CINTERFORGE_PRODUCT_ROOT must identify the outer CinterForge product directory")
    product = Path(explicit).expanduser().resolve(strict=True)
    if product.name != "CinterForge":
        raise ValueError("Invalid CinterForge product root")
    return product / "BuiltIn"


def built_in_state(builds):
    results = []
    for item in built_in_catalog():
        identifier = item["ID"]
        installed = built_in_install_root() / identifier
        package = builds / "Models" / "Packages" / (identifier + ".zip")
        results.append({"id": identifier, "name": item["Name"], "installed": (installed / "cinterforge-model.json").is_file(), "available": package.is_file()})
    return results

def install_built_in(builds, identifier):
    if identifier not in {item["ID"] for item in built_in_catalog()}:
        raise ValueError("Unknown catalog model")
    package = builds / "Models" / "Packages" / (identifier + ".zip")
    if not package.is_file():
        raise ValueError("Model package missing; run --update-data then --update-assets")
    target = built_in_install_root() / identifier
    temporary = target.with_name(identifier + ".installing")
    if temporary.exists():
        shutil.rmtree(temporary)
    temporary.mkdir(parents=True)
    try:
        with zipfile.ZipFile(package) as archive:
            for entry in archive.infolist():
                destination = (temporary / entry.filename).resolve()
                if not destination.is_relative_to(temporary.resolve()) or entry.is_dir() and entry.filename.startswith("/"):
                    raise ValueError("Unsafe package member")
                if entry.is_dir():
                    destination.mkdir(parents=True, exist_ok=True)
                else:
                    destination.parent.mkdir(parents=True, exist_ok=True)
                    with archive.open(entry) as source, destination.open("wb") as output:
                        shutil.copyfileobj(source, output)
        if not (temporary / "cinterforge-model.json").is_file():
            raise ValueError("Package missing manifest")
        if target.exists():
            shutil.rmtree(target)
        temporary.rename(target)
    finally:
        if temporary.exists():
            shutil.rmtree(temporary)

DATABASES = {
    "pd12m": ("PD12MSearch", "pd12m_index.db"),
    "objaverse": ("ObjaverseSearch", "objaverse_index.db"),
    "mixamo": ("MixamoSearch", "mixamo_index.db"),
    "openclipart": ("OpenclipartSearch", "openclipart_index.db"),
    "heroicons": ("HeroiconsSearch", "heroicons_index.db"),
    "lucide": ("LucideSearch", "lucide_index.db"),
    "kenney": ("KenneySearch", "kenney_index.db"),
    "incompetech": ("IncompetechSearch", "incompetech_index.db"),
    "polyhaven": ("PolyhavenSearch", "polyhaven_index.db"),
}



def database_path(builds: Path, provider: str) -> Path:
    folder, filename = DATABASES[provider]
    return application_storage_root().parent / "DataSources" / folder / filename


def database_state(builds: Path, provider: str) -> dict:
    path = database_path(builds, provider)
    return {"provider": provider, "installed": path.is_file() and path.stat().st_size >= 4096, "path": str(path), "bytes": path.stat().st_size if path.is_file() else 0}


def install_database(server, provider: str) -> dict:
    folder, filename = DATABASES[provider]
    target = database_path(server.builds, provider)
    target.parent.mkdir(parents=True, exist_ok=True)
    repo_root = server.repo_root
    sync = repo_root / "CinterForgeServer" / "cinter" / "build_cinterforge" / "publishing" / "cloudflare_r2_sync.py"
    if not sync.is_file():
        raise FileNotFoundError(f"Cloudflare sync tool is missing: {sync}")
    config = server.cloudflare_config
    if not config.is_file():
        raise FileNotFoundError(f"Cloudflare config is missing: {config}")
    provider_name = os.environ.get("CINTERFORGE_SEARCH_INDEX_CLOUDFLARE_PROVIDER", os.environ.get("CINTERFORGE_PACKS_CLOUDFLARE_PROVIDER", "cloudflare_r2_usdz"))
    base = os.environ.get("CINTERFORGE_SEARCH_INDEX_CLOUDFLARE_PREFIX", "search-indexes").strip("/")
    command = [sys.executable, str(sync), "download-sync", "--config", str(config), "--provider", provider_name, "--local", str(target.parent), "--extension", ".db", "--prefix", f"{base}/{folder}"]
    subprocess.run(command, cwd=repo_root, check=True)
    state = database_state(server.builds, provider)
    if not state["installed"]:
        raise RuntimeError(f"Cloudflare download completed but {filename} is missing/incomplete")
    return state


def safe_zip_extract(archive: Path, destination: Path) -> None:
    destination.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(archive) as bundle:
        for item in bundle.infolist():
            target = (destination / item.filename).resolve()
            if not target.is_relative_to(destination.resolve()):
                raise ValueError('Unsafe archive entry: ' + item.filename)
            if item.file_size > MAX_BYTES:
                raise ValueError('Oversized archive entry: ' + item.filename)
            # Ignore symlink entries in ZIP files.
            if ((item.external_attr >> 16) & 0o170000) == 0o120000:
                raise ValueError('Symlink in ZIP: ' + item.filename)
        bundle.extractall(destination)


def update(name: str, **fields: object) -> None:
    with LOCK:
        JOBS.setdefault(name, {}).update(fields)
        snapshot = dict(JOBS[name])
    target_platform = target_platform_key(fields.get('targetPlatform', JOBS[name].get('targetPlatform', 'macOS' if platform.system() == 'Darwin' else 'Windows' if platform.system() == 'Windows' else 'Linux')))
    state = STORAGE / target_platform / name / 'state.json'
    state.parent.mkdir(parents=True, exist_ok=True)
    state.write_text(json.dumps(snapshot, indent=2) + '\n')


def download(url: str, target: Path, name: str) -> str:
    """Use the shared upstream publisher downloader; retain original artifacts."""
    from importlib.util import spec_from_file_location, module_from_spec
    path = ROOT.parent / 'shared' / 'reference_installer_download.py'
    spec = spec_from_file_location('cinterforge_reference_installer_download', path)
    if spec is None or spec.loader is None:
        raise RuntimeError(f'Missing shared reference downloader: {path}')
    module = module_from_spec(spec)
    spec.loader.exec_module(module)
    return module.acquire(url, target, progress=lambda total, expected: update(name, bytesDownloaded=total, bytesTotal=expected))


def install_macos_dmg(dmg: Path, name: str, destination: Path) -> Path:
    mount = destination / 'MountedVolume'
    mount.mkdir(parents=True, exist_ok=True)
    subprocess.run(['hdiutil', 'attach', '-readonly', '-nobrowse', '-mountpoint', str(mount), str(dmg)], check=True, capture_output=True, text=True)
    try:
        candidates = [p for p in mount.rglob('*.app') if not any(parent.suffix == '.app' for parent in p.parents)]
        if len(candidates) != 1:
            raise RuntimeError(f'Expected exactly one application in DMG; found {len(candidates)}. Manual install required.')
        source = candidates[0]
        target = destination / 'Applications' / source.name
        target.parent.mkdir(parents=True, exist_ok=True)
        if target.exists():
            shutil.rmtree(target)
        shutil.copytree(source, target, symlinks=True)
        return target
    finally:
        subprocess.run(['hdiutil', 'detach', str(mount)], capture_output=True, text=True)



# Exact executable identities are required: a random EXE in an unpacked setup
# archive does not establish a working application installation.
WINDOWS_EXECUTABLES = {
    'Blender': ('cf3d.exe',),
    'GIMP': ('cfimage-3.0.exe', 'cfimage-3.exe', 'cfimage.exe'),
    'Krita': ('cfpaint.exe',),
    'Inkscape': ('cfvector.exe',),
    'Scribus': ('cfdocument.exe',),
    'Kdenlive': ('cfvideo.exe',),
    'Natron': ('Natron.exe',),
    'Tenacity': ('tenacity.exe',),
}


def windows_application_executable(name: str, installed: Path) -> Path:
    """Resolve a known program, never an installer/uninstaller or helper."""
    expected = WINDOWS_EXECUTABLES.get(name)
    if not expected:
        raise RuntimeError(f'No verified Windows executable identity for {name}')
    if installed.is_file():
        if installed.name.lower() in {value.lower() for value in expected}:
            return installed
        raise RuntimeError(f'Unexpected Windows executable for {name}: {installed}')
    for executable_name in expected:
        matches = [candidate for candidate in installed.rglob('*')
                   if candidate.is_file() and candidate.name.lower() == executable_name.lower()]
        if len(matches) == 1:
            return matches[0]
        if len(matches) > 1:
            raise RuntimeError(f'Ambiguous Windows executable {executable_name}: {matches}')
    raise RuntimeError(f'Installed {name} payload has no expected Windows executable: {expected}')


def install_windows_package(artifact: Path, destination: Path, name: str) -> Path:
    """Extract Windows packages without writing to global Program Files.

    An MSI administrative image is supported by Windows Installer. For EXE
    archives, 7-Zip must successfully unpack a portable application. An
    arbitrary setup EXE is NOT assumed to be extractable or installed.
    """
    if platform.system() != 'Windows':
        raise RuntimeError('Windows package extraction requires a Windows host')

    extracted = destination / 'Applications'
    temporary = destination / 'Applications.installing'
    if temporary.exists():
        shutil.rmtree(temporary)
    temporary.mkdir(parents=True)
    try:
        extension = artifact.suffix.lower()
        if extension == '.msi':
            command = [
                'msiexec', '/a', str(artifact), '/qn', '/norestart',
                f'TARGETDIR={temporary.resolve()}',
            ]
        elif extension == '.exe':
            seven_zip = shutil.which('7z') or shutil.which('7za')
            if not seven_zip:
                raise RuntimeError('EXE extraction requires 7-Zip (7z/7za) on PATH')
            command = [seven_zip, 'x', '-y', f'-o{temporary.resolve()}', str(artifact)]
        else:
            raise ValueError('Not a Windows installation package: ' + artifact.name)

        subprocess.run(command, check=True, capture_output=True, text=True, timeout=900)
        # Require the known application executable. Setup helpers and embedded
        # prerequisite executables are not evidence of a usable installation.
        windows_application_executable(name, temporary)
        if extracted.exists():
            shutil.rmtree(extracted)
        temporary.rename(extracted)
        return extracted
    finally:
        if temporary.exists():
            shutil.rmtree(temporary)


def apply_style(name: str, installed: Path | None) -> tuple[str, str]:
    """Stage actual generated assets. Report activation separately, never fake it."""
    source = STYLES / APPS[name]['styleKey']
    if not source.is_dir():
        return 'missing', 'Style generator output missing'
    target_platform = target_platform_key(JOBS.get(name, {}).get('targetPlatform', 'macOS' if platform.system() == 'Darwin' else 'Windows' if platform.system() == 'Windows' else 'Linux'))
    destination = STORAGE / target_platform / name / 'Style'
    if destination.exists():
        shutil.rmtree(destination)
    shutil.copytree(source, destination)
    # Blender supports running our generated script via the native --python CLI.
    # This is activated on launch (not by editing a user's global preferences).
    if name == 'Blender' and installed:
        return 'launch-integrated', 'Blender style script will be executed on launch; native settings are not changed until launch.'
    if name == 'Tenacity':
        return 'not-supported', 'Tenacity native settings serialization has not been verified; target JSON staged only.'
    return 'staged-only', 'Native theme payload staged; automatic activation is not verified for this app/version.'


def browser_download(url: str, target: Path, name: str) -> str:
    """Allow human verification in the system browser, then use the same installer."""
    downloads = Path.home() / 'Downloads'
    expected = downloads / target.name
    started = time.time()
    update(name, phase='awaiting-browser-download', message=(
        'Complete the Blender download in your browser. Save the DMG/ZIP to Downloads; '
        'CinterForge will continue automatically when it finishes.'
    ))
    if not webbrowser.open(url):
        raise RuntimeError('Could not open the system browser for the download')
    deadline = time.monotonic() + 15 * 60
    previous_size = -1
    stable_since = None
    while time.monotonic() < deadline:
        if expected.is_file() and expected.stat().st_mtime >= started - 2:
            size = expected.stat().st_size
            if size > 1024 * 1024 and size == previous_size:
                if stable_since is not None and time.monotonic() - stable_since >= 4:
                    target.parent.mkdir(parents=True, exist_ok=True)
                    shutil.copy2(expected, target)
                    digest = hashlib.sha256()
                    with target.open('rb') as source:
                        for block in iter(lambda: source.read(1024 * 1024), b''):
                            digest.update(block)
                    update(name, bytesDownloaded=size, bytesTotal=size)
                    return digest.hexdigest()
            else:
                stable_since = time.monotonic()
            previous_size = size
        time.sleep(2)
    raise TimeoutError(f'Browser download not found in Downloads: {target.name}. Click Install again to retry.')


def run_install(name: str, requested_platform: str) -> None:
    entry = APPS[name]
    system = platform.system()
    target_platform = target_platform_key(requested_platform)
    key = target_platform.lower()
    url = entry['links'].get(key, '')
    if not url:
        update(name, phase='error', error='No verified download URL for this platform')
        return
    folder = STORAGE / target_platform / name
    folder.mkdir(parents=True, exist_ok=True)
    filename = Path(urlparse(url).path).name
    # All downloads go to one staging tree, never inside installed apps.
    download_folder = STORAGE / 'UnforkedInstallers' / target_platform / name
    download_folder.mkdir(parents=True, exist_ok=True)
    artifact = download_folder / filename
    try:
        download_mode = str(entry.get('downloadMode') or 'direct').strip().lower()
        print(f'[CreativeSuite] install name={name!r} platform={key} mode={download_mode!r} url={url}', flush=True)
        update(name, phase='downloading', error=None, url=url, downloadMode=download_mode, bytesDownloaded=0, bytesTotal=0)
        checksum = browser_download(url, artifact, name) if download_mode == 'browser' else download(url, artifact, name)
        update(name, phase='installing', sha256=checksum, artifact=str(artifact))
        installed = None
        if target_platform == 'macOS' and system == 'Darwin' and artifact.suffix.lower() == '.dmg':
            installed = install_macos_dmg(artifact, name, folder)
        elif artifact.suffix.lower() == '.zip':
            extracted = folder / 'Applications'
            safe_zip_extract(artifact, extracted)
            if target_platform == 'Windows':
                windows_application_executable(name, extracted)
            installed = extracted
        elif target_platform == 'Windows' and system == 'Windows' and artifact.suffix.lower() in ('.exe', '.msi'):
            installed = install_windows_package(artifact, folder, name)
        else:
            # Unsupported/foreign installers stay staged; never report installed.
            update(name, phase='downloaded', targetPlatform=target_platform,
                   message='Installer downloaded; installation is not yet complete.')
            return
        # Style staging is part of successful installation; do not discard the
        # download if this operation fails.
        style_status, note = apply_style(name, installed)
        # Preserve original upstream installers for cross-platform inspection.
        update(name, phase='installed', installedPath=str(installed), targetPlatform=target_platform, styleStatus=style_status,
               styleNote=note, message='Application files installed locally. Check style status separately.')
    except Exception as error:
        update(name, phase='error', error=str(error))


def launch(name: str) -> None:
    state = JOBS.get(name, {})
    path_text = state.get('installedPath')
    if not path_text:
        raise RuntimeError('No verified local installation is recorded')
    installed = Path(path_text)
    if not installed.exists():
        raise FileNotFoundError(str(installed))
    if platform.system() == 'Darwin' and installed.suffix == '.app':
        if name == 'Blender':
            script = STORAGE / 'macOS' / name / 'Style' / 'apply_cinterforge.py'
            executable = installed / 'Contents' / 'MacOS' / 'Blender'
            if not executable.is_file() or not script.is_file():
                raise RuntimeError('Blender executable/style script missing')
            subprocess.Popen([str(executable), '--python', str(script)])
        else:
            subprocess.Popen(['open', str(installed)])
        return
    if platform.system() == 'Windows':
        executable = windows_application_executable(name, installed)
        command = [str(executable)]
        if name == 'Blender':
            script = STORAGE / 'Windows' / name / 'Style' / 'apply_cinterforge.py'
            if not script.is_file():
                raise RuntimeError(f'Blender style script missing: {script}')
            command.extend(['--python', str(script)])
        subprocess.Popen(command, cwd=str(executable.parent))
        return
    raise RuntimeError('Unsupported launch platform')


# Supported asset types are declared explicitly; an installer category alone
# does not establish that an application can edit a particular format.
EDITOR_EXTENSIONS = {
    'GIMP': {'.png', '.jpg', '.jpeg', '.gif', '.webp', '.tif', '.tiff', '.bmp', '.psd'},
    'Krita': {'.png', '.jpg', '.jpeg', '.gif', '.webp', '.tif', '.tiff', '.bmp', '.psd', '.kra'},
    'Inkscape': {'.svg', '.svgz', '.pdf'},
    'Scribus': {'.sla', '.svg', '.pdf'},
    'Blender': {'.blend', '.obj', '.fbx', '.gltf', '.glb', '.stl', '.dae', '.usd', '.usdz'},
    'Kdenlive': {'.mp4', '.mov', '.webm', '.mkv', '.mp3', '.wav', '.flac'},
    'Natron': {'.png', '.jpg', '.jpeg', '.exr', '.tif', '.tiff', '.mov', '.mp4'},
    'Tenacity': {'.wav', '.mp3', '.flac', '.ogg', '.aiff', '.aif'},
}


def installed_editor_path(name: str) -> Path | None:
    with LOCK:
        recorded = JOBS.get(name, {}).get('installedPath')
    if recorded and Path(recorded).exists():
        return Path(recorded)
    host = 'Windows' if platform.system() == 'Windows' else 'macOS' if platform.system() == 'Darwin' else 'Linux'
    managed = STORAGE / host / name / 'state.json'
    if managed.is_file():
        try:
            state = json.loads(managed.read_text(encoding='utf-8'))
            candidate = Path(state['installedPath'])
            if state.get('phase') == 'installed' and candidate.exists():
                return candidate
        except (KeyError, ValueError, OSError):
            pass
    # Detect existing installations, not just installations managed by Suite.
    if platform.system() == 'Darwin':
        for root in (Path('/Applications'), Path.home() / 'Applications'):
            for candidate_name in (name + '.app', 'Krita.app' if name == 'Krita' else name + '.app'):
                candidate = root / candidate_name
                if candidate.is_dir():
                    return candidate
    return None


def launch_editor_with_asset(name: str, asset: Path) -> None:
    installed = installed_editor_path(name)
    if not installed:
        raise RuntimeError(f'{name} is not installed')
    if platform.system() == 'Darwin' and installed.suffix == '.app':
        subprocess.Popen(['open', '-a', str(installed), str(asset)])
        return
    if platform.system() == 'Windows':
        executable = windows_application_executable(name, installed)
        subprocess.Popen([str(executable), str(asset)], cwd=str(executable.parent))
        return
    raise RuntimeError('No supported file-opening integration for this editor')


class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *args, **kwargs):
        super().__init__(*args, directory=str(ROOT), **kwargs)

    def send_json(self, value: object, status: int = 200) -> None:
        encoded = json.dumps(value).encode('utf-8')
        self.send_response(status)
        self.send_header('Content-Type', 'application/json; charset=utf-8')
        self.send_header('Cache-Control', 'no-store')
        self.send_header('Content-Length', str(len(encoded)))
        self.end_headers()
        self.wfile.write(encoded)

    def translate_path(self, path: str) -> str:
        """Serve the existing staged Blockbench runtime, without copying it."""
        requested = urlparse(path).path
        if requested == "/blockbench" or requested.startswith("/blockbench/"):
            relative = requested.removeprefix("/blockbench").lstrip("/")
            runtime_root = (self.server.builds / "InteractiveFiction" / "Blockbench" / "Web").resolve()
            destination = (runtime_root / relative).resolve()
            if not destination.is_relative_to(runtime_root):
                raise ValueError("Blockbench asset escapes runtime root")
            return str(destination)
        if requested == "/codeoss" or requested.startswith("/codeoss/"):
            relative = requested.removeprefix("/codeoss").lstrip("/")
            runtime_root = (self.server.builds / "InteractiveFiction" / "CodeOSS" / "Web").resolve()
            destination = (runtime_root / relative).resolve()
            if not destination.is_relative_to(runtime_root):
                raise ValueError("Code-OSS asset escapes runtime root")
            return str(destination)
        return super().translate_path(path)

    def do_GET(self) -> None:
        path = urlparse(self.path)
        if path.path == '/api/editors':
            filename = parse_qs(path.query).get('name', [''])[0]
            extension = Path(filename).suffix.lower()
            editors = [
                {'name': name, 'installed': installed_editor_path(name) is not None}
                for name, extensions in EDITOR_EXTENSIONS.items()
                if extension in extensions and name in APPS
            ]
            return self.send_json({'editors': editors})
        if path.path == '/api/catalog-models':
            return self.send_json({'models': built_in_state(self.server.builds)})
        if path.path == '/api/hf-models':
            return self.send_json({'installed': hf_installed(self.server.builds), 'jobs': dict(HF_DOWNLOADS)})
        if path.path == '/api/models':
            return self.send_json({'models': {key: model_state(self.server.builds, entry) for key, entry in MODELS.items()}})
        if path.path == '/api/apps':
            with LOCK:
                states = {name: dict(JOBS.get(name, {})) for name in APPS}
                installed_platforms = installed_application_states()
            return self.send_json({'apps': list(APPS.values()), 'states': states, 'installedPlatforms': installed_platforms, 'platform': platform.system(), 'architecture': platform.machine()})
        if path.path == '/api/openclipart-svg':
            identifier = parse_qs(path.query).get('id', [''])[0].strip()
            if not identifier:
                return self.send_error(400, 'Missing Openclipart id')
            try:
                payload = search_backend.read_openclipart_svg(self.server.builds, identifier)
            except FileNotFoundError as error:
                return self.send_error(404, str(error))
            except Exception as error:
                return self.send_error(500, str(error))
            self.send_response(200)
            self.send_header('Content-Type', 'image/svg+xml; charset=utf-8')
            self.send_header('Content-Length', str(len(payload)))
            self.send_header('Cache-Control', 'public, max-age=3600')
            self.end_headers()
            self.wfile.write(payload)
            return
        if path.path == '/api/media':
            params = parse_qs(path.query)
            relative = params.get('path', [''])[0].strip()
            if not relative:
                return self.send_error(400, 'Missing media path')
            builds_root = self.server.builds.resolve()
            candidate = (builds_root / relative).resolve()
            try:
                candidate.relative_to(builds_root)
            except ValueError:
                return self.send_error(403, 'Media path outside Builds')
            if not candidate.is_file():
                return self.send_error(404, 'Media file not found')
            content_type = mimetypes.guess_type(candidate.name)[0] or 'application/octet-stream'
            payload = candidate.read_bytes()
            self.send_response(200)
            self.send_header('Content-Type', content_type)
            self.send_header('Content-Length', str(len(payload)))
            self.send_header('Cache-Control', 'public, max-age=3600')
            self.end_headers()
            self.wfile.write(payload)
            return
        if path.path == '/api/database-status':
            return self.send_json({'databases': {name: database_state(self.server.builds, name) for name in DATABASES}})
        if path.path == '/api/search':
            params = parse_qs(path.query)
            query = params.get('q', [''])[0].strip()
            provider = params.get('source', [''])[0].strip().lower()
            try:
                limit = max(1, min(50, int(params.get('limit', ['12'])[0])))
            except ValueError:
                return self.send_json({'error': 'Invalid limit'}, 400)
            if not query:
                return self.send_json({'query': '', 'sources': []})
            requested = (provider,) if provider else search_backend.PROVIDERS
            if any(item not in search_backend.PROVIDERS for item in requested):
                return self.send_json({'error': 'Unknown provider'}, 400)
            sources = []
            for item in requested:
                try:
                    sources.append(search_backend.search_provider(self.server.builds, item, query, limit))
                except Exception as error:
                    sources.append({'provider': item, 'results': [], 'error': str(error)})
            return self.send_json({'query': query, 'sources': sources})
        if path.path == '/codeoss':
            self.send_response(302)
            self.send_header('Location', '/codeoss/out/vs/code/browser/workbench/workbench.html')
            self.end_headers()
            return
        if path.path.startswith('/codeoss/'):
            runtime = self.server.builds / 'InteractiveFiction' / 'CodeOSS' / 'Web' / 'out/vs/code/browser/workbench/workbench.html'
            if not runtime.is_file():
                return self.send_error(503, 'Code-OSS web runtime is not staged')
            return super().do_GET()
        if path.path == '/blockbench':
            self.send_response(302)
            self.send_header('Location', '/blockbench/')
            self.end_headers()
            return
        if path.path.startswith('/blockbench/'):
            runtime = self.server.builds / 'InteractiveFiction' / 'Blockbench' / 'Web' / 'index.html'
            if not runtime.is_file():
                return self.send_error(503, 'Blockbench web runtime is not staged')
            return super().do_GET()
        if path.path == '/':
            self.path = '/index.html'
        elif path.path == '/models':
            self.path = '/Models/index.html'
        elif path.path == '/sources':
            self.path = '/DataSources/index.html'
        elif path.path not in ('/index.html', '/DataSources/index.html', '/DataSources/data_sources.json', '/data_sources.json', '/Models/index.html', '/Models/models.js') and not path.path.startswith('/assets/'):
            return self.send_error(404)
        return super().do_GET()

    def do_POST(self) -> None:
        parsed = urlparse(self.path)
        if parsed.path not in ('/api/install', '/api/launch', '/api/remove', '/api/generate-styles', '/api/install-database', '/api/edit-asset', '/api/download-model', '/api/remove-model', '/api/hf-inspect', '/api/hf-download', '/api/hf-remove', '/api/catalog-install', '/api/catalog-remove'):
            return self.send_json({'error': 'Unknown action'}, 404)
        try:
            origin = self.headers.get('Origin')
            if origin:
                origin_url = urlparse(origin)
                if origin_url.hostname not in ('127.0.0.1', 'localhost', '::1') or origin_url.port != self.server.server_port:
                    return self.send_json({'error': 'Cross-origin writes are forbidden'}, 403)
            length = int(self.headers.get('Content-Length', '0'))
            if parsed.path == '/api/edit-asset':
                # Binary upload from the local Forge editor, not a remote URL.
                # Never accept client-supplied filesystem paths.
                name = self.headers.get('X-CinterForge-Editor', '')
                filename = Path(self.headers.get('X-CinterForge-Filename', 'asset')).name
                filename = re.sub(r'[^a-zA-Z0-9._-]', '_', filename)
                extension = Path(filename).suffix.lower()
                if name not in APPS or extension not in EDITOR_EXTENSIONS.get(name, set()):
                    return self.send_json({'error': 'Editor does not support this format'}, 400)
                if not installed_editor_path(name):
                    return self.send_json({'error': 'Editor is not installed'}, 409)
                if not 0 < length <= 100_000_000:
                    return self.send_json({'error': 'Asset size outside allowed range'}, 413)
                destination = STORAGE / 'EditSessions' / str(int(time.time() * 1000))
                destination.mkdir(parents=True, exist_ok=False)
                target = destination / filename
                with target.open('wb') as output:
                    remaining = length
                    while remaining:
                        chunk = self.rfile.read(min(1024 * 1024, remaining))
                        if not chunk:
                            raise IOError('Incomplete asset upload')
                        output.write(chunk)
                        remaining -= len(chunk)
                launch_editor_with_asset(name, target)
                return self.send_json({'ok': True, 'staged': str(target)})
            if length > 4096 or length < 0:
                raise ValueError('Invalid body size')
            body = json.loads(self.rfile.read(length)) if length else {}
            if parsed.path in ('/api/catalog-install', '/api/catalog-remove'):
                identifier = str(body.get('id') or '')
                if identifier not in {item['ID'] for item in built_in_catalog()}:
                    return self.send_json({'error': 'Unknown catalog model'}, 400)
                if parsed.path == '/api/catalog-install':
                    try:
                        install_built_in(self.server.builds, identifier)
                    except (ValueError, OSError, zipfile.BadZipFile) as error:
                        return self.send_json({'error': str(error)}, 400)
                else:
                    folder = built_in_install_root() / identifier
                    if folder.exists():
                        shutil.rmtree(folder)
                return self.send_json({'ok': True})
            if parsed.path in ('/api/hf-inspect', '/api/hf-download', '/api/hf-remove'):
                kind = str(body.get('kind') or '')
                repository_id = str(body.get('repo_id') or '').strip()
                folder = hf_manifest_path(self.server.builds, kind, repository_id)
                job_key = kind + ':' + repository_id
                if parsed.path == '/api/hf-remove':
                    if HF_DOWNLOADS.get(job_key) == 'downloading':
                        return self.send_json({'error': 'Download still in progress'}, 409)
                    if not folder.is_dir():
                        return self.send_json({'error': 'Model is not installed'}, 404)
                    shutil.rmtree(folder)
                    HF_DOWNLOADS.pop(job_key, None)
                    return self.send_json({'ok': True})
                info = hf_repository_info(repository_id)
                files = [entry.get('rfilename', '') for entry in info.get('siblings', [])]
                is_adapter = 'adapter_config.json' in files
                if kind.endswith('-lora') and not is_adapter:
                    return self.send_json({'error': 'Repository does not contain adapter_config.json'}, 400)
                if not kind.endswith('-lora') and is_adapter:
                    return self.send_json({'error': 'This is an adapter; use the LoRA cell'}, 400)
                base_model = (info.get('cardData') or {}).get('base_model') or ''
                if is_adapter:
                    adapter_url = 'https://huggingface.co/' + repository_id + '/resolve/' + info['sha'] + '/adapter_config.json'
                    with urlopen(Request(adapter_url, headers={'User-Agent': 'CinterForge/1.0'}), timeout=30) as response:
                        base_model = json.load(response).get('base_model_name_or_path', '')
                    if not base_model:
                        return self.send_json({'error': 'LoRA does not declare a required base model'}, 400)
                plan = selection_module.inspect(repository_id, info.get('sha'))
                if parsed.path == '/api/hf-inspect':
                    return self.send_json({'sha': plan['sha'], 'pipeline_tag': info.get('pipeline_tag'),
                                           'base_model': base_model, 'files': plan['files'],
                                           'format': plan['format'], 'bytes': plan['bytes']})
                if HF_DOWNLOADS.get(job_key) == 'downloading':
                    return self.send_json({'error': 'Download already in progress'}, 409)
                if folder.exists():
                    return self.send_json({'error': 'Already installed'}, 409)
                HF_DOWNLOADS[job_key] = 'downloading'
                threading.Thread(target=hf_download_job, args=(self.server.builds, kind, repository_id, plan), daemon=True).start()
                return self.send_json({'ok': True}, 202)
            if parsed.path in ('/api/download-model', '/api/remove-model'):
                identifier = str(body.get('id') or '')
                if identifier not in MODELS:
                    return self.send_json({'error': 'Unknown model'}, 400)
                entry = MODELS[identifier]
                if MODEL_JOBS.get(identifier) == 'downloading':
                    return self.send_json({'error': 'Model download in progress'}, 409)
                if parsed.path == '/api/download-model':
                    MODEL_JOBS[identifier] = 'downloading'
                    threading.Thread(target=download_model_job, args=(self.server.builds, entry), daemon=True).start()
                    return self.send_json({'ok': True}, 202)
                target = model_module.model_destination(self.server.builds / 'Models', entry)
                target.unlink(missing_ok=True)
                (target.parent / 'download.json').unlink(missing_ok=True)
                MODEL_JOBS.pop(identifier, None)
                return self.send_json({'ok': True})
            if parsed.path == '/api/install-database':
                provider = str(body.get('provider') or '').strip().lower()
                if provider not in DATABASES:
                    return self.send_json({'error': 'Unknown database provider'}, 400)
                return self.send_json({'ok': True, 'database': install_database(self.server, provider)})
            if parsed.path == '/api/generate-styles':
                from CFStyleGenerator.generate_cf_styles import generate, validate
                style = json.loads((ROOT/'CFStyleGenerator'/'CFStyle.json').read_text())
                validate(style)
                report = generate(style, STYLES)
                return self.send_json({'report': report})
            name = body.get('name')
            if name not in APPS:
                return self.send_json({'error': 'Unknown application'}, 400)
            if parsed.path == '/api/install':
                try:
                    requested_platform = target_platform_key(body.get('platform') or ('macOS' if platform.system() == 'Darwin' else 'Windows' if platform.system() == 'Windows' else 'Linux'))
                except ValueError as error:
                    return self.send_json({'error': str(error)}, 400)
                with LOCK:
                    if JOBS.get(name, {}).get('phase') in ('downloading', 'installing', 'awaiting-browser-download'):
                        return self.send_json({'error': 'Installation already running'}, 409)
                    JOBS[name] = {'phase': 'queued', 'targetPlatform': requested_platform}
                threading.Thread(target=run_install, args=(name, requested_platform), daemon=True).start()
                return self.send_json({'ok': True, 'name': name}, 202)
            if parsed.path == '/api/remove':
                with LOCK:
                    state = dict(JOBS.get(name, {}))
                    if state.get('phase') in ('queued', 'downloading', 'installing', 'awaiting-browser-download'):
                        return self.send_json({'error': 'Wait for the current installation to finish before removing the app'}, 409)
                    path_text = state.get('installedPath')
                    if not path_text:
                        return self.send_json({'error': 'No verified local installation is recorded'}, 409)
                    installed = Path(path_text).resolve()
                    app_folder = (STORAGE / target_platform_key(state.get('targetPlatform', 'macOS' if platform.system() == 'Darwin' else 'Windows' if platform.system() == 'Windows' else 'Linux')) / name).resolve()
                    if installed == app_folder or not installed.is_relative_to(app_folder):
                        return self.send_json({'error': 'Recorded install path is outside the managed app folder'}, 400)
                    if installed.exists():
                        if installed.is_dir():
                            shutil.rmtree(installed)
                        else:
                            installed.unlink()
                    JOBS[name] = {'phase': 'not installed', 'message': 'Application removed from the managed Installed folder.'}
                    snapshot = dict(JOBS[name])
                    (app_folder / 'state.json').write_text(json.dumps(snapshot, indent=2) + '\n')
                return self.send_json({'ok': True, 'name': name, 'state': snapshot})
            launch(name)
            return self.send_json({'ok': True, 'name': name})
        except Exception as error:
            return self.send_json({'error': str(error)}, 400)


def main() -> None:
    parser = argparse.ArgumentParser()
    parser.add_argument('--host', default='127.0.0.1')
    parser.add_argument('--port', type=int, default=8090)
    parser.add_argument('--builds', type=Path, default=ROOT)
    parser.add_argument('--repo-root', type=Path)
    parser.add_argument('--cloudflare-config', type=Path, default=Path.home() / 'cfdev' / 'config.json')
    args = parser.parse_args()
    if args.host not in ('127.0.0.1', 'localhost', '::1'):
        parser.error('Installer server must bind to loopback only')
    STORAGE.mkdir(parents=True, exist_ok=True)
    for name in APPS:
        host_platform = 'macOS' if platform.system() == 'Darwin' else 'Windows' if platform.system() == 'Windows' else 'Linux'
        state = STORAGE / host_platform / name / 'state.json'
        if state.exists():
            try:
                JOBS[name] = json.loads(state.read_text())
                # Migration preserves original state bytes for SHA-256 verification.
                # Resolve the former Builds absolute path against permanent storage
                # only when its exact managed Applications suffix exists locally.
                old_path = JOBS[name].get('installedPath')
                if JOBS[name].get('phase') == 'installed' and isinstance(old_path, str):
                    parts = Path(old_path).parts
                    if name in parts:
                        marker = len(parts) - 1 - list(reversed(parts)).index(name)
                        suffix = parts[marker + 1:]
                        if suffix and suffix[0] == 'Applications':
                            relocated = STORAGE.joinpath(host_platform, name, *suffix)
                            if relocated.exists():
                                JOBS[name]['installedPath'] = str(relocated)
                if JOBS[name].get('phase') in ('queued', 'downloading', 'installing', 'awaiting-browser-download'):
                    JOBS[name]['phase'] = 'interrupted'
            except (ValueError, OSError):
                pass
    server = ThreadingHTTPServer((args.host, args.port), Handler)
    server.builds = args.builds.expanduser().resolve()
    server.repo_root = (args.repo_root or server.builds.parent).expanduser().resolve()
    server.cloudflare_config = args.cloudflare_config.expanduser().resolve()
    for app_name in ('Blender', 'Natron', 'Tenacity'):
        entry = APPS.get(app_name, {})
        links = entry.get('links', {}) if isinstance(entry, dict) else {}
        platform_key = 'macos' if platform.system() == 'Darwin' else 'windows' if platform.system() == 'Windows' else ''
        print(
            f'[CreativeSuite] catalog name={app_name!r} mode={entry.get("downloadMode", "direct")!r} '
            f'url={links.get(platform_key, "")}',
            flush=True,
        )
    print(f'Creative Suite: http://{args.host}:{args.port}/')
    print(f'Data Sources:  http://{args.host}:{args.port}/sources')
    try:
        server.serve_forever()
    except KeyboardInterrupt:
        pass
    finally:
        server.server_close()


if __name__ == '__main__':
    main()
