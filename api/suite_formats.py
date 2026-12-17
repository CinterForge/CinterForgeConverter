"""Installed converter format inventory, derived from each executable, not a preset shortlist."""
from __future__ import annotations

import re
import hashlib
import json
import os
import platform
import tempfile
from pathlib import Path
import shutil
import subprocess
from functools import lru_cache


def _execute(arguments: list[str]) -> str:
    completed = subprocess.run(arguments, capture_output=True, text=True, timeout=25, check=False)
    if completed.returncode != 0:
        raise RuntimeError((completed.stderr or completed.stdout).strip()[:350])
    return completed.stdout


def _ffmpeg(binary=None):
    binary = binary or shutil.which("ffmpeg")
    if not binary:
        return [], "FFmpeg executable not installed"
    rows = []
    for line in _execute([binary, "-hide_banner", "-formats"]).splitlines():
        match = re.match(r"^\s*([D ])([E ])\s+([^\s]+)\s+(.+)$", line)
        if not match:
            continue
        readable, writable, names, description = match.groups()
        if readable == " " and writable == " ":
            continue
        for name in names.split(","):
            rows.append({"name": name, "description": description.strip(),
                         "read": readable == "D", "write": writable == "E", "engine": "FFmpeg",
                         "type": _classify(name, description, "FFmpeg")})
    return rows, None


def _magick(binary=None):
    binary = binary or shutil.which("magick") or shutil.which("identify")
    if not binary:
        return [], "ImageMagick executable not installed"
    command = [binary, "identify", "-list", "format"] if Path(binary).stem.lower() == "magick" else [binary, "-list", "format"]
    rows = []
    for line in _execute(command).splitlines():
        match = re.match(r"^\s*([A-Za-z0-9_+.-]+)\*?\s+(?:[A-Za-z0-9_+.-]+\s+)?([rRwW+-]{3})\s+(.+)$", line)
        if not match:
            continue
        name, modes, description = match.groups()
        if not any(letter in modes.lower() for letter in ("r", "w")):
            continue
        rows.append({"name": name, "description": description.strip(), "read": "r" in modes.lower(),
                     "write": "w" in modes.lower(), "engine": "ImageMagick",
                     "type": _classify(name, description, "ImageMagick")})
    return rows, None


def _assimp_import_extensions(output: str) -> set[str]:
    """Read the extensions reported by this build's `assimp listext`."""
    return {name.upper() for name in re.findall(r"\*\.([A-Za-z0-9_.+-]+)", output)}


def _assimp_export_formats(output: str) -> dict[str, str]:
    """Parse exporter IDs and extensions reported by the installed Assimp CLI.

    The CLI prints records in multiple versions, including numbered records
    with separate `id`, `file extension`, and `description` fields.
    """
    exporters: dict[str, str] = {}
    exporter_id = ""
    extension = ""
    description = ""

    def commit() -> None:
        if not extension:
            return
        normalized = extension.lstrip(".*").upper()
        if re.fullmatch(r"[A-Z0-9_+.-]+", normalized):
            label = description or "Assimp exporter"
            if exporter_id:
                label += f" ({exporter_id})"
            exporters[normalized] = label

    for raw_line in output.splitlines():
        line = raw_line.strip()
        if not line:
            continue
        field = re.match(r"^(?:\d+\s*[:.)-]\s*)?(id|exporter id|extension|file[ _-]?extension|ext|description)\s*[:=]\s*(.+)$", line, re.I)
        if field:
            name, value = field.groups()
            name = name.lower()
            if name in {"id", "exporter id"}:
                commit()
                exporter_id, extension, description = value.strip(), "", ""
            elif name != "description":
                extension = value.strip().split()[0]
            else:
                description = value.strip()
            continue
        # Some Assimp builds print a one-line table instead of keyed fields.
        compact = re.match(r"^([A-Za-z][\w+-]*)\s+\*?\.([A-Za-z0-9_+.-]+)\s*(.*)$", line)
        if compact:
            commit()
            exporter_id, extension, description = compact.groups()
            commit()
            exporter_id = extension = description = ""
    commit()
    return exporters


def _assimp_export_info(exporter_id: str, output: str) -> dict[str, str]:
    """Read an individual exporter record, including unlabelled CLI records.

    Assimp exporter IDs and filename extensions are different fields. For
    example, collada is an ID, not the extension. Never substitute the ID or
    a reference format when the executable's response cannot be interpreted.
    """
    keyed = _assimp_export_formats(f"id: {exporter_id}\n{output}")
    if keyed:
        return keyed
    lines = [line.strip() for line in output.splitlines() if line.strip()]
    if len(lines) == 3 and lines[0] == exporter_id:
        # Assimp CLI also emits plain ID, extension and description lines.
        extension = lines[1].lstrip(".*")
        if re.fullmatch(r"[A-Za-z0-9_+.-]+", extension):
            return {extension.upper(): f"{lines[2]} ({exporter_id})"}
        # Accept the description-before-extension ordering only if unambiguous.
        extension = lines[2].lstrip(".*")
        if re.fullmatch(r"[A-Za-z0-9_+.-]+", extension):
            return {extension.upper(): f"{lines[1]} ({exporter_id})"}
    raise RuntimeError(
        f"Assimp exportinfo returned no extension for {exporter_id}; "
        f"actual stdout: {output[:1200]!r}"
    )


# CraftMaster3D::RegisterFormats() import-dialog entries. This is a reference
# catalog, NOT evidence that the installed Assimp build can read or write them.
# Keep the descriptions in sync with CinterSteam/Source/CraftMaster/Assets/CraftMaster3D.cpp.
CRAFTMASTER_3D_FORMATS = (
    ("fbx", "Autodesk"), ("dae", "Collada"), ("kmz", "Google Earth"),
    ("glb", "glTF"), ("gltf", "glTF"), ("blend", "Blender 3D"),
    ("3ds", "3ds Max 3DS"), ("ase", "3ds Max ASE"),
    ("obj", "Wavefront Object"), ("ifc", "Industry Foundation Classes (IFC/Step)"),
    ("zgl", "XGL"), ("xgl", "XGL"), ("ply", "Stanford Polygon Library"),
    ("dxf", "AutoCAD DXF"), ("lwo", "LightWave"),
    ("lws", "LightWave Scene"), ("lxo", "Modo"),
    ("stl", "Stereolithography"), ("x", "DirectX X"),
    ("ac", "AC3D"), ("ms3d", "Milkshape 3D"),
    ("scn", "TrueSpace"), ("xml", "Ogre XML"),
    ("irrmesh", "Irrlicht Mesh"), ("irr", "Irrlicht Scene"),
    ("mdl", "Quake I"), ("md2", "Quake II"),
    ("md3", "Quake III Mesh"), ("pk3", "Quake III Map/BSP"),
    ("mdc", "Return to Castle Wolfenstein"),
    ("md5mesh", "Doom 3 (CraftMaster md5* wildcard)"),
    ("md5anim", "Doom 3 (CraftMaster md5* wildcard)"),
    ("smd", "Valve Model"), ("vta", "Valve Model"),
    ("ogex", "Open Game Engine Exchange"), ("3d", "Unreal"),
    ("b3d", "BlitzBasic 3D"), ("q3d", "Quick3D"),
    ("q3s", "Quick3D"), ("nff", "Neutral File Format"),
    ("nff", "Sense8 WorldToolKit"), ("off", "Object File Format"),
    ("raw", "PovRAY Raw"), ("ter", "Terragen Terrain"),
    ("mdl", "3D GameStudio (3DGS)"),
    ("hmp", "3D GameStudio (3DGS) Terrain"),
    ("ndo", "Izware Nendo"),
)


def _assimp_reference_rows():
    descriptions = {}
    for extension, description in CRAFTMASTER_3D_FORMATS:
        descriptions.setdefault(extension.upper(), []).append(description)
    return [{
        "name": extension,
        "description": " / ".join(labels),
        "read": False,
        "write": False,
        "capability": "Unknown",
        "source": "CraftMaster reference (unverified)",
        "engine": "Assimp",
        "type": "3D / Models",
    } for extension, labels in sorted(descriptions.items())]


def _assimp(binary=None):
    binary = binary or shutil.which("assimp")
    if not binary:
        return _assimp_reference_rows(), "Assimp executable not installed; showing unverified CraftMaster reference formats"
    # Query both directions; inventory() supplies the reference list if either
    # query fails. Never label reference entries as verified read/write support.
    imports = _assimp_import_extensions(_execute([binary, "listext"]))
    export_list = _execute([binary, "listexport"])
    exports = _assimp_export_formats(export_list)
    # Common Assimp CLI builds list exporter IDs rather than extensions.
    # Query each reported ID instead of guessing its file extension.
    ids = [line.strip() for line in export_list.splitlines()
           if re.fullmatch(r"[A-Za-z0-9_+.-]+", line.strip())]
    for exporter_id in ids:
        details = _execute([binary, "exportinfo", exporter_id])
        exports.update(_assimp_export_info(exporter_id, details))
    if not imports:
        raise RuntimeError("Assimp listext returned no import extensions")
    if not exports:
        raise RuntimeError("Assimp listexport returned no parseable exporters")
    rows = []
    for extension in sorted(imports | set(exports), key=str.casefold):
        rows.append({
            "name": extension,
            "description": exports.get(extension, "Installed Assimp importer"),
            "read": extension in imports,
            "write": extension in exports,
            "source": "Installed Assimp executable",
            "engine": "Assimp",
            "type": "3D / Models",
        })
    return rows, None


def _classify(name: str, description: str, engine: str) -> str:
    if engine == "ImageMagick":
        return "Images / Graphics"
    value = f"{name} {description}".lower()
    if any(token in value for token in ("subtitle", "caption", "subrip", "ass/ssa", "webvtt")):
        return "Subtitles / Captions"
    if any(token in value for token in ("image", "picture", "animated png", "jpeg", "png", "gif", "tiff", "webp", "bitmap", "svg", "apng", "mjpeg")):
        return "Images / Graphics"
    if any(token in value for token in ("audio", "sound", "pcm", "mp3", "aac", "flac", "opus", "vorbis", "wav", "aiff", "midi", "ac3", "dts")):
        return "Audio"
    if any(token in value for token in ("video", "movie", "mpeg", "matroska", "avi", "quicktime", "webm", "h264", "hevc", "mov", "mp4")):
        return "Video / Containers"
    return "Other / Data / Containers"


def _inventory(engine_paths):
    result = []
    errors = {}
    for engine, loader in (("FFmpeg", _ffmpeg), ("ImageMagick", _magick), ("Assimp", _assimp)):
        try:
            rows, error = loader(engine_paths.get(engine))
        except (OSError, subprocess.TimeoutExpired, RuntimeError) as exception:
            if engine == "Assimp":
                rows = _assimp_reference_rows()
                error = f"Assimp query failed ({exception}); showing unverified CraftMaster reference formats"
            else:
                rows, error = [], str(exception)
        result.extend(rows)
        if error:
            errors[engine] = error
    return {"formats": result, "errors": errors,
            "counts": {engine: sum(row["engine"] == engine for row in result)
                       for engine in ("FFmpeg", "ImageMagick", "Assimp")},
            "note": "R=read, W=write, RW=both, ?=unknown. Installed executable capabilities are queried dynamically; when Assimp cannot be queried, CraftMaster's reference extensions are shown with unknown capability, not advertised as verified support. FFmpeg format identifiers are not always file extensions."}


@lru_cache(maxsize=1)
def inventory():
    return _inventory({})


PLATFORMS = ("mac", "win", "linux")
ENGINES = {"FFmpeg": "ffmpeg", "ImageMagick": "magick", "Assimp": "assimp"}
CAPS_SCHEMA = "cinterforge.converter.caps.v1"
REFERENCE_SCHEMA = "cinterforge.converter.formats.reference.v2"


def host_platform() -> str:
    host = {"Darwin": "mac", "Linux": "linux", "Windows": "win"}.get(platform.system())
    if host is None:
        raise RuntimeError(f"Unsupported Converter build host: {platform.system()}")
    return host


def caps_path(builds: Path, target: str) -> Path:
    return builds / "CreativeSuite/Built/cfconverter" / target / "2026/caps.json"


def _digest(path: Path) -> str:
    result = hashlib.sha256()
    with path.open("rb") as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b""):
            result.update(block)
    return result.hexdigest()


def _write_json(path: Path, data: dict) -> Path:
    path.parent.mkdir(parents=True, exist_ok=True)
    encoded = json.dumps(data, ensure_ascii=False, sort_keys=True, indent=2) + "\n"
    if path.is_file() and path.read_text(encoding="utf-8") == encoded:
        return path
    with tempfile.NamedTemporaryFile(mode="w", encoding="utf-8", dir=path.parent,
                                     prefix="caps-", suffix=".partial", delete=False) as stream:
        pending = Path(stream.name)
        try:
            stream.write(encoded)
        except BaseException:
            stream.close()
            pending.unlink(missing_ok=True)
            raise
    try:
        pending.replace(path)
    finally:
        pending.unlink(missing_ok=True)
    return path


def cache_reference(builds: Path, target: str, *, allow_partial: bool = False) -> Path:
    """Query the selected platform's actual configured engines on that host.

    The receipt contains only public format metadata and executable identities,
    not local paths. Other platforms' receipts are never modified.
    """
    if target not in PLATFORMS or target != host_platform():
        raise RuntimeError(f"Converter caps for {target} require a matching native host")
    manifest = builds / "CreativeSuite/SDKs/cfconverter" / target / "manifest.json"
    recorded = {}
    if manifest.is_file():
        receipt = json.loads(manifest.read_text(encoding="utf-8"))
        if receipt.get("schema") != "cinterforge.cfconverter.engines.v1" or receipt.get("platform") != target:
            raise RuntimeError(f"Invalid Converter engine receipt: {manifest}")
        recorded = receipt.get("engines", {})
    elif not allow_partial:
        raise RuntimeError(f"Missing native Converter Setup engine receipt: {manifest}")
    paths, identities, missing = {}, {}, []
    for name, key in ENGINES.items():
        explicit = os.environ.get("CFCONVERTER_" + key.upper())
        record = recorded.get(key)
        configured = explicit or (record or {}).get("path")
        if not configured and allow_partial:
            configured = shutil.which(key)
            if not configured and key == "magick":
                configured = shutil.which("identify")
        if not configured:
            missing.append(name)
            continue
        binary = Path(configured)
        if not binary.is_file() or not os.access(binary, os.X_OK):
            raise RuntimeError(f"Configured {name} executable is unavailable: {binary}")
        actual = _digest(binary)
        if record and not explicit and actual != record.get("sha256"):
            raise RuntimeError(f"Converter engine receipt hash mismatch: {binary}")
        paths[name] = str(binary)
        identities[name] = actual
    if missing and not allow_partial:
        raise RuntimeError(f"Missing {target} Converter engines: {', '.join(missing)}")
    data = _inventory(paths)
    for name in ENGINES:
        if name in missing:
            data["errors"][name] = "No configured executable"
        if not data["counts"].get(name):
            data["errors"].setdefault(name, "Engine returned no parseable formats")
    if data["errors"] and not allow_partial:
        raise RuntimeError(f"{target} Converter format query failed: {data['errors']}")
    for engine, error in data["errors"].items():
        print(f"[Converter caps] {target} {engine}: {error}", flush=True)
    # Do not publish fallback reference entries or machine-specific errors.
    verified = [row for row in data["formats"]
                if row["engine"] not in data["errors"] and row["engine"] in identities]
    result = {
        "schema": CAPS_SCHEMA, "platform": target,
        "architecture": platform.machine(), "engine_sha256": identities,
        "complete": not data["errors"], "formats": verified,
        "counts": {name: sum(row["engine"] == name for row in verified) for name in ENGINES},
        "errors": {name: "Format query not verified in this build" for name in data["errors"]},
    }
    destination = _write_json(caps_path(builds, target), result)
    print(f"[Converter caps] {target}: {len(verified)} verified entries -> {destination}", flush=True)
    return destination


def combine_references(builds: Path, *, require_all: bool) -> dict:
    """Aggregate independent platform receipts without probing the web host."""
    inventories = {}
    for target in PLATFORMS:
        path = caps_path(builds, target)
        if not path.is_file():
            if require_all:
                raise RuntimeError(f"Missing {target} Converter caps: {path}; run ./CC build {target} on that platform")
            continue
        data = json.loads(path.read_text(encoding="utf-8"))
        if (data.get("schema") != CAPS_SCHEMA or data.get("platform") != target
                or not isinstance(data.get("formats"), list)
                or not isinstance(data.get("counts"), dict)
                or not isinstance(data.get("errors"), dict)
                or not isinstance(data.get("engine_sha256"), dict)):
            raise RuntimeError(f"Invalid Converter capability receipt: {path}")
        if require_all and (data.get("complete") is not True or data["errors"]
                            or set(data["engine_sha256"]) != set(ENGINES)
                            or any(not data["counts"].get(name) for name in ENGINES)):
            raise RuntimeError(f"Incomplete {target} Converter caps: {path}")
        inventories[target] = data
    return {"schema": REFERENCE_SCHEMA, "platforms": inventories,
            "note": "Build-time engine inventories. Format support depends on the installed engine version and configuration."}
