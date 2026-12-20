from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_native_content_registry_uses_rust_dependency_order():
    registry = (ROOT / "app/src/main/cpp/mods/ModContentRegistry.cpp").read_text(encoding="utf-8")
    assert '#include "minefade_core.h"' in registry
    assert "minefade_mod_resolve_v1" in registry
    assert "packages = std::move(orderedPackages)" in registry
    assert "Rust resolver has already validated full SemVer requirements" in registry


def test_phase3_rust_content_registry_is_exposed_through_native_abi():
    core = (ROOT / "rust-core/src/lib.rs").read_text(encoding="utf-8")
    registry = (ROOT / "rust-core/src/mod_content.rs").read_text(encoding="utf-8")
    header = (ROOT / "rust-core/include/minefade_core.h").read_text(encoding="utf-8")
    jni = (ROOT / "app/src/main/cpp/mods/ModPackageJNI.cpp").read_text(encoding="utf-8")
    bridge = (ROOT / "app/src/main/java/com/minefade/nativeengine/NativeBridge.java").read_text(encoding="utf-8")
    cmake = (ROOT / "app/src/main/cpp/CMakeLists.txt").read_text(encoding="utf-8")
    manager = (ROOT / "app/src/main/java/com/minefade/nativeengine/ModManager.java").read_text(encoding="utf-8")

    assert "mod mod_content;" in core
    assert "minefade_mod_validate_content_v1" in core
    assert "validate_content" in registry
    assert "valid_namespaced_id" in registry
    assert "rejects_duplicate_ids_bad_namespace_and_missing_local_references" in registry
    assert "minefade_mod_validate_content_v1" in header
    assert "nativeValidateModContent" in jni
    assert "nativeValidateModContent" in bridge
    assert "rust-core/src/mod_content.rs" in cmake
    assert "NativeBridge.nativeValidateModContent" in manager


def test_phase3_block_break_events_are_data_only_and_runtime_dispatched():
    core = (ROOT / "rust-core/src/mod_content.rs").read_text(encoding="utf-8")
    package = (ROOT / "rust-core/src/mod_package.rs").read_text(encoding="utf-8")
    registry = (ROOT / "app/src/main/cpp/mods/ModContentRegistry.cpp").read_text(encoding="utf-8")
    registry_h = (ROOT / "app/src/main/cpp/mods/ModContentRegistry.h").read_text(encoding="utf-8")
    engine = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
    manager = (ROOT / "app/src/main/java/com/minefade/nativeengine/ModManager.java").read_text(encoding="utf-8")

    assert '"events"' in core and 'Some("block.break")' in core
    assert 'Some("drop_item")' in core and "validates_safe_block_break_event_actions" in core
    assert '"data/events.json" => Some("events")' in package
    assert "BlockBreakEvents(BlockId block)" in registry_h
    assert 'eventName != "block.break"' in registry
    assert 'GetString(action, "type") != "drop_item"' in registry
    assert "BlockBreakEvents(brokenType)" in engine
    assert '{"events", "data/events.json"}' in manager



def test_mfmod_v1_gameplay_settings_are_rust_validated_and_consumed_by_native_registry():
    rust = (ROOT / "rust-core/src/mod_content.rs").read_text(encoding="utf-8")
    registry = (ROOT / "app/src/main/cpp/mods/ModContentRegistry.cpp").read_text(encoding="utf-8")
    registry_h = (ROOT / "app/src/main/cpp/mods/ModContentRegistry.h").read_text(encoding="utf-8")
    manager = (ROOT / "app/src/main/java/com/minefade/nativeengine/ModManager.java").read_text(encoding="utf-8")
    assert '"gameplay"' in rust
    assert "fn validate_gameplay" in rust
    assert "NUMBER_BOUNDS" in rust and "INTEGER_BOUNDS" in rust
    assert "data/gameplay.json" in registry
    assert "ModGameplaySettings" in registry_h
    assert "GameplaySettings()" in registry_h
    assert 'content.put("gameplay", new JSONObject' in manager
