---
title: "Minecraft formats and constraints"
---

# Minecraft formats and constraints

## Edition-aware, format-neutral core

The editor should not pretend Java and Bedrock share a single import/export contract. Keep one canonical terrain document and provide edition profiles/adapters. Each profile must record edition, game version, dimension, min Y, max Y, and export target. The supported range is data-driven and validated against current game documentation rather than hardcoded into the brush engine.

Heightmap orientation and grayscale convention must be configurable on import/export. Our internal convention is explicit: row 0 is north/back, bottom row is south/front; columns run west to east. Export dialogs preview flips, channel mapping, bit depth, min/max Y, and clipping before writing.

## Block and chunk scale

Minecraft's base terrain unit is one block per integer X/Y/Z coordinate. A chunk is 16 × 16 blocks horizontally and spans the dimension's vertical range; it is a storage/rendering partition, not a larger indivisible terrain unit. Keep the editor's canonical scale in blocks and provide chunk counts as a readable conversion. The current 128 × 128 map therefore covers 8 × 8 chunks at one sample per block. Future map sizes should normally be chosen in multiples of 16 when users want clean chunk-aligned exports; arbitrary block dimensions should remain possible for previews and imported heightfields.

The current Java/Bedrock presets approximate modern Overworld limits: block Y values -64 through 319 (with 320 as the exclusive upper bound). This is version-sensitive; legacy worlds and custom dimensions can differ, so production profiles must store an explicit game version and validated bounds. In Bedrock custom-dimension configuration, the minimum Y and height range have additional multiple-of-16 constraints.

## Texture and material painting

Distinguish terrain surface materials (block choices and layer rules) from block texture assets. A Minecraft block's appearance is supplied through resource-pack assets and identifiers; a terrain paint layer may assign a block/material identifier, but it does not embed the texture set itself. Bedrock resource packs use texture aliases and block/resource definitions; modern Bedrock PBR texture-set maps are a separate concern from terrain heightmaps.

## Biomes

Biome painting is a categorical or weighted ID layer, not a color-coded height channel. Bedrock biome JSON defines biome behavior and properties such as climate, height, surface parameters, generation rules, and tags. Painting a biome layer in this editor will require a supported export path and edition/version validation; it cannot by itself guarantee that generated world chunks use that biome in the intended way.

## Current research references

- [Minecraft Bedrock Creator documentation](https://learn.microsoft.com/en-us/minecraft/creator/)
- [Bedrock world generation overview](https://learn.microsoft.com/en-us/minecraft/creator/documents/world-generation?view=minecraft-bedrock-stable)
- [Bedrock biome JSON overview](https://learn.microsoft.com/en-us/minecraft/creator/documents/biomes/biomeoverview?view=minecraft-bedrock-stable)
- [Bedrock custom biome tutorial](https://learn.microsoft.com/en-us/minecraft/creator/documents/biomes/custombiometutorial?view=minecraft-bedrock-stable)
- [Bedrock Editor terrain tool](https://learn.microsoft.com/en-us/minecraft/creator/documents/bedrockeditor/editorterraintool?view=minecraft-bedrock-stable)
- [Bedrock resource-pack contents](https://learn.microsoft.com/en-us/minecraft/creator/documents/comprehensivepackcontents?view=minecraft-bedrock-stable)
- [Bedrock texture set introduction](https://learn.microsoft.com/en-us/minecraft/creator/reference/content/texturesetsreference/texturesetsconcepts/texturesetsintroduction)
- [Babylon.js WebGPU support](https://doc.babylonjs.com/setup/support/webGPU)
- [Babylon.js WebGPU optimization](https://doc.babylonjs.com/setup/support/webGPU/webGPUOptimization/)
- [Babylon.js instances](https://doc.babylonjs.com/features/featuresDeepDive/mesh/copies/instances)
- [Minecraft Wiki: heightmaps](https://minecraft.wiki/w/Heightmap) (community documentation; useful for Java's in-world heightmap semantics, not a terrain image import spec)

## Findings checked 2026-12-09

Microsoft's current documentation describes Bedrock biomes as JSON definitions with versioned schemas and components, and documents terrain editing modes (flatten, elevation, smooth, roughen) separately from biome assignment. Bedrock resource-pack documentation places block texture lookup in texture aliases/pack assets; PBR texture sets are separate from height maps. Babylon.js documents WebGPU support alongside its WebGL implementation, while warning through its optimization guidance that capabilities need device-aware handling.

There is no official, universal grayscale image format that directly produces a complete Java and Bedrock world. Treat height images as an interchange layer and the layered project file as the durable source of truth.
