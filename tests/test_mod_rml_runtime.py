#!/usr/bin/env python3
"""Regression checks for sandboxed, dynamically loaded MFMod RML interfaces."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REGISTRY = (ROOT / "app/src/main/cpp/mods/ModContentRegistry.cpp").read_text(encoding="utf-8")
RUNTIME = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
RUNTIME_H = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.h").read_text(encoding="utf-8")
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
APP_GRADLE = (ROOT / "app/build.gradle.kts").read_text(encoding="utf-8")


def test_only_enabled_packages_are_scanned_for_mod_interfaces():
    load = REGISTRY[REGISTRY.index("bool ModContentRegistry::Load("):
                    REGISTRY.index("bool ModContentRegistry::RegisterTexture(")]
    assert "ReadPackageEnabled(root, manifest)" in load
    assert 'ReadEnabled(root / "data" / "gameplay.mfmod")' in REGISTRY
    assert 'canonicalRoot / "assets" / "ui"' in load
    assert 'extension != ".rml"' in load
    assert "entry.symlink_status" in load
    assert "symlink_status(uiRoot" in load
    assert "is_symlink(uiRootStatus)" in load
    assert "fileBytes > 512u * 1024u" in load
    assert "packageDocumentCount < 32u" in load
    assert "uiDocuments_.size() < 128u" in load


def test_rml_file_interface_is_confined_to_canonical_package_roots():
    assert "SetAllowedRoots" in RUNTIME_H
    assert "weakly_canonical" in RUNTIME
    assert "lexically_relative" in RUNTIME
    assert "SetActiveRootForPath" in RUNTIME
    assert "activeRoot_" in RUNTIME
    assert "openFiles_" in RUNTIME
    assert "return 0u;" in RUNTIME
    assert "reinterpret_cast<Rml::FileHandle>" not in RUNTIME
    assert '*relative.begin() == ".."' in RUNTIME
    for extension in ('".rml"', '".rcss"', '".ttf"', '".otf"'):
        assert extension in RUNTIME
    assert "512u * 1024u" in RUNTIME
    assert "8u * 1024u * 1024u" in RUNTIME
    assert 'extension == ".rgba" ? 1024u' in RUNTIME
    assert "ReadRgbaTexture" in RUNTIME
    assert "minefade://mod/" in RUNTIME
    assert "Blocked RmlUi resource outside enabled mod packages" in RUNTIME


def test_custom_documents_require_a_real_close_control_and_release_safely():
    assert 'LoadDocument(path.string())' in RUNTIME
    assert 'GetElementById("minefade-close")' in RUNTIME
    assert "modDocumentClosePending_ = true" in RUNTIME
    assert "FinalizeModDocumentClose();" in RUNTIME
    assert 'activeModDocument_->Close();' in RUNTIME
    assert "SetModUiDocuments" in RUNTIME
    assert "SetModTextureLoader" in RUNTIME
    assert "SetModTextureLoader" in (ROOT / "app/src/main/cpp/ui/RmlUiOpenGLES.h").read_text(encoding="utf-8")
    assert ".endsWith(\".ttf\")" in (ROOT / "app/src/main/java/com/minefade/nativeengine/ModManager.java").read_text(encoding="utf-8")


def test_pause_menu_lists_real_documents_and_engine_checks_indices():
    assert 'id="mod-ui-open"' in RUNTIME
    assert 'class="pause-dim"' in RUNTIME
    assert 'class="pause-shell"' in RUNTIME
    assert 'class="pause-title">Partida en pausa' in RUNTIME
    assert 'class="pause-primary"' in RUNTIME
    assert 'class="pause-exit"' in RUNTIME
    assert '#pause-panel .pause-dim' in RUNTIME
    assert '#pause-panel .pause-columns' in RUNTIME
    for action_id in ("resume", "pause-settings", "mod-ui-open", "save-exit"):
        assert f'id="{action_id}"' in RUNTIME
    assert 'id="mod-ui-list"' in RUNTIME
    assert "mod-ui-empty" in RUNTIME
    assert "width: 36dp; height: 42dp" in RUNTIME
    assert "versionCode = 54" in APP_GRADLE
    assert 'val minefadeVersionName = "1.1.5"' in APP_GRADLE
    assert "versionName = minefadeVersionName" in APP_GRADLE
    assert "-DMINEFADE_ENGINE_VERSION=${minefadeVersionName}" in APP_GRADLE
    assert '"mod-ui-open:" + std::to_string(index)' in RUNTIME
    assert "ModContentRegistry::Instance().UiDocuments()" in ENGINE
    assert 'action.rfind("mod-ui-open:", 0u)' in ENGINE
    assert "index >= documents.size()" in ENGINE
    assert 'id="render-distance-down"' in RUNTIME
    assert 'id="render-distance-up"' in RUNTIME
    assert "Ajustable de 2 a 16 chunks" in RUNTIME
    assert "SetRenderDistanceChunks" in RUNTIME_H
    assert "render-distance-down" in ENGINE and "render-distance-up" in ENGINE
    assert "ui_.OpenModDocument(documents[index].absolutePath)" in ENGINE


if __name__ == "__main__":
    test_only_enabled_packages_are_scanned_for_mod_interfaces()
    test_rml_file_interface_is_confined_to_canonical_package_roots()
    test_custom_documents_require_a_real_close_control_and_release_safely()
    test_pause_menu_lists_real_documents_and_engine_checks_indices()
    print("MFMod RML sandbox regressions passed.")
