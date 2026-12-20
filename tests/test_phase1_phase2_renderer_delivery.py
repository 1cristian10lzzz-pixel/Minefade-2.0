from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CPP = ROOT / "app/src/main/cpp"
RENDER = (ROOT / "rust-core/src/render.rs").read_text(encoding="utf-8")
LIB = (ROOT / "rust-core/src/lib.rs").read_text(encoding="utf-8")
ABI = (ROOT / "rust-core/include/minefade_core.h").read_text(encoding="utf-8")
WORLD = (CPP / "world/VoxelWorld.cpp").read_text(encoding="utf-8")
ENGINE = (CPP / "engine/Engine.cpp").read_text(encoding="utf-8")
HUD = (CPP / "ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")


def test_phase1_minimap_is_32_contiguous_blocks_and_uses_its_own_touch_target():
    assert "constexpr int size = 32;" in ENGINE
    assert "constexpr int half = size / 2;" in ENGINE
    assert "constexpr int step = 1;" in ENGINE
    assert "for (int dz = -half; dz < half; ++dz)" in ENGINE
    assert "for (int dx = -half; dx < half; ++dx)" in ENGINE
    assert "minimapSnapshot_.assign(32u * 32u, '.');" in ENGINE
    assert '<button id="minimap" type="button"' in HUD
    assert 'id="map-open"' not in HUD
    assert 'AttachAction("minimap", "map-toggle")' in HUD
    assert 'AttachAction("map-open", "map-toggle")' not in HUD


def test_phase1_minimap_is_dark_and_anchored_to_top_right():
    assert "right: 10dp; left: auto" in HUD
    assert "#10171d" in HUD
    assert "#minimap-grid" in HUD and 'grid->SetProperty("background-color", "#342b22")' in HUD
    assert 'src="minefade://minimap"' in HUD
    assert "#minimap-image { width: 64dp; height: 64dp; display: block; }" in HUD


def test_phase1_primary_controls_are_bound_to_engine_actions():
    for element_id, action in (
        ("chat", "chat"), ("inventory", "inventory"), ("perspective", "perspective"),
        ("pause", "pause"), ("jump", "jump"), ("crouch", "crouch"),
        ("attack", "attack"), ("resume", "resume"), ("save", "save"),
        ("save-exit", "save-exit"), ("starter-chest-open", "starter-chest-open"),
        ("world-map-close", "map-close"),
    ):
        assert f'AttachAction("{element_id}", "{action}")' in HUD
    assert 'element->AddEventListener("click"' in HUD


def test_phase2_rust_mesh_publication_rejects_any_stale_halo_revision():
    assert "pub fn mesh_revisions_match(captured: &[u64; 5], current: &[u64; 5]) -> bool" in RENDER
    assert "minefade_render_mesh_revisions_match" in LIB
    assert "minefade_render_mesh_revisions_match" in ABI
    assert "minefade_render_mesh_revisions_match(" in WORLD
    assert "completed.neighbourhoodRevisions.data(), liveRevisions.data()" in WORLD
    assert "mesh_revision_guard_rejects_source_or_any_neighbor_edit" in RENDER


def test_phase2_rust_greedy_mesher_skips_empty_vertical_layers_safely():
    assert "let mut min_y = MESH_WORLD_HEIGHT;" in RENDER
    assert "let mut max_y = 0usize;" in RENDER
    assert "if min_y == MESH_WORLD_HEIGHT { return Vec::new(); }" in RENDER
    assert "let height_range = max_y - min_y + 1;" in RENDER
    assert "(u + min_y) as i32" in RENDER
    assert "rust_mesher_preserves_high_altitude_blocks_after_vertical_range_culling" in RENDER
    assert "rust_mesher_skips_empty_chunks_without_emitting_geometry" in RENDER


def test_expanded_map_and_compact_minimap_use_independent_loop_bounds():
    expanded = ENGINE[ENGINE.index("constexpr int radius = 6;"):
                      ENGINE.index("// 32 contiguous world blocks per side")]
    compact = ENGINE[ENGINE.index("// 32 contiguous world blocks per side"):]
    assert "for (int dz = -radius; dz <= radius; ++dz)" in expanded
    assert "for (int dx = -radius; dx <= radius; ++dx)" in expanded
    assert "for (int dz = -half; dz < half; ++dz)" in compact
    assert "for (int dx = -half; dx < half; ++dx)" in compact
