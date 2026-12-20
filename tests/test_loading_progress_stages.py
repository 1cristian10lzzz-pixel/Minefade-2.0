from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ACTIVITY = (ROOT / "app/src/main/java/com/minefade/nativeengine/MainActivity.java").read_text(encoding="utf-8")
SURFACE = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeSurfaceView.java").read_text(encoding="utf-8")


def test_loading_overlay_uses_determinate_progress_not_spinner():
    method = ACTIVITY[ACTIVITY.index("private void showLoading("):ACTIVITY.index("private void updateLoadingProgress(")]
    assert "setIndeterminate(false)" in method
    assert "setMax(3)" in method
    assert "new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal)" in method


def test_loading_progress_is_reported_by_completed_engine_stages():
    assert "onEngineProgress(String stage, int completed, int total)" in SURFACE
    assert 'notifyProgress("Recursos y atlas cargados", 1, 3)' in SURFACE
    assert 'notifyProgress("Opciones del mundo y controles preparados", 2, 3)' in SURFACE
    assert 'notifyProgress("Motor nativo y renderizador iniciados", 3, 3)' in SURFACE
    assert "updateLoadingProgress(stage, completed, total)" in ACTIVITY


def test_loading_progress_does_not_fake_completion_before_native_init():
    ready = SURFACE.index('notifyProgress("Motor nativo y renderizador iniciados", 3, 3)')
    native_ready = SURFACE.index("if (nativeReady) {", ready - 800)
    assert native_ready < ready
