# Rust game-core migration — phase 1

## Scope

This phase establishes Minefade's Rust-owned game core while preserving the
existing C++20/OpenGL ES renderer. Java and Android lifecycle code are not
removed in this phase.

## Migrated areas

- player movement and collision-state updates;
- inventory stack add/check/consume operations;
- dropped-item physics;
- entity movement and animation-pose evaluation;
- environment cycle and lighting direction;
- C ABI contract for C++ integration.

## Remaining work

- migrate world persistence and catalog management;
- migrate LAN discovery and session transport;
- migrate Android UI and lifecycle;
- remove JNI after the platform-native Rust/Android boundary is available;
- compile and verify both Android ABIs on devices.
