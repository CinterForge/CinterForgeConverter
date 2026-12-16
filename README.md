# CinterForge Converter

**Plan checkpoint: December 16, 2026 (Drop 83 delivered; Drop 84 unfinished).** The target contracts below supersede conflicting older design text. They are not release certification. Current native evidence: Terminal compiled on macOS; Stories published; Plugins built, staged and tested before R2 publication failed; Assets sync conflict, UCReg separation, end-to-end Plugins publication and installed Terminal launch remain open. Do not publish or expose unfinished features as available.

### Integrated WebApp and Converter (target and current gap)

`cinterforge_website` owns the combined Hugo lifecycle (`./Cinter setup/build/stage/test/all web` as separate commands), consuming CinterForgeWebApp. Converter owns Conversion Queue and Asset Search; the current frontend producer is `./CC build web` from Converter. The standard `./Cinter` Converter lifecycle and automatic WebApp consumption are planned, not delivered: current tests explicitly exclude the Converter vendor artifact and sibling build. Plugins invokes only Converter `setup-databases`, `databases`, `test-databases`; it does not build the frontend or native engine. Restore integration and acceptance before exposing the workspace. Target loopback Converter service: 20340, shared RuntimeEnv, native job/progress/cancel/error plumbing. Voxel owns Assets Report, Blockify, Assets commands and Terrain Atelier. Reuse local pinned Babylon, not CDN copies. Converter must consume independently installed provider indexes rather than bundle a unified search DB. Legacy CreativeSuite output paths and native packaging still need migration. No installed app writes into developer Builds.

### Prepared indexes, models and Installer Cards

Plugins drives Converter's nine provider index producers (PD12M, Objaverse, Polyhaven, Openclipart, Heroicons, Lucide, Kenney, Incompetech, Mixamo) and their tests. Publish the prepared SQLite files independently, with verified version, size and hash records, subject to rights review. A single Installer Card identifies each provider and its prepared index; no second Card or embedded index. Mixamo indexes repository metadata only, with pinned asset references; never publish or bulk-acquire FBX/GLB assets for indexing. Selected source assets are acquired directly on demand. Cinter ships its existing Pleias Q4 brain for immediate offline use. Forge's AI Control Plugin manages catalog-driven creative models (Mitsua Diffusion One, Depth Anything V2, RealESRGAN, RemBG and future models) using shared install/uninstall/update/verify infrastructure and direct anonymous source acquisition. Do not distribute Forge weights through Cloudflare. No standalone Mitsua installer artwork required. Maintain local model acquisition acceptance; no interactive sign-in or fabricated products. Prepared-index publication is implemented in delivered Drops 81–82 but live acceptance and end-user installer dispatch remain open.

CinterForge Converter is the Conversion Queue and Asset Search product, with a native command-line conversion backend. The existing checkout still contains Blockify implementation pending Voxel integration. The source repository also contains the authored CraftMaster Minecraft format handlers.

## Source ownership

| Capability | Authoritative owner |
|---|---|
| Media Encoder, conversion jobs, local API, macOS WebKit host | CinterForgeConverter |
| Blockify voxelization and preview | Voxel product; existing implementation in `web/ifplayer/blockify/` (JavaScript / Babylon.js) pending integration |
| FFmpeg, ImageMagick, Assimp conversion | `src/Converter.cpp` invoking locally staged native tools |
| CraftMaster Java world parsing, map rendering, Bedrock writing | `CraftMaster/` authored source; linking and runtime acceptance are independent |
| Asset search interface and read-only search API | `web/DataSources/`, `ConverterAPI.py` |
| Provider index production | Converter builders invoked by Plugins; nine independent prepared SQLite indexes |
| Registry, model acquisition, Pack construction and publication | CinterForgePlugins; Converter supplies source catalog and Pack authoring drafts |
| Commercial enablement, installation and application launch | Terminal/WebApp shared runtime; CFOS legacy scope separate |

The earlier `csRuntime/server.py` combined unrelated concerns. It is **not** included in this repository. The recovered UI consists of `CreativeSuite/MediaEncoder/index.html` and `app.js`, `CreativeSuite/DataSources/index.html`, and `CreativeSuite/formats.html`; their APIs are now Converter-local. The legacy Creative Suite installer UI, install/remove/launch handlers and style generator belong with CinterForgeOS.

## Existing local runtime (development only; target integration above)

`ConverterLocalServer.py` runs on `127.0.0.1` only and serves the staged HTML/CSS/JavaScript plus the existing `ConverterAPI.py` WSGI conversion queue. The API invokes the `Converter` executable and writes jobs under the designated sibling `Builds` directory; it has no OS installer, model acquisition, or arbitrary shell endpoint. Host checks reject requests using foreign DNS names and write requests from cross-origin pages.

Example for an already staged browser and native build:

```bash
cd CinterForgeConverter
./CC setup web
./CC build web
python3 ConverterLocalServer.py \
  --frontend ../Builds/CreativeSuite/Built/cfconverter/web/2026/frontend \
  --builds ../Builds \
  --cli ../Builds/CreativeSuite/Built/cfconverter/mac/2026/Output/Converter
```

If developing without the native executable, omit `--cli` to inspect the UI, engine status and search. Actual conversion jobs will remain unavailable until the CLI is present. `setup web` downloads only version-pinned Babylon.js assets into the shared `Builds/Dependencies/Babylon` tree. Generated artifacts never belong in this source repository.

The local pages are:

- `/` — Converter navigation
- `/MediaEncoder/` — recovered FFmpeg/ImageMagick/Assimp queue UI
- `/Blockify/` — original JavaScript voxelization with Babylon.js rendering
- `/DataSources/` — read-only asset search interface
- `/formats.html` — local native conversion format inventory
- `/pack-reviews` — regenerate and open per-Pack Babylon thumbnail/3D review galleries from actual authoring drafts

All media conversion API routes are under `/creative-suite/media-encoder/api/*`. The search API consumes one prepared, read-only SQLite database at `Builds/Databases/ConverterSearch/converter_search.db`, generated by **Converter Setup** from its nine provider indexes under `Builds/Databases`. Setup reuses valid indexes without network access; `--acquire-providers` explicitly permits missing-provider acquisition, and `--prepared-only` requires already-built indexes. The selected `--target-mib` ZIP budget is enforced before replacing the last accepted catalog. Search and conversion requests never acquire provider datasets at runtime.

Asset Search carries a chosen 3D result's provider/ID/license/creator/source URL into Blockify. Provider viewer pages are not direct 3D downloads: an author must acquire a licensed GLB/GLTF from the provider and choose the local file. The Media Encoder also exposes a GLB preset through Assimp when that exporter is actually available, then opens the completed GLB job in Blockify. Blockify uses the existing `CIFBlockify.VoxelizeBlockifyScene` JavaScript engine and can export both a standalone `.blockify.json` and a *non-publishable* Pack authoring draft ZIP via the localhost API.

The draft ZIP contains `pack.json`, `Blockify/base.blockify.json`, `Source/provenance.json`, `source-manifest.json` with integrity hashes, and an optional `Preview/preview.png`. The source draft is stored under `Builds/Intermediates/Packs/ConverterImports`. Its `cards` list is empty and `publishable` is false until **Plugins** builds, stages, and tests the corresponding real cards/Pack. This is not a Collection-installable Pack or a mechanism to evade rights review.

## Existing Assets gallery implementation — Voxel product ownership

The complete IF/Converter editable asset library is `../Builds/Assets/`. The
shared spreadsheet and Pack artwork are `../Builds/Assets/ContentPacks/`.
Converter owns `api/asset_gallery.py`, the only `AssetGallery.html` generator.
From the sibling workspace run `./CC gallery` (or `./CC gallery --builds /path/to/Builds`)
to refresh `Builds/Assets/AssetGallery.html` from the authoritative
`*/CINTERASST*/manifest.json` representations. It provides searchable asset
thumbs with Solid/Block Babylon.js preview. The old IF `asset-migration-gallery`
command delegates to this same Converter implementation; it no longer embeds
its own template. The generator reads but never rewrites source manifests,
models, or thumbnails. It uses verified pinned Babylon assets from
`Builds/Dependencies/Babylon/<version>` when installed, otherwise the historic
CDN-based viewer remains an explicit online-only fallback.

The separate themed Pack page generation (`asset-migration-pack-galleries`) and
`.mcaddon` assembly remain existing IF compatibility operations pending their
separate ownership cutover; do not confuse these pages with AssetGallery.html.

## Content Pack projects — single asset and spreadsheet

Kevin can author one asset interactively through Search/Media Encoder/Blockify,
or prepare many assets with the existing `AssetMigration.csv` batch spreadsheet.
The shared editable project data lives at **`../Builds/Assets/ContentPacks/`**:

- `assets/AssetMigration.csv` — asset names, source paths, Pack destinations,
  format and Blockify resolution per row. A resolution of zero means the
  original animated/solid representation must be preserved, not voxelized.
- `<Pack Name>/banner.png` and `<Pack Name>/thumbnail.png` — artwork for the
  generated Pack review pages.

The Blockify page has two entry points using the **same** authored JavaScript
`CIFBlockify.VoxelizeBlockifyScene` implementation:

1. **One asset:** select a local GLB/GLTF or send a completed Media Encoder GLB
   to Blockify, preview it, then export Blockify JSON or an authoring draft ZIP.
2. **CSV batch:** choose **Load spreadsheet** to read the project from
   `Builds/Assets/ContentPacks/assets/AssetMigration.csv`, or explicitly import
   a UTF-8 CSV exported from a spreadsheet. Imports validate all rows before
   atomic replacement and preserve a content-addressed backup of the previous
   sheet. Choose a Pack or All Packs and **Process available assets**. Missing
   models are skipped and reported, never fabricated; each successful model
   produces a separate immutable draft ZIP under
   `Builds/Intermediates/Packs/ConverterImports`. Stop is honored between rows.
   Resolution `0` bypasses voxelization and preserves the original GLB with
   integrity evidence. A resolution-zero GLTF with external dependencies must
   first be converted to GLB. Other supported resolutions use JS Blockify.

`./CC gallery --packs --builds ../Builds` (or the `/pack-reviews` link in the
local UI) generates `Builds/Assets/PackReviews/index.html` and one review page
per Pack with the project's authored artwork, Babylon Solid/Block viewer, and
thumbnails from real drafts. Gallery generation verifies draft ZIP hashes and
preserves the previous generated gallery if validation fails. It uses verified
pinned Babylon resources when present, otherwise an explicitly online CDN
fallback. This review site does **not** publish Packs and never modifies the
source spreadsheet or models. The legacy IF `MCAddons` gallery and finished
`.mcaddon` assembly are separate compatibility paths, not delegated to a
sibling repository's source tree.

## Legacy native search packaging — outstanding migration

Converter Setup builds a complete nine-provider SQLite FTS5 catalog from prepared
indexes under `Builds/Databases`. Its **separate compressed search ZIP** may be
up to **2048 MiB (2 GiB)**; the database's installed/uncompressed size is not
subject to that ZIP budget. This is a limit on the search artifact, **not** a
promise that the entire compressed application will fit within 2 GiB.

The macOS Stage copies the complete **uncompressed**
`converter_search.db` into
`CinterForgeConverter.app/Contents/Resources/Databases/ConverterSearch/`.
The installed application's API opens that exact SQLite file in read-only mode;
missing or invalid bundled search data is fatal in a release, never silently
replaced by `Builds/Databases` or fetched from Cloudflare. Only the finished app
archive is compressed for distribution. Runtime jobs and authored Pack drafts
stay in `Builds` for development or in the designated user's `steamapps` tree
for installed use. A Finder-launched release needs no external Builds directory.

Mac Setup detects an existing ImageMagick SDK even if the shell PATH omits
Homebrew, including the usual Apple Silicon and Intel prefixes and
`brew --prefix imagemagick`. Those binaries are **developer inputs only**:
portable release still needs pinned and closure-verified FFmpeg, FFprobe,
ImageMagick, Assimp, and a bundled Python runtime. Setup does not silently
install unpinned software into Homebrew, because release dependencies must
be reproducible and self-contained.

The local JSON routes are `GET /creative-suite/media-encoder/api/packs/plan`,
`POST .../packs/spreadsheet`, `POST .../packs/solid`, and
`POST .../packs/reviews`. All are bound to the local Converter API; there are
no direct sibling-repository imports or shell calls. Rights review, final
Pack construction, Stage, Test, and Collection installation remain Plugins
responsibilities. These authoring ZIPs are explicitly non-publishable.

## Existing CC build and release lifecycle (not yet standardized)

`./CC setup mac`, `./CC build mac`, `./CC stage mac`, and `./CC test mac` provide the native lifecycle. `./CC all mac` runs the phases in sequence. Build products are staged under `Builds/CreativeSuite` and `Builds/Intermediates`, not the repository. The macOS desktop host uses WebKit and opens a loopback local server. Stage assembles the same macOS `.app` layout expected by Test; read-only search data ships with the app, while jobs and drafts use the Debug Builds root or OS-designated `CINTER_STEAMAPPS_ROOT` installed runtime storage.

**Distribution gates:** The source code alone is not a Kevin-ready distributable. Before distribution, stage pinned, portable FFmpeg/ImageMagick/Assimp binaries and all their dynamic-library dependencies; integrate and test CraftMaster Java-to-Bedrock and map-generation commands; bundle a hash-verified Python runtime closure (`Builds/CreativeSuite/SDKs/cfconverter/mac/PythonRuntime/`) for the local API, or replace the runtime with an accepted native equivalent; provide and verify asset-search inputs if included; compile and test the macOS app on a Mac; and complete required signing/notarization. The partial developer build manifest explicitly reports missing engines and unimplemented native CraftMaster integration. An unsigned or dependency-incomplete ZIP must not be presented as a complete release.

Use `--allow-partial` for **development only**. It cannot certify a Kevin release. Never use the rejected `--profile blockify` native voxelizer; the JavaScript implementation is authoritative.

## Test

```bash
python3 -m unittest discover -s tests -p 'test_converter.py'
```

The tests exercise the local server's Media Encoder, Blockify and search pages, the WSGI routes, prepared search indexes, native CLI compilation on Linux when available, and package integrity. Native macOS build, executable closure, a working Babylon/WebKit viewport, media and Assimp conversions, real provider search, Pack import through Plugins, and Collection use still require a macOS acceptance run. Source-level tests do not certify that final workflow.
