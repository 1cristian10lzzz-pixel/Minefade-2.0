from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
WORLD = (ROOT / "app/src/main/cpp/world/VoxelWorld.cpp").read_text(encoding="utf-8")
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
ACTIVITY = (ROOT / "app/src/main/java/com/minefade/nativeengine/MainActivity.java").read_text(encoding="utf-8")
SURFACE = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeSurfaceView.java").read_text(encoding="utf-8")


def test_world_save_flushes_temp_file_before_atomic_replace():
    save = WORLD[WORLD.index("bool VoxelWorld::Save("):WORLD.index("bool VoxelWorld::Load(")]
    assert "#include <fcntl.h>" in WORLD
    assert "#include <unistd.h>" in WORLD
    assert "::open(temp.c_str(), O_RDONLY | O_CLOEXEC)" in save
    assert "::fsync(tempFd)" in save
    assert "::close(tempFd)" in save
    assert "std::filesystem::rename(temp, path, ec);" in save
    assert "::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)" in save
    assert "::fsync(directoryFd)" in save


def test_activity_does_not_silently_discard_native_pause_save_failure():
    pause = ACTIVITY[ACTIVITY.index("protected void onPause()"):ACTIVITY.index("protected void onResume()")]
    resume = ACTIVITY[ACTIVITY.index("protected void onResume()"):ACTIVITY.index("protected void onDestroy()")]
    assert "engineReady && !surfaceView.pauseNativeEngine()" in pause
    assert "saveFailurePending = true;" in pause
    assert "World save was not confirmed during Activity.onPause" in pause
    assert "if (saveFailurePending)" in resume
    assert "No se pudo confirmar el último guardado" in resume


def test_native_pause_waits_for_gl_thread_and_returns_save_result():
    method = SURFACE[SURFACE.index("public boolean pauseNativeEngine()"):
                     SURFACE.index("public boolean captureWorldPreview(")]
    assert "queueEvent(" in method
    assert "NativeBridge.nativePause()" in method
    assert "completed.await(5, TimeUnit.SECONDS)" in method
    assert "if (!saveSucceeded[0])" in method


def test_hud_sidecar_syncs_data_and_directory_before_reporting_success():
    save = ENGINE[ENGINE.index("bool Engine::SaveMinimapPreferences()"):
                  ENGINE.index("void Engine::SetWorldOptions")]
    assert "#include <fcntl.h>" in ENGINE and "#include <unistd.h>" in ENGINE
    assert "::open(temporary.c_str(), O_RDONLY | O_CLOEXEC)" in save
    assert "::fsync(tempFd)" in save
    assert "std::filesystem::rename(temporary, path, error)" in save
    assert "::open(parent.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC)" in save
    assert "::fsync(directoryFd)" in save
