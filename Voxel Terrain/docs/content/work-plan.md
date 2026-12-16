---
title: "Work plan and decisions"
---

# Work plan and decisions

## As designed

- A JavaScript/Hugo web application using Babylon.js for real-time 3D terrain previews.
- Linked multi-view workspace with grayscale height map, perspective, front, and side views.
- One canonical, edition-neutral, layered project model with adapters for Minecraft-specific formats.
- Height sculpting first; biome/material painting next; object/marker layers planned in the schema.
- Performance through typed arrays, dirty-region updates, workers, chunked preview geometry, and adaptive rendering.

## As built — initial vertical slice

- Hugo docs site and Hugo app site scaffolds.
- Interactive heightfield painting with raise/lower, flatten, smooth, blur, sharpen, noise, and erosion controls.
- Babylon perspective toggle between a smooth heightfield and a live voxel-column surface built from integer world-height columns, with matte Clay, Elevation, and Sea / Land display modes; Sea / Land follows the current sea-level setting, marks the shore and water surface, and distinguishes the Y=0 datum.
- Selectable procedural Studio, Side light, Overcast, and Warm lighting rigs; toggleable local vertex AO. HDRI diffuse lighting remains a future enhancement, and explicit edition/version world profiles remain open.
- Four linked visual panes, cardinal/top perspective picker with terrain focus, orthographic All/Ground+/Sea+ framing, sea/land height-map overlay and sea-level slider, below-ground tint/clip modes, ground/sea markers in the height legend, live brush preview, grayscale image import, local project JSON save/open, grayscale image export, and edition-aware Y range presets.
- Fixed 128 × 128 block map at one sample per block (8 × 8 chunks). This is a prototype resolution; map-size controls and chunk-aligned export sizing are not implemented. Heightfield image import rescales into the fixed 128 × 128 grid.
- One shared Babylon.js scene with smooth and voxel-column terrain meshes rendered by perspective, full-terrain front orthographic, and full-terrain side orthographic cameras. Edits update the active preview from canonical samples; hidden Babylon views are suspended in solo/maximized layouts.
- Coordinate alignment now explicitly maps height-map west/east to increasing/decreasing screen X consistently in South-facing Perspective and Front views; the brush cursor uses canvas content coordinates and a projected marker stays visible in Perspective even when the sampled point is hidden behind a ridge.
- The fixed four-pane workspace is height-constrained to the browser viewport so front and side views remain visible without page overflow.

## As planned

### Feature-complete path

1. **Trustworthy terrain editing:** finish multi-position brush/camera validation, editable map dimensions in blocks/chunks, heightfield import framing/resampling controls, reliable undo/history, autosave, and performant large-map editing.
2. **Useful generation:** add reproducible seeded terrain generation with named noise families, fractal octaves, amplitude/frequency, ridged modes, domain warp, masks, and composition controls. The current starter landscape is a fixed procedural formula and the Roughen button is only a local noise brush.
3. **Minecraft authoring:** versioned Java/Bedrock profiles; sea/water and ground rules; biome and surface-block layers; chunk grid and block palette; validation; and real edition-specific world/package export/import. PNG is currently only heightfield interchange.
4. **Voxel depth:** retain the fast heightfield workflow, then add a true density/voxel volume for caves, arches, overhangs, and carve/fill tools. The current “VOXELS” mode extrudes height samples into block columns; it cannot represent those forms.
5. **Production readiness:** worker-based generation/erosion/export, cancellation and progress, chunked geometry, memory/performance budgets, device checks, project schema migration, and in-game round-trip validation.

### Phase 1 — Validate editing model

- Validate brush feel and map-to-perspective/front/side cursor alignment through a range of positions and camera states; validate the four-view layout and below-ground/sea cropping.
- Establish schema, stroke history/undo, image import/export validation, autosave, and keyboard access.

### Phase 2 — Performance foundation

- Move expensive operations to workers; dirty tile updates; profile map sizes and target devices.
- Build Babylon chunked terrain preview and compare merged mesh, thin instance, and heightfield rendering approaches.

### Phase 3 — Minecraft workflows

- Expand grayscale import/export with aspect/crop controls, bit-depth and Y mapping controls, editable block dimensions, and chunk-aligned sizing.
- Research and implement viable Java and Bedrock world/package adapters separately.
- Add biome IDs and surface material/block rules as independent layers with versioned catalogs.

### Phase 4 — Authoring depth

- Full terrain generation with selectable seeded noise families, octave/frequency/amplitude controls, domain warp, and presets; Brush Designer; deterministic noise; falloff and mask channels; presets and sharing.
- Erosion previews, cancelable jobs, parameter history, and repeatable exports.
- Future object/marker layer for trees, props, NPCs, spawners, triggers, and game-IDE workflows.

### Phase 5 — Workspace customization

- Maximize/solo panes, resizable dock layout, saved arrangements, layer panel, and command palette.

## Decisions

| Decision | Reason |
| --- | --- |
| Store normalized 16-bit heights, not an 8-bit grayscale source | Preserves modern vertical ranges and map fidelity. |
| Keep biome/material/object data in independent typed layers | Prevents ambiguous RGB conventions and permits edition adapters. |
| Begin with a heightfield, reserve density/voxel layer API | Keeps common sculpting responsive; leaves a route to caves and overhangs. |
| Treat PNG as interchange, project JSON as source of truth | PNG cannot encode the complete terrain document or export profile. |
| Start with fixed four-pane layout; add docking after validation | Reduces interaction and engineering complexity while preserving solo-view mode. |
