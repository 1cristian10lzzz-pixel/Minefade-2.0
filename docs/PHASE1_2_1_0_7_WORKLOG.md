# Minefade 1.0.7 — Phase 1 and 2 engineering worklog

This branch is based on the 1.0.6 release line. It does not introduce a second terrain engine or a second mod loader. The existing world format and the canonical MFMod v1 runtime remain in place.

## Phase 1 — world safety, persistence compatibility, and mod-package integrity

### Implemented in this branch

- Loading an older MFVOX world now keeps all serialized chunks exactly as stored and advances only the generator used for chunks created after the load.
- The save container remains MFVOX004. No terrain-format fork or parallel terrain-generation system was introduced.
- The regression test loads a legacy MFVOX003 world, checks a previously stored block remains identical, creates a new chunk, and checks that the active generator is current.
- Android emulator validation no longer embeds Python heredocs inside the emulator-runner script. Those checks now run as checked-in Python programs.
- The emulator workflow now exercises a real create-world-and-enter-world flow, not only the title screen.
- Release metadata is aligned to 1.0.7 / versionCode 45 on this branch.

### Existing mod support audit

The current architecture already has a single canonical MFMod v1 runtime. MFMod v2/v3 packages are compatibility import formats and are converted to the canonical v1 installed layout; they are not separate runtime loaders.

Current safeguards and capabilities found in the source:

- Rust is the authoritative validator for canonical MFMod v1 ZIP packages and installed package directories.
- ZIP validation checks safe paths, duplicate entries, symlinks, entry/file/archive limits, expanded size, compression ratio, manifest schema, file sizes, and SHA-256 hashes.
- Installed packages are revalidated before native runtime consumption.
- Rust validates namespaced data-only content and cross-references for blocks, items, recipes, entities, biomes, structures, events, resources, and overrides.
- The dependency resolver supports required and optional dependencies, semantic-version ranges, explicit conflicts, load-after constraints, duplicate-ID rejection, deterministic topological ordering, and cycle detection.
- Package installation is staged and validated before the destination is published. Legacy import paths remain compatibility paths.

This is intentionally not a Java class-loader. Arbitrary JAR/DEX/native code is not executed from downloaded mods. That is a safer fit for the Android/Rust architecture and avoids importing Fabric/Forge's unrestricted Java execution model.

### Mod-system improvements still worth implementing without creating a new loader

1. Add non-blocking recommends/suggests diagnostics to the existing v1 manifest and dependency report.
2. Add richer, typed Rust lifecycle/event hooks while preserving the data-only execution boundary.
3. Expand the existing event vocabulary beyond the currently accepted block-break/drop-item action, with strict per-event schemas.
4. Add explicit client/world/server capability scopes and validation before enabling a package.
5. Improve diagnostics to identify the exact dependency chain and conflicting version range, rather than only the first failing edge.
6. Add transactional enable/disable rollback when a package causes registry validation to fail.
7. Add mod compatibility test fixtures for every built-in registry and world-save migration path.

These are extensions to the current MFMod v1 system, not a second support system or a new runtime format.

## Phase 2 — terrain, chunk scheduling, and renderer correctness

### Implemented or already present and covered by regression tests

- Deterministic terrain generation and generator-versioned world metadata.
- Asynchronous chunk generation with duplicate-request suppression and a bounded worker pipeline.
- Chunk mesh caching with revision tracking and dirty-chunk invalidation.
- Greedy opaque meshing and separate transparent geometry.
- Chunk-boundary visibility tests on X and Z axes.
- Partial-block occlusion tests so slabs and other partial shapes do not incorrectly erase full cube faces.
- LOD/frustum and visible-ring boundary tests.
- Asynchronous mesh publication tests.
- Repeated block-edit regression coverage added in this branch: 64 remove/restore cycles at a chunk seam must expose and then remove the correct face every time.
- Legacy world compatibility test added in this branch: old blocks remain intact while future chunks use the current generator.

### Remaining engineering work before Phase 2 can be called fully closed

1. Replace whole-world in-memory chunk loading with region-backed lazy loading and a bounded resident-chunk cache. This is the largest remaining risk for large worlds and low-memory Android devices.
2. Persist modified chunks to region storage before eviction; never discard unsaved edits.
3. Add deterministic crash-recovery tests for interrupted region writes and interrupted world upgrades.
4. Profile generation, meshing, upload, and memory on at least one low-memory ARM device, not only the x86_64 emulator.
5. Validate long-distance exploration, repeated world re-entry, and world saves approaching the current 4096-chunk limit.

The region-store work must preserve the existing MFVOX004 import path and keep all old chunk data. It must not regenerate existing terrain.

## Phase 3 — mod API expansion and multiplayer integration

Phase 3 remains separate from this branch's Phase 1/2 work:

- richer Rust mod lifecycle and event API;
- more content registration types and cross-registry validation;
- deterministic mod compatibility reports and world mod-lock snapshots;
- LAN synchronization of mod-required content and registry hashes;
- recovery when a peer has missing or incompatible mods;
- final release hardening and device matrix.

## Release gate

A branch is not considered ready for distribution until the workflow passes:

- Python regression suite;
- Rust unit tests;
- native C++ world/render tests;
- signed APK verification;
- Android installation;
- title-screen startup;
- actual world creation and entry;
- process-alive and app-scoped crash/ANR checks.

A successful compile alone is not a release pass.
