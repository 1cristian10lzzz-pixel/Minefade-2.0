from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_mfmod_v1_install_is_rust_owned_and_transactional():
    package = (ROOT / "rust-core/src/mod_package.rs").read_text(encoding="utf-8")
    header = (ROOT / "rust-core/include/minefade_core.h").read_text(encoding="utf-8")
    jni = (ROOT / "app/src/main/cpp/mods/ModPackageJNI.cpp").read_text(encoding="utf-8")
    bridge = (ROOT / "app/src/main/java/com/minefade/nativeengine/NativeBridge.java").read_text(encoding="utf-8")
    assert "pub fn install_package" in package
    assert "std::fs::rename(&stage, &destination)" in package
    assert "remove_dir_all(&stage)" in package
    assert "minefade_mod_install_v1" in header and "minefade_mod_install_v1" in package
    assert "nativeInstallModPackage" in jni and "nativeInstallModPackage" in bridge


def test_android_import_and_legacy_migration_target_one_canonical_format():
    manager = (ROOT / "app/src/main/java/com/minefade/nativeengine/ModManager.java").read_text(encoding="utf-8")
    assert "importModV1(uri)" in manager
    assert "convertLegacyFlatFile" in manager
    assert "convertLegacyPackageToV1(checkRoot, 2)" in manager
    assert "convertLegacyPackageToV1(checkRoot, 3)" in manager
    assert "migrateInstalledLegacyPackages()" in manager
    assert '"format", "MFMod"' in manager


def test_native_runtime_loads_v1_data_and_uses_shared_enabled_marker():
    registry = (ROOT / "app/src/main/cpp/mods/ModContentRegistry.cpp").read_text(encoding="utf-8")
    engine = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
    assert "IsV1Manifest" in registry
    assert "ReadPackageEnabled" in registry
    assert 'root / ".enabled"' in registry
    assert 'packageRoot / ".enabled"' in engine
    assert "LoadPackage(package" in registry


def test_world_fingerprint_verifies_every_v1_resource():
    manager = (ROOT / "app/src/main/java/com/minefade/nativeengine/ModManager.java").read_text(encoding="utf-8")
    assert 'manifest.optInt("format_version", -1) == 1' in manager
    assert "Un recurso MFMod v1 no coincide con su hash." in manager
    assert "calculateModHash" in manager


def test_native_runtime_revalidates_installed_v1_hashes_before_loading():
    rust = (ROOT / "rust-core/src/mod_package.rs").read_text(encoding="utf-8")
    core = (ROOT / "rust-core/src/lib.rs").read_text(encoding="utf-8")
    header = (ROOT / "rust-core/include/minefade_core.h").read_text(encoding="utf-8")
    registry = (ROOT / "app/src/main/cpp/mods/ModContentRegistry.cpp").read_text(encoding="utf-8")
    assert "verify_installed_package" in rust
    assert "SHA-256 incorrecto en archivo instalado" in rust
    assert "minefade_mod_verify_installed_v1" in core
    assert "minefade_mod_verify_installed_v1" in header
    assert "integrityStatus != 0u" in registry
    assert "MFMod v1 instalado rechazado por integridad" in registry
