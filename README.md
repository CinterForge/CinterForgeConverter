# CinterForge Converter (`cfconverter`)

**Public repository:** `CinterForge/CinterForgeConverter`  
**Application key:** `cfconverter`  
**Native executable:** `Converter` (macOS/Linux) or `Converter.exe` (Windows)

This repository owns the Converter browser frontend, one portable, stdlib-only
Python API bridge (`api/converter.py`), the **Converter command-line executable
and platform builds**, and reusable distribution packages.

The Converter is the single user-facing CLI. It integrates conversion engines
and format families, rather than offering separate launchable tools:

- **FFmpeg** — video and audio formats
- **Assimp** — three-dimensional model and scene formats
- **ImageMagick** — image and texture formats
- **CraftMaster** — Minecraft-related world, map and Java/Bedrock format handlers

**Browser Blockify source ownership:** Converter also owns the four Babylon.js
Blockify classes in `web/ifplayer/blockify/`: scene voxelization, rig/animation
conversion, previews, batch migration and Minecraft Add-On export. These are
JavaScript browser algorithms, not a native CLI implementation. The single
CinterForgeWebApp build embeds them under
`creative-suite/media-encoder/ifplayer/blockify/`, and IFPlayer loads them from
that built location. IFPlayer retains its asset-editor UI and terrain renderer as
consumers. Native/headless voxelization remains separate build work; do not
claim it is supported by the Converter executable until it has been ported and
tested.

CraftMaster is **not** an executable. Its existing C++ format implementations
are to be extracted and integrated as a collection of format handlers. Do not
create a `CraftMaster` CLI, binary, or separate native release package.

## Build products

`./CC build web` is invoked by the existing Cinter WebApp build, including
CFOS's Ubuntu Hugo pipeline. It produces:

- `Builds/CreativeSuite/Built/cfconverter/web/2026/` — frontend, format browser,
  Python API bridge, manifest, and source hashes.
- `Builds/CreativeSuite/Zipped/CinterForgeConverter-Web-2026.zip` — independent
  frontend component for the integrated Hugo site and other consumers.
- `Builds/websites/dev/creative-suite/media-encoder/` — the integrated WebApp
  route. There is only **one WebApp to launch** inside CFOS: CinterForgeWebApp.

The platform builds produce and validate the following native binaries:

| Target | Required native build output | Distribution package |
| --- | --- | --- |
| macOS | `Built/cfconverter/mac/2026/Output/Converter` | `CinterForgeConverter-mac-2026.zip` |
| Linux | `Built/cfconverter/linux/2026/Output/Converter` | `CinterForgeConverter-linux-2026.zip` |
| Windows | `Built/cfconverter/win/2026/Output/Converter.exe` | `CinterForgeConverter-win-2026.zip` |

`./CC stage <mac|linux|win>` packages an already
compiled Converter backend **only** if the native platform producer supplies a
matching `build-receipt.json` with `key: cfconverter`, target platform, SHA-256,
and `test_status: passed`. Packaging also rejects scripts or wrong binary formats
presented as native binaries. This is not a substitute for actually compiling
and testing the source; the C++ Converter integration remains build work.

These packages are consumed by CinterForgeSteam/Desktop and CFOS. They must not
contain fake placeholder executables or duplicated backend implementations.

## Portable Python API

The optional `api/converter.py` is one WSGI source file with these local-only routes:

- `GET /creative-suite/media-encoder/api/health`
- `GET /creative-suite/media-encoder/api/jobs`
- `GET /creative-suite/media-encoder/api/formats`
- `POST /creative-suite/media-encoder/api/upload`
- `POST /creative-suite/media-encoder/api/start`
- `POST /creative-suite/media-encoder/api/settings/{job-id}`
- `POST /creative-suite/media-encoder/api/cancel/{job-id}`
- `POST /creative-suite/media-encoder/api/remove/{job-id}`
- `GET /creative-suite/media-encoder/api/download/{job-id}`

The bridge locates the Converter native executable via
`CFCONVERTER_EXECUTABLE` or PATH and passes controlled arguments without shell
execution. The expected CLI protocol is `Converter formats --json` and
`Converter convert <input> <output> --preset <preset> --quality <quality>`;
these are **integration contracts**, not claims that native builds already exist.

Conversion jobs are stored under guest-local
`Builds/CreativeSuite/CFOS/Converter/Jobs` unless explicitly configured.
The API must never be exposed by the public static website or CDN: it is
mounted only inside a trusted local/guest runtime.

## Unified runtime search database

`cfconverter` owns the deployable asset-search database. Run **Converter Setup**
with the prepared provider indexes under the sibling `Builds/Databases` root:

```sh
cd CinterForgeConverter
./CC setup linux --target-mib 1024
```

This reads the existing **PD12M, Objaverse, Poly Haven, Openclipart, Heroicons,
Lucide, Kenney, Incompetech, and Mixamo** SQLite indexes in streaming batches
and builds one SQLite/FTS5 catalog. It does **not** modify, delete, or bundle
original source databases, download training images, or acquire provider assets.
Provider index acquisition itself is a separate producer lifecycle; prepared
index inputs are mandatory for this command. A missing/invalid source causes
Setup to fail instead of silently shipping an incomplete database.

Generated results are all outside source repositories:

- `Builds/Databases/ConverterSearch/converter_search.db` — canonical compact
  runtime SQLite file, complete provider counts, URL prefix table and FTS index.
- `Builds/CreativeSuite/Zipped/CinterForgeConverter-Search-2026.zip` — one
  compressed, hash-manifested search-data release artifact.
- `Builds/Intermediates/cfconverter/search/` — temporary atomic build staging.

Only search metadata is deployed. Original images, training data, ancillary
SQLite indexes and producer caches remain in their existing locations. Provider
URLs are stored as a common host prefix plus URL remainder; Openclipart SVG
previews are compressed in the database so the preview does not require a
separate asset archive. The index excludes Objaverse records that the source
marks as noncommercial. This does **not** establish clearance for other
providers or a particular end use: their upstream licensing still applies.

The native backend ZIP (`./CC stage linux`, or `mac`
or `win`) embeds the completed catalog at
`2026/Databases/ConverterSearch/converter_search.db`. A platform package fails
closed if the search database or manifest is missing, hashes disagree, the
SQLite schema is incomplete, or the search ZIP exceeds **1 GiB**. No
first-launch database download is required. The frontend Web ZIP is a separate
static component and does **not** duplicate this large database into Hugo's
public static assets. The installed local runtime resolves the catalog from
`CFCONVERTER_SEARCH_DB`, guest-local Builds, or the staged platform package.

The portable Converter API exposes local, read-only search:

- `GET /creative-suite/media-encoder/api/search?q=blue&source=pd12m&limit=12`
- `GET /creative-suite/media-encoder/api/search/preview/{rowid}` — sandboxed
  local Openclipart SVG previews.
- The local CinterRuntime forwards the existing `GET /api/search` path to this
  search endpoint for IFPlayer compatibility. **No** search route is enabled on
  the public static corporate site.

The 1 GiB target is a **strict packaging ceiling**, not an achieved measurement.
The entire 14 GiB real source corpus was not available in the test workspace;
run Converter Setup on the machine containing those databases and inspect its
reported SQLite and ZIP sizes. If the ZIP remains above the budget, the builder
keeps the completed local index for measurement but will refuse to produce
native release packages until the deployment format is reduced further.

## Canonical CC lifecycle (Setup → Build → Stage → Test)

From the public `CinterForgeConverter` source repository:

```bash
./CC setup linux
./CC build linux
./CC stage linux
./CC test linux
```

Equivalent `mac` and `win` targets use `build/mac/*.sh` and `build/win/*.ps1`;
Windows can invoke `./CC.ps1` from PowerShell. The integrated Hugo WebApp
uses `./CC build web` to build its frontend independent of host OS.

Every action uses `build/shared/` for common Python implementation and writes
all products to sibling `Builds`. Setup checks for cached source indexes and
runs the existing index producers in the canonical sibling Server if an index
is missing, then creates the single unified Converter database. Existing
index databases are reused, not deleted. Full production Setup also requires
all FFmpeg, FFprobe, ImageMagick and Assimp native engines; pin prebuilt HTTPS
archives and SHA-256 checksums in `build/dependencies.json` (or pass
`--dependencies PATH`). The provided manifest is intentionally empty until
specific licensed, verified binaries are chosen. Developer-only
`--allow-partial` permits testing an incomplete local engine installation,
**not** shipping it.

Build compiles the actual C++ executable through CMake and tests real audio and
image conversions. The build receipt records exactly which engines are usable.
Stage fails closed unless the required prebuilt engine packages are installed,
all search providers have a complete catalog, and the native converter
capabilities are release-ready. In particular, the current CraftMaster C++
handlers have not yet been linked into the native CLI: a successful basic
Build is **not** a complete release. Test rechecks the staged binary and
installed search database against recorded hashes.
