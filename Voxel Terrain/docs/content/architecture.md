---
title: "Architecture and performance"
---

# Architecture and performance

## Proposed system

**Hugo** hosts the documentation and the static web application. The editor should be a modular JavaScript application with ES modules and a canonical project schema. Babylon.js is the 3D renderer; WebGPU is an optional capability path, with WebGL 2 fallback. Renderer choice must not change terrain semantics or saved data.

### Data and jobs

- `TerrainDocument`: dimensions, Y profile, edition/export profile, layer stack, metadata, and schema version.
- `HeightLayer`: canonical typed integer samples, origin, scale, and no-data/selection metadata.
- Typed biome, material, water, mask, and future object/marker layers.
- `BrushDescriptor` and brush registry, separated from UI controls and renderer.
- Worker-based terrain operations; jobs carry document revision IDs and can be cancelled or superseded.
- Babylon scene adapter consumes dirty regions and rebuilds only affected preview chunks.
- Export adapters validate and translate the canonical document to supported target formats.

## Performance strategy

1. Keep canonical editing data in typed arrays; avoid one JavaScript object per voxel.
2. Heightfield editing changes columns, not all solid voxels. The current Babylon preview can display either a smooth heightfield or a voxelized column surface. Each map sample becomes one block-wide column with integer Y; exposed top and cliff faces are rebuilt from the canonical height samples. Height-aware vertex colors add subtle local shading in depressions and directional value differences on voxel faces, creating depth cues without a post-process AO pass or one JavaScript object per voxel.
3. Mark dirty tiles per stroke and update only affected mesh/material buffers. Coalesce pointer events to animation frames.
4. Use workers for erosion, large blurs, imports, and export packing. Use preview resolution/iteration limits for expensive operators.
5. Use Babylon thin instances or merged chunk geometry for repeated voxel/block previews where suitable; benchmark both. Reuse buffers and dispose stale meshes/materials.
   The preview uses a diffuse-only matte material with specular highlights disabled. Procedural Studio, Side light, Overcast, and Warm presets tune hemispheric and directional lights; a toggle enables the inexpensive local vertex AO. Terrain display modes use vertex colors so clay relief, elevation, and sea/land information remain readable without screen-space AO artifacts. A shared Y=0 datum and configurable sea-surface guide are scene references. The renderer uses the modern Overworld range (-64 through 319) and defaults the water surface to Y=63 (water block layer Y=62); edition/version-specific presets still need explicit version profiles.
6. Render the same Babylon scene through several canvases and cameras: south-facing perspective, south-facing front orthographic, and west-facing side orthographic. All views observe one shared terrain mesh and the same buffers; update terrain data once per edit, then render enabled views. These are whole-terrain projections, not row/column profile slices. Orthographic views can frame all model columns, ground-and-above, or sea-and-above. Disable hidden/maximized-away views and use device-pixel ratio caps and adaptive preview quality.
7. Profile representative maps and establish budgets before claiming a performance target.

Babylon.js provides `Engine.registerView(canvas, camera)` for this shared-scene setup. Keep view canvases at matching render resolutions where practical: Babylon notes that different sizes can require a resize for each view. The app should cap render resolution and profile its responsive layout on target devices.

## Terrain representation decision

The canonical editing model is currently a 2.5D heightfield: one normalized integer sample per X/Z column. The fixed prototype map is 128 × 128 blocks (8 × 8 chunks), with one sample per block. The Babylon perspective preview offers a voxel-column view by rounding each column top to an integer world Y and showing exposed block faces, plus a smooth surface view for comparison. This is a live voxelized landscape surface, not yet a full 3D voxel volume; caves, arches, and overhangs require a separate density/voxel layer. Keep a versioned `TerrainLayer` interface so that volumetric editing can coexist with the height layer rather than replacing it. The cavity/wall brush concept can later target that volume layer.

## Delivery risks

- WebGPU support and performance vary by browser/device; preserve WebGL fallback and feature detection.
- Minecraft world/container formats differ by edition, platform, and version. A heightmap PNG is an interchange image, not a complete playable world.
- 8-bit grayscale maps cannot preserve modern vertical ranges accurately. Canonical 16-bit samples are required; image export must clearly document bit depth and scale.
- Erosion and sculpting algorithms can create non-determinism or slow large maps unless seeded, bounded, and worker-based.
- The first app prototype uses an external Babylon.js script for rapid local preview; production should pin a reviewed version and bundle dependencies.
