from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
JAVA = ROOT / "app/src/main/java/com/minefade/nativeengine"
MAIN = (JAVA / "MainActivity.java").read_text(encoding="utf-8")
SURFACE = (JAVA / "MinefadeSurfaceView.java").read_text(encoding="utf-8")
BREADCRUMBS = (JAVA / "CrashDiagnostics.java").read_text(encoding="utf-8")
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
SMOKE = (ROOT / "tests/emulator_world_entry_smoke.py").read_text(encoding="utf-8")
WORKFLOW = (ROOT / ".github/workflows/android-apk.yml").read_text(encoding="utf-8")


def test_native_crash_report_includes_persistent_stage_timeline():
    assert "CrashDiagnostics.report(this)" in MAIN
    assert "----- ETAPAS INTERNAS DE MINEFADE -----" in MAIN
    assert "commit()" in BREADCRUMBS
    assert "last_stage" in BREADCRUMBS
    assert "MAX_TRAIL_CHARS" in BREADCRUMBS


def test_gl_and_world_entry_stages_are_recorded_without_per_frame_disk_writes():
    for stage in (
        "GL_SURFACE_CREATED",
        "ASSET_LOADING_BEGIN",
        "NATIVE_INIT_BEGIN",
        "NATIVE_INIT_SUCCESS",
        "GL_SURFACE_RESIZED",
        "FIRST_NATIVE_FRAME_BEGIN",
        "FIRST_NATIVE_FRAME_SUCCESS",
        "NATIVE_INIT_EXCEPTION",
        "NATIVE_RENDER_EXCEPTION",
    ):
        assert stage in SURFACE
    assert "WORLD_START_REQUESTED" in MAIN
    assert "WORLD_ENTRY_READY" in MAIN
    assert "WORLD_ENTRY_ERROR" in MAIN


def test_shader_compile_and_link_diagnostics_identify_variant_and_stage():
    for marker in (
        "Shader compile begin stage=",
        "Shader compile success stage=",
        "World shader program link begin",
        "World shader program link success",
        "World shader variant=primary begin",
        "World shader variant=fallback begin",
    ):
        assert marker in ENGINE


def test_emulator_failure_artifact_keeps_ui_tree_and_screenshot():
    assert "emulator-world-entry-ui.xml" in SMOKE
    assert "emulator-world-entry-screen.png" in SMOKE
    assert "Visible labels:" in SMOKE
    assert "path: dist/emulator-*" in WORKFLOW
