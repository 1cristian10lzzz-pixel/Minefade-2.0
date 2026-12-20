#!/usr/bin/env sh
set -eu

ROOT="$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)"
MINEFADE_ENGINE_VERSION="$(grep '^val minefadeVersionName = ' "$ROOT/app/build.gradle.kts" | cut -d '"' -f 2)"
if [ -z "$MINEFADE_ENGINE_VERSION" ]; then
  echo "Could not resolve Minefade version from app/build.gradle.kts." >&2
  exit 1
fi
BIN="${TMPDIR:-/tmp}/minefade-world-smoke-tests"
RUST_TARGET_DIR="${TMPDIR:-/tmp}/minefade-rust-target"
RUST_LIB="$RUST_TARGET_DIR/release/libminefade_core.a"
FRONTIER_PACKAGE="${TMPDIR:-/tmp}/minefade-frontier-demo.mfmod"
FRONTIER_ROOT="${TMPDIR:-/tmp}/minefade-frontier-demo-mods"

command -v cargo >/dev/null 2>&1 || {
  echo "Rust stable toolchain (cargo) is required for Minefade core tests." >&2
  exit 1
}

echo "[0/4] Compiling and validating MAES sheep resource"
python3 "$ROOT/tools/mfmodelc.py"

echo "[0/5] Building and preparing the canonical Frontier Demo mod"
rm -rf "$FRONTIER_ROOT" "$FRONTIER_PACKAGE"
mkdir -p "$FRONTIER_ROOT/frontier_demo"
python3 "$ROOT/tools/mfmod.py" build "$ROOT/examples/frontier_demo" --output "$FRONTIER_PACKAGE"
python3 - "$FRONTIER_PACKAGE" "$FRONTIER_ROOT/frontier_demo" <<'PY'
import pathlib
import sys
import zipfile

package = pathlib.Path(sys.argv[1])
destination = pathlib.Path(sys.argv[2])
with zipfile.ZipFile(package, "r") as archive:
    archive.extractall(destination)
(destination / ".enabled").write_text("true\n", encoding="utf-8")
PY

echo "[1/3] Running Rust simulation and animation unit tests"
CARGO_TARGET_DIR="$RUST_TARGET_DIR" cargo test --manifest-path "$ROOT/rust-core/Cargo.toml"

echo "[2/3] Building Rust core static library for C++ integration tests"
CARGO_TARGET_DIR="$RUST_TARGET_DIR" cargo build --manifest-path "$ROOT/rust-core/Cargo.toml" --release
test -s "$RUST_LIB"

echo "[3/3] Running native C++ world, player and catalog regression tests"
c++ -std=c++20 -O2 -Wall -Wextra -Wpedantic -Wconversion -Wshadow \
  -DMINEFADE_ENGINE_VERSION="\"$MINEFADE_ENGINE_VERSION\"" \
  -I "$ROOT/rust-core/include" \
  "$ROOT/tests/WorldSmokeTests.cpp" \
  "$ROOT/app/src/main/cpp/world/VoxelWorld.cpp" \
  "$ROOT/app/src/main/cpp/blocks/BlockRegistry.cpp" \
  "$ROOT/app/src/main/cpp/game/Player.cpp" \
  "$ROOT/app/src/main/cpp/entity/ModelLoader.cpp" \
  "$ROOT/app/src/main/cpp/entity/ModelValidator.cpp" \
  "$ROOT/app/src/main/cpp/entity/EntityDefinition.cpp" \
  "$ROOT/app/src/main/cpp/entity/LegacyModelAdapter.cpp" \
  "$ROOT/app/src/main/cpp/entity/Skeleton.cpp" \
  "$ROOT/app/src/main/cpp/entity/AnimationController.cpp" \
  "$ROOT/app/src/main/cpp/entity/EntityVisualSystem.cpp" \
  "$ROOT/app/src/main/cpp/mods/JsonLite.cpp" \
  "$ROOT/app/src/main/cpp/mods/ModContentRegistry.cpp" \
  "$RUST_LIB" -ldl -lpthread -lm \
  -o "$BIN"
MINEFADE_FRONTIER_DEMO_ROOT="$FRONTIER_ROOT" "$BIN"
rm -f "$BIN"
rm -rf "$FRONTIER_ROOT" "$FRONTIER_PACKAGE"

echo "All Minefade Rust/C++ regression tests passed."
