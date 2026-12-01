# Minefade 2.5 — UI refresh and renderer work record

**Branch:** minefade-renderer-ui-2.5-work  
**Base:** main (Minefade Android 2.4.6, versionCode 37)  
**Status:** implementation branch; CI and Android-device acceptance are still required.

## Changes made in this branch

### Mod manager

- Reworked installed-mod cards into a responsive two-column phone / three-column wide-screen grid.
- Increased contrast and card hierarchy with blue/teal surfaces, cyan outlines and gold actions.
- Added the package description to each card and clearer version / activation state.
- Kept the existing real actions: enable/disable, configure, remove, and the dependency-protection message.
- Preserved the existing package manager and .mfmod loading rules; no unsupported mod types are advertised.

### In-game UI

- Added a final RmlUi theme layer for the HUD, minimap, quickbar, inventory, crafting, pause panels, chest, chat and touch controls.
- Uses a more saturated navy/blue/cyan palette with gold selection accents and brighter health/food/XP bars.
- Presentation-only: existing RML element IDs and action callbacks are intentionally unchanged.

## Renderer audit findings carried forward

The current renderer is not a blank slate. The audited 2.4.5/2.4.6 code already includes C++20 + GLES3, per-chunk mesh caching, greedy meshing, immutable snapshots for the low-quality asynchronous path, revision checks, staged opaque/transparent GPU swaps, upload budgets, frustum culling and optional decorative LOD. The current 2.4.5 audit identifies remaining gaps:

1. Partial-face occlusion between different non-cube shapes is not exact. A slab should cover only the corresponding half of a neighboring face, not hide or expose the whole face incorrectly.
2. Meshing still lacks a persistent, deduplicated, cancellable priority scheduler shared across frames. The low-quality path uses a single pending future; balanced/high paths use bounded batches.
3. Transparency sorting falls back to chunk ordering beyond its bounded triangle-sort budget. Intersecting water/glass scenes need targeted tests before an OIT path is enabled.
4. CPU chunk data is retained after leaving view distance. Safe eviction requires transactional region/chunk persistence first.
5. EGL context loss/recreation and GPU-driver behavior still need physical-device validation.

## Language and architecture decision

The current division is deliberate:

- Rust: deterministic gameplay/simulation core and animation evaluation.
- C++20: voxel world adapter, mesh generation, GLES3 renderer and RmlUi GLES backend.
- Java: Android Activity/lifecycle, permissions/storage intents, platform UI, audio, LAN discovery and Android integration.

A blanket Java-to-Rust rewrite would not remove the Android platform boundary: Android lifecycle, document picker, system services and platform UI still need Android bindings. The safe migration target is remaining deterministic gameplay logic, not Android glue. Replacing the GLES backend with Rust or Vulkan is a separate measured project and must not be mixed into a geometry/UI bug-fix release.

## Required validation before calling this finished

- CI: Python tests, Rust tests, native C++ tests, ARM64 and ARMv7 debug APK build and APK signature verification.
- Device tests: install/launch, world load, chunk seams, slab/stair/fence/pane scenes, water/glass intersections, fast movement, block edits, pause/resume and forced EGL recreation.
- UI tests: mod import, search, enable/disable, configure, remove, dependency protection, inventory drag/tap, crafting and touch controls at phone and tablet aspect ratios.
- Capture frame-time p50/p95/p99, memory, upload bytes/time and GPU vendor/renderer/version on the target phone.

No FPS gain or visual stability claim should be published until those measurements are captured on physical Android hardware.
