from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
ENGINE_H = (ROOT / "app/src/main/cpp/engine/Engine.h").read_text(encoding="utf-8")
WORLD = (ROOT / "app/src/main/cpp/world/VoxelWorld.cpp").read_text(encoding="utf-8")
WORLD_H = (ROOT / "app/src/main/cpp/world/VoxelWorld.h").read_text(encoding="utf-8")
RML = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
RML_H = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.h").read_text(encoding="utf-8")
RML_GLES = (ROOT / "app/src/main/cpp/ui/RmlUiOpenGLES.cpp").read_text(encoding="utf-8")


def test_surface_height_avoids_repeated_map_lookups():
    function = WORLD[WORLD.index("int VoxelWorld::GetSurfaceHeight"):
                     WORLD.index("bool VoxelWorld::GetMinimapSurfaceSample")]
    assert "FindChunk(" in function
    assert "GetBlock(" not in function
    assert "IsSolid(" not in function


def test_minimap_sample_returns_height_surface_and_water_from_one_chunk():
    assert "bool VoxelWorld::GetMinimapSurfaceSample" in WORLD
    method = WORLD[WORLD.index("bool VoxelWorld::GetMinimapSurfaceSample"):
                   WORLD.index("bool VoxelWorld::GetRayTargetBlock")]
    assert method.count("FindChunk(") == 1
    assert "sample.surfaceBlock = block" in method
    assert "sample.water" in method
    assert "WorldRevision()" in WORLD_H
    assert "worldRevision_ =" in WORLD


def test_minimap_cache_invalidates_on_block_and_chunk_revision_changes():
    assert "world_.MinimapRegionRevision(centerX, centerZ, 16)" in ENGINE
    assert "minimapWorldRevision_" in ENGINE_H
    assert "worldMapWorldRevision_" in ENGINE_H
    assert "minimapCacheValid_" in ENGINE_H
    assert "worldMapCacheValid_" in ENGINE_H
    assert "if (needsBuild)" in ENGINE


def test_full_map_has_more_cells_than_compact_texture_and_avoids_dom_tiles():
    assert "constexpr int radius = 6;" in ENGINE
    assert "constexpr int step = 4;" in ENGINE
    assert "constexpr int size = 32;" in ENGINE
    assert "constexpr int half = size / 2;" in ENGINE
    assert "constexpr int step = 1;" in ENGINE
    assert "for (int dz = -half; dz < half; ++dz)" in ENGINE
    assert "for (int dx = -half; dx < half; ++dx)" in ENGINE
    assert "minimapSnapshot_.assign(32u * 32u, '.');" in ENGINE
    assert "SetWorldMap(markup, coordinates)" in ENGINE
    assert "SetWorldMapCoordinates(coordinates)" in ENGINE
    assert "gridData != lastRenderedMinimapData_" in RML
    assert "renderer_.SetMinimapPixels(pixels.data(), pixels.size(), 32, 32)" in RML
    assert "ui_.SetMinimap(data, coordinates)" in ENGINE
    assert ENGINE.index("ui_.SetMinimap(data, coordinates)") < ENGINE.index("minimapSnapshot_ = std::move(data)")
    expanded = ENGINE[ENGINE.index("if (expanded)"):ENGINE.index("} else if (minimapVisible_")]
    compact = ENGINE[ENGINE.index("} else if (minimapVisible_"):ENGINE.index("        }\n\n        const bool walking", ENGINE.index("} else if (minimapVisible_"))]
    assert "ui_.SetWorldMap(markup, coordinates)" in expanded
    assert "markup +=" in expanded
    assert "markup" not in compact
    assert "gridMarkup != lastRenderedWorldMapMarkup_" in RML


def test_minimap_refresh_preserves_user_visibility_and_supports_eight_heading_sectors():
    assert "if (document_ == nullptr || mapExpanded_ || !minimapVisible_ ||" in RML
    assert "!overlayPanelsVisible_.empty() || gridData.size() != 32u * 32u) return;" in RML
    assert "const bool overlaysClear = overlayPanelsVisible_.empty();" in RML
    assert "minimapVisible_ && !mapExpanded_ && overlaysClear" in RML
    assert "bool IsOverlayPanelVisible() const noexcept" in RML_H
    assert "minimapVisible_ && !ui_.IsOverlayPanelVisible()" in ENGINE
    assert "kFacingGlyphs[8]" in ENGINE


def test_chunk_build_cpu_time_is_measured_separately_from_worker_pump_time():
    assert "lastChunkBuildMs_" in WORLD_H
    assert "recordGenerationTime()" in WORLD
    assert "world_.LastChunkBuildMs()" in ENGINE
    assert "chunk_build_ms=%.2f" in ENGINE


def test_map_preferences_use_a_bounded_sidecar_not_the_world_save_format():
    assert 'storagePath_ + ".hud"' in ENGINE
    assert '"MFMAP1"' in ENGINE
    assert "bytes > 64u" in ENGINE
    assert "SaveMinimapPreferences()" in ENGINE
    assert "MFMAP004" not in ENGINE


def test_minimap_window_is_exactly_32_by_32_without_an_extra_edge_ring():
    assert "constexpr int size = 32;" in ENGINE
    assert "constexpr int half = size / 2;" in ENGINE
    assert "for (int dz = -half; dz < half; ++dz)" in ENGINE
    assert "for (int dx = -half; dx < half; ++dx)" in ENGINE
    assert "minimapSnapshot_.assign(32u * 32u, '.');" in ENGINE
    assert "#minimap-image { width: 64dp; height: 64dp; display: block; }" in RML
    assert "width: 64dp; height: 64dp; flex: none; display: block;" in RML


def test_minimap_surface_columns_are_cached_per_chunk_revision():
    assert "minimapSurfaceCache" in WORLD_H
    assert "minimapSurfaceCacheRevision" in WORLD_H
    method = WORLD[WORLD.index("bool VoxelWorld::GetMinimapSurfaceSample"):
                   WORLD.index("bool VoxelWorld::GetRayTargetBlock")]
    assert "chunk->minimapSurfaceCacheRevision != chunk->revision" in method
    assert "chunk->minimapSurfaceCache[" in method
    assert "minimapSurfaceCacheRevision = chunk->revision" in method


def test_minimap_uses_local_chunk_revisions_not_global_world_revision():
    assert "MinimapRegionRevision(int centerX, int centerZ, int radius)" in WORLD_H
    assert "VoxelWorld::MinimapRegionRevision" in WORLD
    assert "world_.MinimapRegionRevision(centerX, centerZ, 16)" in ENGINE
    section = ENGINE[ENGINE.index("minimapAccumulator_ += safeDelta"):
                     ENGINE.index("const bool walking = player_.grounded")]
    assert "world_.WorldRevision()" not in section
    assert "const bool compactVisible = minimapVisible_ && !ui_.IsOverlayPanelVisible();" in section
    assert "(expanded || compactVisible)" in section


def test_map_heading_updates_compass_without_rebuilding_terrain_tiles():
    assert "ui_.SetMapFacing(kFacingGlyphs[facingSector])" in ENGINE
    assert ENGINE.count("minimapAccumulator_ = 0.5f;") >= 4
    assert "worldMapFacingSector_ != facingSector" not in ENGINE
    assert "minimapFacingSector_ != facingSector" not in ENGINE
    assert "void RmlUiRuntime::SetMapFacing" in RML
    assert 'GetElementById("minimap-north")' in RML
    assert 'GetElementById("world-map-facing")' in RML
    assert '"N", "NE", "E", "SE", "S", "SW", "W", "NW"' in ENGINE
    assert "lastRenderedMapFacing_.clear()" in RML


def test_minimap_is_suppressed_while_any_fullscreen_overlay_is_visible():
    assert "void RmlUiRuntime::UpdateMinimapDisplay()" in RML
    assert "minimapVisible_ && !mapExpanded_ && overlaysClear" in RML
    for panel in ("inventory-panel", "crafting-panel", "pause-panel", "pause-settings-panel",
                  "starter-chest-panel", "death-panel", "mod-ui-panel"):
        assert panel in RML
    assert "UpdateMinimapDisplay();" in RML
    assert 'src="minefade://minimap"' in RML
    assert 'uri == "minefade://minimap"' in RML_GLES
    assert "glTexSubImage2D(GL_TEXTURE_2D" in RML_GLES
    assert "panel->SetProperty(\"display\", (minimapVisible_ && mapExpanded_ && overlaysClear) ? \"flex\" : \"none\")" in RML
    assert "mapExpanded_ = false;" in RML


def test_minimap_background_uses_opaque_dark_colors_not_light_fallback():
    assert "background: #10171d; border: 1dp #c5a477;" in RML
    assert 'grid->SetProperty("background-color", "#342b22")' in RML
    assert "#e5d4b8f2" not in RML
