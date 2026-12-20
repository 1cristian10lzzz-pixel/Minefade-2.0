from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_mfmod_v1_is_owned_by_rust_and_exposed_through_jni():
    core = (ROOT / "rust-core/src/lib.rs").read_text(encoding="utf-8")
    package = (ROOT / "rust-core/src/mod_package.rs").read_text(encoding="utf-8")
    registry = (ROOT / "rust-core/src/mod_registry.rs").read_text(encoding="utf-8")
    header = (ROOT / "rust-core/include/minefade_core.h").read_text(encoding="utf-8")
    bridge = (ROOT / "app/src/main/java/com/minefade/nativeengine/NativeBridge.java").read_text(encoding="utf-8")
    jni = (ROOT / "app/src/main/cpp/mods/ModPackageJNI.cpp").read_text(encoding="utf-8")
    cmake = (ROOT / "app/src/main/cpp/CMakeLists.txt").read_text(encoding="utf-8")

    assert "mod mod_package;" in core and "mod mod_registry;" in core
    assert 'm.format != "MFMod" || m.format_version != 1' in package
    assert "minefade_mod_validate_v1" in package and "minefade_mod_resolve_v1" in registry
    assert "minefade_mod_has_dependency_v1" in registry
    assert "MINEFADE_CORE_ABI_VERSION 5u" in header
    assert "minefade_mod_validate_v1" in header and "minefade_mod_resolve_v1" in header
    assert "nativeValidateModPackage" in bridge and "nativeResolveModLoadOrder" in bridge
    assert "nativeModDependsOn" in bridge
    assert "minefade_mod_validate_v1" in jni and "minefade_mod_resolve_v1" in jni
    assert "minefade_mod_has_dependency_v1" in jni
    assert "mods/ModPackageJNI.cpp" in cmake
    assert "rust-core/src/mod_package.rs" in cmake
    assert "rust-core/src/mod_registry.rs" in cmake


def test_java_mod_manager_delegates_dependency_validation_to_rust():
    manager = (ROOT / "app/src/main/java/com/minefade/nativeengine/ModManager.java").read_text(encoding="utf-8")
    method = manager[manager.index("private String dependencyError"):
                     manager.index("private boolean dependsOn")]
    assert "NativeBridge.nativeResolveModLoadOrder" in method
    depends = manager[manager.index("private boolean dependsOn"):manager.index("public synchronized String dependencyReport")]
    assert "NativeBridge.nativeModDependsOn" in depends
    assert "VersionReq" not in method
    registry = (ROOT / "rust-core/src/mod_registry.rs").read_text(encoding="utf-8")
    assert "resolve_load_order" in registry and "ciclo" in registry



def test_gameplay_json_is_a_declared_mfmod_v1_capability():
    package = (ROOT / "rust-core/src/mod_package.rs").read_text(encoding="utf-8")
    tool = (ROOT / "tools/mfmod.py").read_text(encoding="utf-8")
    content = (ROOT / "rust-core/src/mod_content.rs").read_text(encoding="utf-8")
    assert '"gameplay"' in package
    assert '"data/gameplay.json" => Some("gameplay")' in package
    assert '"data/gameplay.json": "gameplay"' in tool
    assert 'fn validate_gameplay' in content
    assert 'INTEGER_BOUNDS' in content and 'NUMBER_BOUNDS' in content
