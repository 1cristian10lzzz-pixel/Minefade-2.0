# Minefade Rust core

The Rust core owns deterministic, portable gameplay calculations:

- normalized player movement and bounded camera rotation;
- player, entity and environment state updates;
- atomic inventory stack operations;
- dropped-item physics;
- player and entity pose evaluation.

C++ remains responsible for the Android-facing OpenGL ES renderer until the
platform integration migration is completed. The Rust API is exported through
a stable C ABI in `include/minefade_core.h`.

## Run local checks

```bash
cd rust-core
cargo test
cargo build --release
```

The Android build cross-compiles this crate for `arm64-v8a` and `armeabi-v7a`
through the existing CMake integration.
