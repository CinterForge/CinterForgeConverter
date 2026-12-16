---
title: "Terrain Atelier"
---

# Terrain Atelier

**A real-time voxel landscape generator and editor for Minecraft worlds.** This living guide records the product direction, engineering architecture, format research, and delivery plan. The companion app is in `studio/`.

The editor is designed around a canonical, edition-neutral terrain document. Height, biome, material, water, and future object placement remain distinct layers, then export adapters translate them to edition and target-specific formats.

## Project sections

- [Product and interaction design](product-and-interaction/)
- [Architecture and performance](architecture/)
- [Minecraft formats and constraints](minecraft-compatibility/)
- [Work plan and decisions](work-plan/)

## Current state

The app is an early interactive vertical slice: paint a height field, sculpt it with basic brushes, and inspect linked map, perspective, front, and side views. Minecraft world export, biome/material painting, undo history, custom brush authoring, and production-scale chunking are planned work.
