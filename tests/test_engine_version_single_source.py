#!/usr/bin/env python3
"""Ensure Gradle is the single source for the engine version used by runtime validators."""
from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
GRADLE = (ROOT / "app/build.gradle.kts").read_text(encoding="utf-8")
CMAKE = (ROOT / "app/src/main/cpp/CMakeLists.txt").read_text(encoding="utf-8")
REGISTRY = (ROOT / "app/src/main/cpp/mods/ModContentRegistry.cpp").read_text(encoding="utf-8")
RUST = (ROOT / "rust-core/src/mod_package.rs").read_text(encoding="utf-8")
ABI = (ROOT / "rust-core/src/lib.rs").read_text(encoding="utf-8")
TEST_RUNNER = (ROOT / "tests/run-world-tests.sh").read_text(encoding="utf-8")


def test_gradle_version_is_forwarded_to_android_native_runtime_and_ci():
    match = re.search(r'(?m)^val minefadeVersionName = "([0-9]+\.[0-9]+\.[0-9]+)"$', GRADLE)
    assert match, "Gradle must define one explicit Minefade SemVer"
    assert "versionName = minefadeVersionName" in GRADLE
    assert "MINEFADE_ENGINE_VERSION=" in GRADLE
    assert "MINEFADE_ENGINE_VERSION" in CMAKE
    assert "MINEFADE_ENGINE_VERSION" in REGISTRY
    assert "MINEFADE_ENGINE_VERSION" in TEST_RUNNER
    assert 'Version::parse("1.1.5")' not in RUST
    assert "engine_version: *const u8" in ABI


def test_installed_legacy_verifier_checks_the_supplied_semver():
    assert "verify_installed_v3_package(root: &std::path::Path, engine_version: &str)" in RUST
    assert "Version::parse(engine_version)" in RUST
    assert "Minefade {engine_version}" in RUST
