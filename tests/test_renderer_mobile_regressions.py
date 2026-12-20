#!/usr/bin/env python3
"""Regression checks for voxel face visibility and mobile chunk rendering."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CPP = ROOT / "app/src/main/cpp"
WORLD = (CPP / "world/VoxelWorld.cpp").read_text(encoding="utf-8")
HEADER = (CPP / "world/VoxelWorld.h").read_text(encoding="utf-8")
RENDERER = (CPP / "render/WorldMeshRenderer.cpp").read_text(encoding="utf-8")
ENGINE = (CPP / "engine/Engine.cpp").read_text(encoding="utf-8")
NATIVE_TESTS = (ROOT / "tests/WorldSmokeTests.cpp").read_text(encoding="utf-8")
RUST_TERRAIN = (ROOT / "rust-core/src/terrain.rs").read_text(encoding="utf-8")


def test_world_generation_workers_are_joined_before_pause_or_shutdown():
    assert "void CancelBackgroundWork();" in HEADER
    assert "void VoxelWorld::CancelBackgroundWork()" in WORLD
    assert "for (ChunkJob& job : pendingChunkJobs_)" in WORLD
    pause = ENGINE.split("bool Engine::Pause()", 1)[1].split("void Engine::Resume()", 1)[0]
    shutdown = ENGINE.split("void Engine::Shutdown(bool saveWorld)", 1)[1].split("void Engine::Resize", 1)[0]
    assert pause.index("world_.CancelBackgroundWork()") < pause.index("SaveWorld()")
    assert shutdown.index("world_.CancelBackgroundWork()") < shutdown.index("SaveWorld()")


def test_world_shader_uses_day_night_hemisphere_lighting():
    assert "nightSky" in ENGINE and "daySky" in ENGINE
    assert "nightGround" in ENGINE and "dayGround" in ENGINE
    assert "moonToSunTint" in ENGINE and "uDaylight" in ENGINE


def test_partial_opaque_voxels_do_not_cull_whole_cube_faces():
    assert "neighborDef->shape == BlockShape::Cube" in WORLD
    assert "(BlockTransparent | BlockFluid)" in WORLD
    assert "BlockId::StoneSlab" in NATIVE_TESTS
    assert "hasUpperEastFace()" in NATIVE_TESTS


def test_mobile_single_chunk_meshing_uses_immutable_background_snapshot():
    assert "pendingMeshBuild_ = std::async(std::launch::async" in WORLD
    assert "snapshot.BuildMesh(" in WORLD
    assert "minefade_render_mesh_revisions_match(" in WORLD
    assert "completed.neighbourhoodRevisions.data(), liveRevisions.data()" in WORLD
    assert "mutable std::future<AsyncMeshBuildResult> pendingMeshBuild_" in HEADER
    assert "asyncMeshWorld.BuildMesh(" in NATIVE_TESTS


def test_gpu_mesh_is_swapped_only_after_both_layers_upload():
    assert "GpuChunk staged{};" in RENDERER
    assert "if (!opaqueOk || !transparentOk)" in RENDERER
    assert "existing->second = staged;" in RENDERER
    failure_branch = RENDERER.split("if (!opaqueOk || !transparentOk)", 1)[1].split("staged.revision", 1)[0]
    assert "gpu.opaqueCount = 0" not in failure_branch
    assert "GL_DYNAMIC_DRAW" in RENDERER
    assert "staged.minY = view.minY;" in RENDERER
    assert "staged.maxY = view.maxY;" in RENDERER


def test_lod_toggle_keeps_terrain_and_fluid_geometry_exact():
    assert "SelectChunkLod" in WORLD
    assert "placeholder.lod = SelectChunkLod" in WORLD
    assert "lod_enabled" in (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeHomeScreen.java").read_text(encoding="utf-8")
    assert "boolean lodEnabled = preferences.getBoolean(\"lod_enabled\", true);" in (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeSurfaceView.java").read_text(encoding="utf-8")
    assert "AppendBlockShape(destination, wx, y, wz, block, *def, getMeshBlock)" in WORLD
    assert "farWaterSurfaceVisible" in NATIVE_TESTS
    assert "sharedWaterFaceMissing" in NATIVE_TESTS


def test_unified_dpad_and_minimap_shape_are_connected():
    header = (CPP / "ui/RmlUiRuntime.h").read_text(encoding="utf-8")
    rml = (CPP / "ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
    home = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeHomeScreen.java").read_text(encoding="utf-8")
    assert "MovementVectorAt(float x, float y" in header
    assert "state.movementPad = true;" in ENGINE
    assert "UpdateTouchMovement();" in ENGINE
    assert 'AttachAction("chat", "chat")' in rml
    assert 'AttachAction("toggle-lod", "toggle-lod")' in rml
    assert 'action == "toggle-lod"' in ENGINE
    assert '"minimap_shape"' in home
    assert 'settingChoice("Tipo de controles"' not in home


def test_world_creation_and_multiplayer_search_use_existing_world_and_lan_data():
    home = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeHomeScreen.java").read_text(encoding="utf-8")
    create = home[home.index("private void showCreateWorld()"):home.index("private void showModsPage()")]
    multi = home[home.index("private void showMultiplayerPage()"):home.index("private void showAchievementsPage()")]
    assert 'String[] tabLabels = {"JUEGO", "MUNDO", "MÁS"};' in create
    assert 'final String[] modeNames = {"SUPERVIVENCIA", "CREATIVO", "AVENTURA"};' in create
    assert "updateModeCards(modeCards" in create
    assert "worldManager.createWorld(" in create
    assert "seed.getText()" in create and "Long.parseLong(rawSeed)" in create
    assert "cheats.isChecked()" in create and "chest.isChecked()" in create
    assert 'actionButton("CREAR Y JUGAR"' in create
    assert "private void renderNearbyGames()" in multi
    assert "name.toLowerCase(java.util.Locale.ROOT).contains(query)" in multi
    assert "listener.onHostMultiplayer()" in multi
    assert "listener.onSearchMultiplayer()" in multi
    assert "listener.onJoinMultiplayer(game)" in multi


def test_avatar_editor_uses_one_model_and_persistent_style_actions():
    home = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeHomeScreen.java").read_text(encoding="utf-8")
    avatar = home[home.index("private void showAvatarPage()"):home.index("private void showSettingsPage()")]
    assert "new AvatarPreview(getContext())" in avatar
    assert 'actionButton("ALEATORIO"' in avatar
    assert 'actionButton("RESTABLECER"' in avatar
    assert "new AvatarOptionView(getContext(), avatarModuleIndex, choice)" in avatar


def test_renderer_draws_transparent_only_chunks_and_keeps_near_vegetation():
    assert "worldRenderer_.TransparentVertexCount() > 0" in ENGINE
    assert "result.lod>=2 &&" not in WORLD
    assert "AppendCrossPlant(out, fx, fy, fz, def)" in WORLD
    assert "ShouldHideFace(block, getBlock(x + 1, y, z))" in WORLD




def test_pause_menu_uses_mobile_first_hierarchy_and_large_touch_targets():
    rml = (CPP / "ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
    pause = rml[rml.index("/* Pause menu redesign"):rml.index("</style>", rml.index("/* Pause menu redesign"))]
    assert "#pause-panel .pause-columns" in pause
    assert "flex-direction: column" in pause
    assert "#pause-panel .pause-main-actions" in pause and "width: 100%" in pause
    assert "min-height: 54dp" in pause
    assert "El mundo se reanuda cuando vuelvas a la partida" in rml
    assert "Tu mundo está a salvo" not in rml


if __name__ == "__main__":
    test_partial_opaque_voxels_do_not_cull_whole_cube_faces()
    test_mobile_single_chunk_meshing_uses_immutable_background_snapshot()
    test_gpu_mesh_is_swapped_only_after_both_layers_upload()
    test_lod_toggle_keeps_terrain_and_fluid_geometry_exact()
    test_unified_dpad_and_minimap_shape_are_connected()
    test_world_creation_and_multiplayer_search_use_existing_world_and_lan_data()
    test_avatar_editor_uses_one_model_and_persistent_style_actions()
    test_renderer_draws_transparent_only_chunks_and_keeps_near_vegetation()
    test_pause_menu_uses_mobile_first_hierarchy_and_large_touch_targets()
    print("Minefade renderer/mobile chunk regression checks passed.")



def test_player_avatar_front_axis_matches_camera_forward_and_three_camera_modes_cycle():
    player = (CPP / "game/Player.cpp").read_text(encoding="utf-8")
    engine = (CPP / "engine/Engine.cpp").read_text(encoding="utf-8")
    header = (CPP / "engine/Engine.h").read_text(encoding="utf-8")
    assert "const Vec3 forward{std::cos(yaw), 0.0f, std::sin(yaw)};" in player
    assert "const Vec3 right{std::sin(yaw), 0.0f, -std::cos(yaw)};" in player
    assert "const float cameraSide = thirdPersonFront_ ? 1.0f : -1.0f;" in engine
    assert "void Engine::CyclePerspective()" in engine
    assert "else if (!thirdPersonFront_)" in engine
    assert "thirdPersonFront_{false};" in header



def test_surface_caves_keep_a_deep_roof_and_do_not_create_huge_exposed_voids():
    world = (CPP / "world/VoxelWorld.cpp").read_text(encoding="utf-8")
    assert "minefade_terrain_build_chunk(" in world
    assert "let cave_gate = 0.645 + fy * 0.00050" in RUST_TERRAIN
    assert "y > 9 && y < height - 9 && cavern > 0.67 && cave_b > -0.01" in RUST_TERRAIN
    assert "y > 6 && y < height - 6 && cave_a > cave_gate && cave_b > 0.08" in RUST_TERRAIN
    assert "y > 8 && y < height - 7 && cave_a > 0.54 && cave_b > 0.28 && cavern < 0.87" in RUST_TERRAIN
    assert "noise.ore[y as usize]" in RUST_TERRAIN



def test_world_spawn_mesh_is_ready_before_first_visible_frame():
    engine = (CPP / "engine/Engine.cpp").read_text(encoding="utf-8")
    assert "Build only the spawn chunk synchronously" in engine
    assert "0, nullptr, nullptr, 0u, false" in engine


def test_egl_context_recreation_restores_resources_without_reloading_world():
    engine = (CPP / "engine/Engine.cpp").read_text(encoding="utf-8")
    header = (CPP / "engine/Engine.h").read_text(encoding="utf-8")
    bridge = (ROOT / "app/src/main/java/com/minefade/nativeengine/NativeBridge.java").read_text(encoding="utf-8")
    native = (CPP / "NativeEngine.cpp").read_text(encoding="utf-8")
    surface = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeSurfaceView.java").read_text(encoding="utf-8")
    assert "RestoreGlContext" in header and "Engine::RestoreGlContext" in engine
    assert "nativeRestoreGlContext" in bridge and "nativeRestoreGlContext" in native
    assert "final boolean restoringSession = nativeSessionInitialised;" in surface
    assert "nativeReady = restoringSession" in surface
    assert "reopening the last saved world" in surface
    restore = engine.split("bool Engine::RestoreGlContext", 1)[1].split("void Engine::Shutdown", 1)[0]
    assert "worldRenderer_.Shutdown();" in restore
    assert "world_.Load(" not in restore
    assert "world_.GenerateAround(" not in restore


def test_reference_hud_inventory_and_crafting_visuals_keep_real_actions():
    rml = (CPP / "ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
    header = (CPP / "ui/RmlUiRuntime.h").read_text(encoding="utf-8")
    engine = (CPP / "engine/Engine.cpp").read_text(encoding="utf-8")
    assert 'id="vitals-armor"' in rml and 'id="vitals-health"' in rml
    assert 'id="vitals-hunger"' in rml and 'id="vitals-xp-fill"' in rml
    assert "void RmlUiRuntime::SetVitals" in rml and "SetVitals(" in header
    assert 'id="crafting-search"' in rml and "craft-recipe-ingredients" in rml
    craft_panel = rml[rml.index('<div id="crafting-panel"'):rml.index('<div id="pause-panel"')]
    assert 'id="crafting-input-grid"' in craft_panel
    assert "craft-recipe-output" in engine and "craft-ingredient" in engine
    assert 'id="crafting-open"' not in rml
    assert 'HandleUiAction("crafting-open")' in engine
    assert "CraftRecipe(" in engine
    assert 'SetProperty("height", "36dp")' in rml
    assert 'SetProperty("flex", "0 0 " + slotValue)' in rml
    assert 'quickbar->SetProperty("right", "auto")' in rml
    assert 'wideLandscape ? "row" : "column"' in rml


def test_main_menu_style_refresh_preserves_navigation_handlers():
    home = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeHomeScreen.java").read_text(encoding="utf-8")
    assert 'text("Minefade", 24, white, true)' in home
    assert "EXPLORA  ·  CREA  ·  JUEGA" not in home
    assert '() -> showWorlds()' in home
    assert '() -> showSection("multiplayer")' in home
    assert '() -> showSection("avatar")' in home
    assert '() -> showSection("settings")' in home

def test_versioned_terrain_keeps_legacy_world_algorithms_stable():
    assert "kCurrentGenerationVersion = 6u" in HEADER
    assert "sample_column_for_version" in RUST_TERRAIN
    assert "generationVersion_" in WORLD
    assert "generationVersion_ = loadedGenerationVersion" in WORLD
    assert "loadedGenerationVersion > kCurrentGenerationVersion" in WORLD
    assert "terrain_generation_v2_is_seed_stable_bounded_and_distinct_from_legacy" in RUST_TERRAIN
    assert "terrain_v2_chunk_edges_match_single_column_sampling" in RUST_TERRAIN


def test_saved_chunks_are_lazy_loaded_and_evicted_only_after_durable_save():
    assert "storedChunkOffsets_" in HEADER
    assert "bool VoxelWorld::LoadStoredChunk" in WORLD
    assert "storedChunkOffsets_ = std::move(newOffsets)" in WORLD
    assert "void VoxelWorld::PruneResidentChunks" in WORLD
    pause = ENGINE.split("bool Engine::Pause()", 1)[1].split("void Engine::Resume()", 1)[0]
    assert pause.index("SaveWorld()") < pause.index("PruneResidentChunks")
    assert "VoxelWorld::ChunkStorageBytes() const noexcept" in WORLD
