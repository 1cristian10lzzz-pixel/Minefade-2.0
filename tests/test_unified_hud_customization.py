from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
JAVA = ROOT / "app/src/main/java/com/minefade/nativeengine"
CPP = ROOT / "app/src/main/cpp"


def test_one_persistent_six_group_layout_is_shared_by_both_hud_renderers():
    layout = (JAVA / "HudControlLayout.java").read_text(encoding="utf-8")
    editor = (JAVA / "HudControlLayoutEditor.java").read_text(encoding="utf-8")
    activity = (JAVA / "MainActivity.java").read_text(encoding="utf-8")
    surface = (JAVA / "MinefadeSurfaceView.java").read_text(encoding="utf-8")
    native = (CPP / "engine/Engine.cpp").read_text(encoding="utf-8")
    rml = (CPP / "ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
    for group in ("movement", "jump", "quickbar", "topbar", "minimap", "vitals"):
        assert group in layout.lower()
        assert group in editor.lower()
    assert "HudControlLayout.load" in activity
    assert "HudControlLayout.save" in activity
    assert "setHudControlLayout" in surface
    assert "SetHudControlLayout" in native
    assert "SetHudControlLayout" in rml


def test_in_game_editor_has_save_cancel_reset_and_dragging():
    editor = (JAVA / "HudControlLayoutEditor.java").read_text(encoding="utf-8")
    activity = (JAVA / "MainActivity.java").read_text(encoding="utf-8")
    bridge = (JAVA / "NativeBridge.java").read_text(encoding="utf-8")
    engine = (CPP / "engine/Engine.cpp").read_text(encoding="utf-8")
    runtime = (CPP / "ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
    assert "ACTION_MOVE" in editor
    assert "GUARDAR" in editor
    assert "CANCELAR" in editor
    assert "RESTABLECER" in editor
    assert "showHudLayoutEditor" in activity
    assert "nativeConsumeHudLayoutEditRequest" in bridge
    assert "hud-layout-open" in runtime
    assert "hudLayoutEditRequested_" in engine


def test_safe_rml_placeholder_is_removed_and_android_recovery_is_mutually_exclusive():
    runtime = (CPP / "ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
    header = (CPP / "ui/RmlUiRuntime.h").read_text(encoding="utf-8")
    activity = (JAVA / "MainActivity.java").read_text(encoding="utf-8")
    assert "kFallbackHud" not in runtime
    assert "usingSafeDocument_" not in runtime + header
    assert "if (surfaceView != null && !surfaceView.isNativeHudAvailable())" in activity
    assert "showFallbackTouchControls();" in activity


def test_legacy_control_mode_is_not_a_second_selectable_movement_system():
    activity = (JAVA / "MinefadeSurfaceView.java").read_text(encoding="utf-8")
    runtime = (CPP / "ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
    engine = (CPP / "engine/Engine.cpp").read_text(encoding="utf-8")
    assert "controlMode = 0" not in activity
    assert "(void)mode;" not in runtime
    assert "action >= 6 && action <= 9" in engine
    assert "fallbackMovementButtons_" in engine


def test_custom_layout_values_are_bounded_before_they_reach_the_renderers():
    layout = (JAVA / "HudControlLayout.java").read_text(encoding="utf-8")
    runtime = (CPP / "ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
    assert "Math.max" in layout and "Math.min" in layout
    assert "std::clamp" in runtime
    assert "static_cast<float>(width_) / density_" in runtime
    assert "static_cast<float>(height_) / density_" in runtime


if __name__ == "__main__":
    checks = [value for name, value in globals().items()
              if name.startswith("test_") and callable(value)]
    for check in checks:
        check()
    print(f"Unified HUD checks passed ({len(checks)} checks).")


def test_installed_mfmod_v3_is_reverified_by_rust_before_native_activation():
    rust = (ROOT / "rust-core/src/mod_package.rs").read_text(encoding="utf-8")
    rust_abi = (ROOT / "rust-core/src/lib.rs").read_text(encoding="utf-8")
    header = (ROOT / "rust-core/include/minefade_core.h").read_text(encoding="utf-8")
    registry = (CPP / "mods/ModContentRegistry.cpp").read_text(encoding="utf-8")
    assert "verify_installed_v3_package" in rust
    assert "installed_v3_verifier_accepts_exact_tree_then_rejects_modified_or_extra_files" in rust
    assert "minefade_mod_verify_installed_v3" in rust_abi
    assert "minefade_mod_verify_installed_v3" in header
    start = registry.index("} else if (IsV3Manifest(manifest))")
    end = registry.index("packages.push_back(root);", start) + len("packages.push_back(root);")
    branch = registry[start:end]
    assert "minefade_mod_verify_installed_v3" in branch
    assert branch.index("minefade_mod_verify_installed_v3") < branch.index("packages.push_back(root)")


def test_quickbar_editor_uses_same_reserved_rail_and_inverse_coordinates():
    editor = (JAVA / "HudControlLayoutEditor.java").read_text(encoding="utf-8")
    runtime = (CPP / "ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
    activity = (JAVA / "MainActivity.java").read_text(encoding="utf-8")
    assert "widthDp - 2.0f * 10.0f - 76.0f - 8.0f" in editor
    assert "94.0f + values[group * 2] * range" in editor
    assert "(left / density - 94.0f) / range" in editor
    assert "quickbarLeft = kSafeMarginDp + kVitalsRailDp + kVitalsGapDp" in runtime
    assert "applyFallbackQuickbarGroup" in activity


def test_mfmod_v3_integrity_runs_before_enabled_marker_and_checks_engine_range():
    rust = (ROOT / "rust-core/src/mod_package.rs").read_text(encoding="utf-8")
    registry = (CPP / "mods/ModContentRegistry.cpp").read_text(encoding="utf-8")
    start = registry.index("} else if (IsV3Manifest(manifest))")
    end = registry.index("packages.push_back(root);", start) + len("packages.push_back(root);")
    branch = registry[start:end]
    assert branch.index("minefade_mod_verify_installed_v3") < branch.index("ReadPackageEnabled")
    assert 'Version::parse(engine_version)' in rust
    assert "engine_version: &str" in rust
    assert "current_engine < min_version || current_engine > max_version" in rust
    assert "installed_v3_verifier_rejects_engine_ranges_that_exclude_115" in rust
    assert "installed_v3_verifier_rejects_symlinked_enabled_marker" in rust
