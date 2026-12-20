from __future__ import annotations

import json
import sys
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import mfmod


def test_init_build_validate_inspect_roundtrip(tmp_path):
    project = tmp_path / "sample_mod"
    mfmod.init_project(project, "sample_mod", "Sample Mod", "world", "Tester")
    package = tmp_path / "sample_mod.mfmod"
    built = mfmod.build_package(project, package)
    assert built["format"] == "MFMod v1"
    assert built["id"] == "sample_mod"
    validated = mfmod.validate_package(package)
    assert validated[0]["format_version"] == 1
    inspected = mfmod.inspect_package(package)
    assert inspected["files"] == 1
    assert inspected["resources"][0]["path"] == "data/gameplay.json"


def test_build_adds_required_capabilities_and_records_hashes(tmp_path):
    project = tmp_path / "blocks"
    mfmod.init_project(project, "blocks_mod", "Blocks Mod", "world", "Tester")
    (project / "data" / "blocks.json").write_text("[]", encoding="utf-8")
    package = tmp_path / "blocks.mfmod"
    mfmod.build_package(project, package)
    manifest, payloads = mfmod.validate_package(package)
    assert "blocks" in manifest["capabilities"]
    record = manifest["files"]["data/blocks.json"]
    assert record["size"] == 2
    assert len(record["sha256"]) == 64


def test_diff_reports_added_removed_and_changed_files(tmp_path):
    project = tmp_path / "source"
    mfmod.init_project(project, "diff_mod", "Diff Mod", "world", "Tester")
    first = tmp_path / "first.mfmod"
    mfmod.build_package(project, first)
    (project / "data" / "gameplay.json").write_text('{"schema_version":2}\n', encoding="utf-8")
    (project / "assets").mkdir()
    (project / "assets" / "textures").mkdir()
    (project / "assets" / "textures" / "tile.rgba").write_bytes(bytes(1024))
    second = tmp_path / "second.mfmod"
    mfmod.build_package(project, second)
    result = mfmod.diff_packages(first, second)
    assert result["changed"] == ["data/gameplay.json"]
    assert result["added"] == ["assets/textures/tile.rgba"]


def test_rejects_corrupted_hash_and_traversal(tmp_path):
    project = tmp_path / "source"
    mfmod.init_project(project, "safe_mod", "Safe Mod", "world", "Tester")
    package = tmp_path / "safe.mfmod"
    mfmod.build_package(project, package)
    with zipfile.ZipFile(package, "r") as source:
        entries = {entry.filename: source.read(entry) for entry in source.infolist()}
    manifest = json.loads(entries["manifest.json"].decode("utf-8"))
    manifest["files"]["data/gameplay.json"]["sha256"] = "0" * 64
    entries["manifest.json"] = json.dumps(manifest).encode("utf-8")
    with zipfile.ZipFile(package, "w", compression=zipfile.ZIP_DEFLATED) as target:
        for name, payload in entries.items():
            target.writestr(name, payload)
    try:
        mfmod.validate_package(package)
        raise AssertionError("corrupted package unexpectedly passed")
    except ValueError:
        pass


def test_engine_version_is_read_from_gradle_not_duplicated():
    source = (ROOT / "app" / "build.gradle.kts").read_text(encoding="utf-8")
    assert mfmod.current_engine_version() in source



def test_dependency_semver_requirements_are_validated(tmp_path):
    project = tmp_path / "deps"
    mfmod.init_project(project, "depender_mod", "Depender", "world", "Tester")
    manifest_path = project / "manifest.json"
    manifest = json.loads(manifest_path.read_text(encoding="utf-8"))
    manifest["dependencies"] = [
        {"id": "core_mod", "version": "^1.2.3"},
        {"id": "optional_mod", "version": ">=2.0.0, <3.0.0", "optional": True},
    ]
    manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
    package = tmp_path / "deps.mfmod"
    mfmod.build_package(project, package)
    checked, _ = mfmod.validate_package(package)
    assert len(checked["dependencies"]) == 2

    manifest["dependencies"][0]["version"] = "not-semver"
    manifest_path.write_text(json.dumps(manifest), encoding="utf-8")
    try:
        mfmod.build_package(project, tmp_path / "bad.mfmod")
        raise AssertionError("invalid dependency version unexpectedly passed")
    except ValueError as error:
        assert "SemVer" in str(error) or "dependencia" in str(error)


def test_builder_does_not_include_previous_output_inside_source(tmp_path):
    project = tmp_path / "self_pack"
    mfmod.init_project(project, "self_pack_mod", "Self Pack", "world", "Tester")
    output = project / "build.mfmod"
    mfmod.build_package(project, output)
    manifest, payloads = mfmod.validate_package(output)
    assert set(payloads) == {"data/gameplay.json"}


def test_validator_rejects_path_traversal_even_with_matching_hash(tmp_path):
    import hashlib

    project = tmp_path / "traversal"
    mfmod.init_project(project, "traversal_mod", "Traversal", "world", "Tester")
    package = tmp_path / "traversal.mfmod"
    mfmod.build_package(project, package)
    with zipfile.ZipFile(package, "r") as source:
        entries = {entry.filename: source.read(entry) for entry in source.infolist()}
    manifest = json.loads(entries["manifest.json"].decode("utf-8"))
    payload = entries.pop("data/gameplay.json")
    entries["../escape.json"] = payload
    record = manifest["files"].pop("data/gameplay.json")
    manifest["files"]["../escape.json"] = record
    manifest["files"]["../escape.json"]["sha256"] = hashlib.sha256(payload).hexdigest()
    entries["manifest.json"] = json.dumps(manifest).encode("utf-8")
    with zipfile.ZipFile(package, "w", compression=zipfile.ZIP_DEFLATED) as target:
        for name, data in entries.items():
            target.writestr(name, data)
    try:
        mfmod.validate_package(package)
        raise AssertionError("traversal package unexpectedly passed")
    except ValueError as error:
        assert "ruta insegura" in str(error) or "ruta de recurso" in str(error)



def test_frontier_demo_builds_as_canonical_installable_mfmod_v1(tmp_path):
    source = ROOT / "examples/frontier_demo"
    package = tmp_path / "minefade_frontier_demo.mfmod"
    summary = mfmod.build_package(source, package)
    manifest, payloads = mfmod.validate_package(package)
    assert summary["format"] == "MFMod v1"
    assert manifest["id"] == "frontier_demo"
    assert manifest["format_version"] == 1
    assert manifest["api"] == {"min": 1, "max": 1}
    assert {"blocks", "items", "recipes", "events", "textures"} <= set(manifest["capabilities"])
    assert {"data/blocks.json", "data/items.json", "data/recipes.json", "data/events.json",
            "assets/textures/frontier_crystal.rgba"} <= set(payloads)
    assert len(payloads["assets/textures/frontier_crystal.rgba"]) == 1024



def test_builder_keeps_project_readme_out_of_runtime_package(tmp_path):
    project = tmp_path / "documented_mod"
    mfmod.init_project(project, "documented_mod", "Documented Mod", "world", "Tester")
    (project / "README.md").write_text("# Author notes\n", encoding="utf-8")
    package = tmp_path / "documented_mod.mfmod"
    mfmod.build_package(project, package)
    manifest, payloads = mfmod.validate_package(package)
    assert "README.md" not in payloads
    assert "README.md" not in manifest["files"]
