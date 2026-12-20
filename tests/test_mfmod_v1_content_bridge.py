#!/usr/bin/env python3
"""Ensure canonical MFMod resource overrides are validated before activation."""
from __future__ import annotations

import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
MANAGER = ROOT / "app/src/main/java/com/minefade/nativeengine/ModManager.java"
RUST_CONTENT = ROOT / "rust-core/src/mod_content.rs"
RUST_PACKAGE = ROOT / "rust-core/src/mod_package.rs"


def test_mod_manager_passes_overrides_to_the_existing_rust_content_validator():
    manager = MANAGER.read_text(encoding="utf-8")
    assert '{"overrides", "data/overrides.json"}' in manager
    assert "NativeBridge.nativeValidateModContent(" in manager
    assert "content.put(category[0]" in manager


def test_rust_content_validator_checks_override_references_and_declared_assets():
    content = RUST_CONTENT.read_text(encoding="utf-8")
    assert "validate_resource_overrides(&root" in content
    assert '"overrides"' in content
    assert "resources.contains(path)" in content


def test_canonical_package_validator_keeps_legacy_capability_and_versions_new_contract():
    package = RUST_PACKAGE.read_text(encoding="utf-8")
    assert '"resource_overrides"' in package
    assert '"data/overrides.json" if m.api.max >= 2 => Some("resource_overrides")' in package
