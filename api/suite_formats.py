"""Installed converter format inventory, derived from each executable, not a preset shortlist."""
from __future__ import annotations

import re
import shutil
import subprocess
from functools import lru_cache


def _execute(arguments: list[str]) -> str:
    completed = subprocess.run(arguments, capture_output=True, text=True, timeout=25, check=False)
    if completed.returncode != 0:
        raise RuntimeError((completed.stderr or completed.stdout).strip()[:350])
    return completed.stdout


def _ffmpeg():
    binary = shutil.which("ffmpeg")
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


def _magick():
    binary = shutil.which("magick") or shutil.which("identify")
    if not binary:
        return [], "ImageMagick executable not installed"
    command = [binary, "identify", "-list", "format"] if binary.endswith("magick") else [binary, "-list", "format"]
    rows = []
    for line in _execute(command).splitlines():
        match = re.match(r"^\s*([A-Za-z0-9_+.-]+)\*?\s+([rRwW+-]{3})\s+(.+)$", line)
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
        field = re.match(r"^(?:\d+\s*[:.)-]\s*)?(id|exporter id|extension|file extension|ext|description)\s*:\s*(.+)$", line, re.I)
        if field:
            name, value = field.groups()
            name = name.lower()
            if name in {"id", "exporter id"}:
                commit()
                exporter_id, extension, description = value.strip(), "", ""
            elif name in {"extension", "file extension", "ext"}:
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


def _assimp():
    binary = shutil.which("assimp")
    if not binary:
        return _assimp_reference_rows(), "Assimp executable not installed; showing unverified CraftMaster reference formats"
    # Query both directions; inventory() supplies the reference list if either
    # query fails. Never label reference entries as verified read/write support.
    imports = _assimp_import_extensions(_execute([binary, "listext"]))
    exports = _assimp_export_formats(_execute([binary, "listexport"]))
    if not imports:
        raise RuntimeError("Assimp listext returned no import extensions")
    if not exports:
        raise RuntimeError("Assimp listexport returned no parseable exporters")
    rows = []
    for extension in sorted(imports | exports, key=str.casefold):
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


@lru_cache(maxsize=1)
def inventory():
    result = []
    errors = {}
    for engine, loader in (("FFmpeg", _ffmpeg), ("ImageMagick", _magick), ("Assimp", _assimp)):
        try:
            rows, error = loader()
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
