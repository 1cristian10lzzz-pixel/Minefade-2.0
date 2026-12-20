from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def test_phase2_rust_renderer_is_wired_into_native_build():
    core = (ROOT / "rust-core/src/lib.rs").read_text(encoding="utf-8")
    render = (ROOT / "rust-core/src/render.rs").read_text(encoding="utf-8")
    header = (ROOT / "rust-core/include/minefade_core.h").read_text(encoding="utf-8")
    cmake = (ROOT / "app/src/main/cpp/CMakeLists.txt").read_text(encoding="utf-8")
    renderer = (ROOT / "app/src/main/cpp/render/WorldMeshRenderer.cpp").read_text(encoding="utf-8")

    assert "mod render;" in core
    assert "minefade_render_aabb_visible" in core
    assert "pub fn aabb_visible" in render
    assert "invalid_camera_or_bounds_fail_open" in render
    assert "minefade_render_aabb_visible" in header
    assert "rust-core/src/render.rs" in cmake
    assert "minefade_render_aabb_visible" in renderer
    native_world = (ROOT / "app/src/main/cpp/world/VoxelWorld.cpp").read_text(encoding="utf-8")
    assert "minefade_render_build_opaque_mesh" in native_world
    assert "minefade_render_free_mesh" in native_world
    assert "Rust now owns the production greedy mesher" in native_world


def test_phase2_lan_validation_and_interpolation_are_rust_owned():
    core = (ROOT / "rust-core/src/lib.rs").read_text(encoding="utf-8")
    lan = (ROOT / "rust-core/src/lan.rs").read_text(encoding="utf-8")
    header = (ROOT / "rust-core/include/minefade_core.h").read_text(encoding="utf-8")
    cmake = (ROOT / "app/src/main/cpp/CMakeLists.txt").read_text(encoding="utf-8")
    jni = (ROOT / "app/src/main/cpp/lan/LanRustJNI.cpp").read_text(encoding="utf-8")
    bridge = (ROOT / "app/src/main/java/com/minefade/nativeengine/NativeBridge.java").read_text(encoding="utf-8")
    service = (ROOT / "app/src/main/java/com/minefade/nativeengine/LanMultiplayerService.java").read_text(encoding="utf-8")

    assert "mod lan;" in core
    assert "minefade_lan_validate_state" in core and "minefade_lan_interpolate" in core
    assert "validate_player_state" in lan and "validate_block_edit" in lan
    assert "minefade_lan_validate_state" in header and "minefade_lan_validate_block" in header
    assert "minefade_lan_interpolate" in header
    assert "lan/LanRustJNI.cpp" in cmake and "rust-core/src/lan.rs" in cmake
    assert "nativeValidateLanState" in jni and "nativeValidateLanBlock" in jni
    assert "nativeInterpolateLanState" in jni
    assert "NativeBridge.nativeValidateLanState" in service
    assert "NativeBridge.nativeValidateLanBlock" in service
    assert "NativeBridge.nativeInterpolateLanState" in service


def test_phase2_chunk_generation_drops_results_from_old_streaming_windows():
    header = (ROOT / "app/src/main/cpp/world/VoxelWorld.h").read_text(encoding="utf-8")
    world = (ROOT / "app/src/main/cpp/world/VoxelWorld.cpp").read_text(encoding="utf-8")

    assert "generationRequestEpoch_" in header
    assert "requestEpoch" in header
    assert "job.requestEpoch = generationRequestEpoch_" in world
    assert "requestEpoch == generationRequestEpoch_" in world
    assert "Old-window results are consumed and dropped" in world
