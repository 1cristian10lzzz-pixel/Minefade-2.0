from pathlib import Path
import importlib.util

ROOT = Path(__file__).resolve().parents[1]
TERRAIN = (ROOT / "rust-core/src/terrain.rs").read_text(encoding="utf-8")
WORLD_H = (ROOT / "app/src/main/cpp/world/VoxelWorld.h").read_text(encoding="utf-8")
WORLD_CPP = (ROOT / "app/src/main/cpp/world/VoxelWorld.cpp").read_text(encoding="utf-8")
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
ENGINE_H = (ROOT / "app/src/main/cpp/engine/Engine.h").read_text(encoding="utf-8")
RML = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
RML_H = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.h").read_text(encoding="utf-8")
HOME = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeHomeScreen.java").read_text(encoding="utf-8")
GENERATOR_PATH = ROOT / "tools/generate_block_catalog.py"
SPEC = importlib.util.spec_from_file_location("minefade_texture_generator", GENERATOR_PATH)
GENERATOR = importlib.util.module_from_spec(SPEC)
assert SPEC.loader is not None
SPEC.loader.exec_module(GENERATOR)


def test_biome_variants_are_appended_without_reordering_legacy_ids():
    assert "const STONY_PEAKS: u8 = 19;" in TERRAIN
    assert "const SAVANNA_PLATEAU: u8 = 20;" in TERRAIN
    assert "const DESERT_LAKES: u8 = 31;" in TERRAIN
    assert "const REDWOOD_FOREST: u8 = 32;" in TERRAIN
    assert "const AUTUMN_FOREST: u8 = 33;" in TERRAIN
    assert "const ALPINE_GROVE: u8 = 34;" in TERRAIN
    assert "RedwoodForest, AutumnForest, AlpineGrove" in WORLD_H
    assert "SavannaPlateau, WindsweptSavanna" in WORLD_H
    assert "Biome::DesertLakes" in WORLD_CPP


def test_ocean_temperature_and_depth_variants_fill_with_water():
    assert "WARM_OCEAN" in TERRAIN and "COLD_OCEAN" in TERRAIN
    assert "DEEP_FROZEN_OCEAN" in TERRAIN
    assert "DEEP_COLD_OCEAN" in TERRAIN
    assert "height = 22.5 + continental * 4.5 + erosion * 1.8 + depth_bias" in TERRAIN


def test_cave_generation_has_broad_and_sinuous_tunnel_paths():
    assert "let cave_gate = 0.645 + fy * 0.00050" in TERRAIN
    assert "broad_cavern" in TERRAIN and "cavern > 0.67 && cave_b > -0.01" in TERRAIN
    assert "winding_tunnel" in TERRAIN and "cave_b > 0.08" in TERRAIN
    assert "spaghetti_tunnel" in TERRAIN and "cave_b > 0.28 && cavern < 0.87" in TERRAIN
    assert "if broad_cavern || winding_tunnel || spaghetti_tunnel" in TERRAIN


def test_legacy_chunk_height_is_not_silently_reinterpreted():
    assert "pub const WORLD_HEIGHT: usize = 96;" in TERRAIN
    assert "static constexpr int kWorldHeight = 96;" in WORLD_H


def test_minimap_preferences_are_connected_to_real_engine_actions():
    assert 'id="toggle-minimap"' in RML
    assert 'id="map-shape"' in RML
    assert 'id="map-position"' in RML
    assert 'action == "toggle-minimap"' in ENGINE
    assert 'action == "map-shape"' in ENGINE
    assert 'action == "map-position"' in ENGINE
    assert "SetMinimapPosition" in RML
    assert "SetMinimapVisible" in RML


def test_fps_visibility_toggle_and_wordmark_are_present():
    assert 'id="toggle-stats"' in RML
    assert 'action == "toggle-stats"' in ENGINE
    assert 'text("Minefade", 24' in HOME
    assert 'text("EXPLORA' not in HOME


def test_versioned_world_generators_preserve_v1_and_enable_v2_for_new_worlds():
    assert "fn sample_column_v1(" in TERRAIN
    assert "fn sample_column_v2(" in TERRAIN
    assert "fn sample_column_for_version" in TERRAIN
    assert "if generation_version >= 5" in TERRAIN
    assert "sample_column_v1(seed, x, z, flat)" in TERRAIN
    assert "kCurrentGenerationVersion = 6u" in WORLD_H
    assert "if generation_version >= 6 { sample_column_v3" in TERRAIN
    assert "sample_column_v2(seed, x, z, flat)" in TERRAIN
    assert "REDWOOD_GRASS" in TERRAIN and "AUTUMN_GRASS" in TERRAIN and "ALPINE_GRASS" in TERRAIN
    assert "loadedGenerationVersion > kCurrentGenerationVersion" in WORLD_CPP
    assert "generationVersion_ = loadedGenerationVersion" in WORLD_CPP
    assert "unified_generation_v1_is_deterministic_bounded_and_version_independent" in TERRAIN
    assert "terrain_generation_v2_is_seed_stable_bounded_and_distinct_from_legacy" in TERRAIN
    assert "zip([1u32, 2, 3, 4])" in TERRAIN
    smoke = (ROOT / "tests/WorldSmokeTests.cpp").read_text(encoding="utf-8")
    assert "legacyV3Loaded.Load(v3Path" in smoke
    assert "oldV4Loaded.Load(oldV4Path" in smoke
    assert "static_assert(VoxelWorld::kCurrentGenerationVersion == 6u)" in smoke
    assert "static_cast<std::uint16_t>(BlockId::RedwoodLog) == 439u" in smoke
    assert "static_cast<std::uint16_t>(BlockId::AlpineGrass) == 486u" in smoke


def test_unified_v1_keeps_seeded_biome_landmarks_without_generator_dispatch():
    assert "if (generateStructures_ && !flatWorld_)" in WORLD_CPP
    assert "landmarkHash(0x544f5745u)" in WORLD_CPP
    assert "landmarkHash(0x57454c4cu)" in WORLD_CPP
    assert "landmarkHash(0x534e4f57u)" in WORLD_CPP
    assert "validSite(5, 11, 5, 11)" in WORLD_CPP
    assert "fn minefade_terrain_place_structures(" in TERRAIN
    assert "structure_stage_places_seeded_ruins_and_mod_snapshot_blocks" in TERRAIN
    landmark_start = WORLD_CPP.index("Unified terrain V1 adds deterministic biome landmarks")
    landmark_end = WORLD_CPP.index("recordGenerationTime();", landmark_start)
    landmarks = WORLD_CPP[landmark_start:landmark_end]
    assert "generationVersion_" not in landmarks


def test_cpp_smoke_tests_exercise_unified_rust_terrain_and_legacy_saves():
    smoke = (ROOT / "tests/WorldSmokeTests.cpp").read_text(encoding="utf-8")
    assert "minefade_terrain_generate_chunk(" in WORLD_CPP
    assert "seed_, chunkX, chunkZ, generationVersion_, 0u," in WORLD_CPP
    assert "minefade_terrain_build_chunk(" in WORLD_CPP
    assert "minefade_terrain_place_vegetation(" in WORLD_CPP
    assert "minefade_terrain_place_structures(" in WORLD_CPP
    assert "unified_generation_v1_is_deterministic_bounded_and_version_independent" in TERRAIN
    assert "oldV4Loaded.Load(oldV4Path" in smoke
    assert "legacyV3Loaded.Load(v3Path" in smoke
    assert "legacyV3Loaded.GenerateAround(640, 640, 0)" in smoke

def test_minimap_reads_cached_columns_and_invalidates_only_local_chunks():
    assert "GetMinimapSurfaceSample" in WORLD_H
    assert "const Chunk* chunk = FindChunk(FloorDiv(x, kChunkSize), FloorDiv(z, kChunkSize));" in WORLD_CPP
    assert "MinimapRegionRevision" in WORLD_H
    assert "world_.MinimapRegionRevision(centerX, centerZ, 16)" in ENGINE
    assert "minimapSurfaceCacheRevision" in WORLD_H
    assert "chunk->minimapSurfaceCacheRevision != chunk->revision" in WORLD_CPP
    assert "minimapWorldRevision_" in ENGINE_H
    assert "minimapCacheValid_" in ENGINE_H
    assert "GetMinimapSurfaceSample(centerX + dx * step" in ENGINE


def test_map_visibility_is_not_overridden_by_refresh_and_expanded_map_is_independent():
    assert "(mapExpanded_ ? \"none\" : \"flex\")" not in RML
    assert "if (document_ == nullptr || mapExpanded_ || !minimapVisible_ ||" in RML
    assert "SetWorldMap(" in RML_H
    assert "SetWorldMapCoordinates(" in RML_H
    assert "IsMapExpanded() const" in RML_H
    assert "constexpr int radius = 6;" in ENGINE
    assert "constexpr int step = 4;" in ENGINE
    assert "constexpr int size = 32;" in ENGINE
    assert "constexpr int half = size / 2;" in ENGINE
    assert "constexpr int step = 1;" in ENGINE
    assert "for (int dz = -half; dz < half; ++dz)" in ENGINE
    assert "for (int dx = -half; dx < half; ++dx)" in ENGINE


def test_minimap_has_heading_biome_colours_and_persistent_per_world_options():
    assert "kFacingGlyphs[8]" in ENGINE
    assert "case 's': color = {194u, 163u, 97u}" in RML
    assert "case '*': color = {222u, 232u, 242u}" in RML
    assert "case '#': color = {107u, 111u, 116u}" in RML
    assert 'storagePath_ + ".hud"' in ENGINE
    assert '"MFMAP1"' in ENGINE
    assert "SaveMinimapPreferences()" in ENGINE
    assert "SetMinimapPosition(minimapPosition_)" in ENGINE



def test_new_biomes_have_distinct_tree_species_and_native_fallback():
    for family in ("REDWOOD", "AUTUMN", "ALPINE"):
        assert f"{family}_FOREST" in TERRAIN or f"{family}_GROVE" in TERRAIN
    assert "let redwood = biome == REDWOOD_FOREST" in TERRAIN
    assert "let autumn = biome == AUTUMN_FOREST" in TERRAIN
    assert "let alpine = biome == ALPINE_GROVE" in TERRAIN
    assert "REDWOOD_LOG" in TERRAIN and "AUTUMN_LOG" in TERRAIN and "ALPINE_LOG" in TERRAIN
    assert "BlockId::RedwoodLog" in WORLD_CPP
    assert "BlockId::AutumnLog" in WORLD_CPP
    assert "BlockId::AlpineLog" in WORLD_CPP
    assert "sample.biome > static_cast<std::uint8_t>(Biome::AlpineGrove)" in WORLD_CPP


def test_flowers_get_species_specific_models_and_grass_foliage_atlas():
    assert 'key.find("flower")' in WORLD_CPP and 'key.find("petal")' in WORLD_CPP
    assert "const bool clustered" in WORLD_CPP and "const bool tall" in WORLD_CPP
    generator = (ROOT / "tools/generate_block_catalog.py").read_text(encoding="utf-8")
    assert "PHASE2_WOOD_BLOCKS" in generator
    assert "PHASE2_BIOME_GRASS_BLOCKS" in generator
    assert "Turf has a grassy top and soil sides" in generator
    assert "Organic, layered canopy texture" in generator or "Layered foliage" in generator
    assert "species = int.from_bytes(hashlib.sha256(k.encode())" in generator


def test_grass_atlas_faces_have_grassy_blades_and_a_distinct_soil_layer():
    top = GENERATOR.make_tile("grass_top", GENERATOR.FACE_TOP, 6)
    side = GENERATOR.make_tile("grass_side", GENERATOR.FACE_SIDE, 7)
    bottom = GENERATOR.make_tile("grass_bottom", GENERATOR.FACE_BOTTOM, 8)

    def rgb(pixels, x, y):
        offset = (y * GENERATOR.TILE + x) * 4
        return tuple(pixels[offset:offset + 3])

    top_colors = {rgb(top, x, y) for y in range(GENERATOR.TILE) for x in range(GENERATOR.TILE)}
    assert len(top_colors) >= 3
    assert all(g > r and g > b for r, g, b in top_colors)
    side_grass = [rgb(side, x, y) for y in range(3) for x in range(GENERATOR.TILE)]
    side_soil = [rgb(side, x, y) for y in range(3, GENERATOR.TILE) for x in range(GENERATOR.TILE)]
    assert sum(g for r, g, b in side_grass) / len(side_grass) > sum(g for r, g, b in side_soil) / len(side_soil)
    bottom_colors = [rgb(bottom, x, y) for y in range(GENERATOR.TILE) for x in range(GENERATOR.TILE)]
    assert sum(r for r, g, b in bottom_colors) / len(bottom_colors) > sum(g for r, g, b in bottom_colors) / len(bottom_colors)
