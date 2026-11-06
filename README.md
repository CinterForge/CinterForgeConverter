# CinterForge Converter

CinterForge Converter is a macOS-first conversion application combining the original Creative Suite Media Encoder HTML/JavaScript interface, the existing Babylon.js Blockify engine, and local asset search with a native command-line conversion backend. The source repository also contains the authored CraftMaster Minecraft format handlers.

## Source ownership

| Capability | Authoritative owner |
|---|---|
| Media Encoder, conversion jobs, local API, macOS WebKit host | CinterForgeConverter |
| Blockify voxelization and preview | `web/ifplayer/blockify/` (JavaScript / Babylon.js) |
| FFmpeg, ImageMagick, Assimp conversion | `src/Converter.cpp` invoking locally staged native tools |
| CraftMaster Java world parsing, map rendering, Bedrock writing | `CraftMaster/` authored source; linking and runtime acceptance are independent |
| Asset search interface and read-only search API | `web/DataSources/`, `ConverterAPI.py` |
| Registry/index generation and model acquisition | CinterForgePlugins; Converter consumes approved prepared databases |
| Creative Suite installation, app launch, branding integration and native lifecycle | **CinterForgeOS** — not Converter |

The earlier `csRuntime/server.py` combined unrelated concerns. It is **not** included in this repository. The recovered UI consists of `CreativeSuite/MediaEncoder/index.html` and `app.js`, `CreativeSuite/DataSources/index.html`, and `CreativeSuite/formats.html`; their APIs are now Converter-local. The legacy Creative Suite installer UI, install/remove/launch handlers and style generator belong with CinterForgeOS.

## Local runtime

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

All media conversion API routes are under `/creative-suite/media-encoder/api/*`. The search API consumes a prepared, read-only SQLite database at `Builds/Databases/ConverterSearch/converter_search.db`, generated from the Plugins-owned provider indexes. It does not download new datasets.

## Build and release lifecycle

`./CC setup mac`, `./CC build mac`, `./CC stage mac`, and `./CC test mac` provide the native lifecycle. `./CC all mac` runs the phases in sequence. Build products are staged under `Builds/CreativeSuite` and `Builds/Intermediates`, not the repository. The macOS desktop host uses WebKit and opens a loopback local server.

**Distribution gates:** The source code alone is not a Kevin-ready distributable. Before distribution, stage pinned, portable FFmpeg/ImageMagick/Assimp binaries and all their dynamic-library dependencies; integrate and test CraftMaster Java-to-Bedrock and map-generation commands; bundle a redistributable Python runtime for the local API, or replace the runtime with an accepted native equivalent; provide and verify asset-search inputs if included; compile and test the macOS app on a Mac; and complete required signing/notarization. The partial developer build manifest explicitly reports missing engines and unimplemented native CraftMaster integration. An unsigned or dependency-incomplete ZIP must not be presented as a complete release.

Use `--allow-partial` for **development only**. It cannot certify a Kevin release. Never use the rejected `--profile blockify` native voxelizer; the JavaScript implementation is authoritative.

## Test

```bash
python3 -m unittest discover -s tests -p 'test_converter.py'
```

The tests exercise the local server's Media Encoder, Blockify and search pages, the WSGI routes, prepared search indexes, native CLI compilation on Linux when available, and package integrity. Native macOS build and UI interaction must be tested on HOPE-DEV with Xcode / WebKit.
