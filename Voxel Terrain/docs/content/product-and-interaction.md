---
title: "Product and interaction design"
---

# Product and interaction design

## Product goal

Create a fast, approachable landscape instrument inspired by Bryce 7.1 PRO's immediate visual feedback, built for voxel terrain and Minecraft authoring. The first release focuses on terrain forms; trees, props, structures, NPC markers, and triggers are reserved as future layer types in the document model.

## Workspace

The default workspace shows four linked panes: height map (upper left), perspective terrain (upper right), front orthographic view (lower right), and side orthographic view (lower left). A vertical-range selector frames the orthographic views to All, Ground +, or Sea +. All shows the terrain columns from the edition's minimum Y up through the highest terrain sample; the other choices crop the view below Y=0 or the current sea level. The two orthographic panes show the shared terrain from their respective directions, not single-row or single-column profile slices. A view can be maximized or hidden, and each Babylon view has its own camera while sharing the same scene and terrain buffers. The grayscale map's top row is north/back, its bottom row is south/front, and columns run west to east. The south-facing Perspective and Front views therefore use the same horizontal direction. Brush coordinate mapping uses the map canvas's inner image area (excluding its border), and the side/front brush previews project directly from shared world X/Z coordinates. The perspective pane has a cardinal/top camera picker and a focus command that centers and frames the terrain bounds.

The Perspective header separates surface display from preview lighting. Clay is a matte form-review surface, Elevation is a height ramp, and Sea / Land uses depth-aware water colors, an earth-to-rock land ramp, and a shoreline keyed to the sea-level Y value. A thin ground datum at Y 0 and (in Sea / Land mode) a translucent one-block sea-level guide band are shared by the perspective and orthographic views, so the references remain visible edge-on. The initial Overworld sea surface is Y 63; the water block immediately below it is Y 62. The sea-level slider can move that reference. The terrain material has no specular highlight.

Preview lighting has Studio, Side light, Overcast, and Warm light presets, plus a toggle for the low-cost local vertex AO. Lighting affects form readability while the display mode continues to communicate elevation and sea/land data. These are procedural light rigs, not HDRI skyboxes; an HDR environment can be added later as a diffuse illumination source while the terrain remains rough and non-reflective.

The height map can import a PNG, JPEG, or WebP grayscale/color image as a 128 × 128 heightfield; black maps to minimum Y and white to maximum Y, with top=north and bottom=south/front. The current display can tint below-ground samples, clip them to transparency, or leave the grayscale values unchanged. Its gradient legend marks ground Y=0 and, when Sea mode is on, the current sea surface. The sea/land overlay keeps the height image visible, tints below-sea samples blue, tints land green, and outlines the shoreline.

The active brush outline previews size, falloff boundary, strength, and circular/square shape. It follows the map pointer, appears at the image center before the first pointer position, and projects to the active solo view. The application cursor is hidden over the paint surface so the brush preview is the only visible pointer mark.

The interface uses a restrained dark workbench, clear tool names, compact status, and progressive disclosure. Core controls remain visible; brush-specific controls, layer settings, and export options reveal when relevant. Docking and snap layouts are a later enhancement, after fixed-pane interaction is validated.

## Editing model

The document stores integer height samples on an X/Z grid. The current fixed map is 128 × 128 blocks, or 8 × 8 Minecraft chunks; one map sample corresponds to one horizontal block column. Height is a normalized unsigned 16-bit value with a project-level Y origin and vertical range; a chosen Minecraft profile maps it to legal world Y coordinates. Image import resamples to the fixed map size. Editing previews may use lower-resolution representations, but export uses canonical samples. A future size control should use block dimensions as the source of truth, offer chunk counts as a convenient multiple-of-16 unit, and treat source image pixels as an import-resolution choice rather than Minecraft world scale.

Height is only one channel. Biome IDs, surface material/block rules, water level, and future object/marker layers are separate typed layers. That enables biome painting without corrupting height values and supports an eventual game-IDE style object marker system.

## Brush system

Available brush actions include raise/lower, flatten to the sampled height, smooth, sharpen, noise/roughen, blur, and a simple erosion pass. Roughen is a local brush operation; a stand-alone terrain generator with named noise algorithms, octave/fractal controls, seed, amplitude, frequency, and domain warp is not implemented yet. Every brush should share a serializable descriptor: shape, radius, falloff curve, strength, spacing, blend mode, target layer, and algorithm parameters. Brush Designer should compose a falloff mask with optional channels for signed height delta, selection/boolean mask, and deterministic noise.

Strokes should be deterministic and undoable. Capture pointer samples, apply one stroke transaction, and store a compact before/after patch or reversible command. Blur, sharpen, and hydraulic/thermal erosion need explicit iteration/radius limits and a preview or cancel path for expensive operations.

## Interaction principles

- Painting the map updates all visible views continuously; camera orbit and panel resizing do not block input.
- Use integer sample coordinates and show the brush footprint, height readout, dimensions, edition profile, and autosave status.
- Provide keyboard undo/redo, cancel current stroke, and accessible equivalents for every pointer operation.
- Keep camera navigation separate from terrain painting; support a temporary navigation modifier and clear cursor state.
- Use progressive rendering: immediate low-cost feedback, then refine without changing the edit result.
