#include "../app/src/main/cpp/world/VoxelWorld.h"
#include "../app/src/main/cpp/game/Player.h"
#include "../app/src/main/cpp/game/EquipmentAttachmentSystem.h"
#include "../app/src/main/cpp/entity/ModelLoader.h"
#include "../app/src/main/cpp/entity/ModelValidator.h"
#include "../app/src/main/cpp/entity/EntityDefinition.h"
#include "../app/src/main/cpp/entity/LegacyModelAdapter.h"
#include "../app/src/main/cpp/entity/Skeleton.h"
#include "../app/src/main/cpp/entity/AnimationController.h"
#include "../app/src/main/cpp/mods/JsonLite.h"
#include "../app/src/main/cpp/mods/ModContentRegistry.h"
#include "../app/src/main/cpp/blocks/BlockAtlasManifest.h"
#include "../app/src/main/cpp/entity/EntityVisualSystem.h"
#include "minefade_core.h"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <cassert>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <thread>
#include <chrono>
#include <vector>
#include <iostream>

using namespace minefade;

int main() {
    static_assert(VoxelWorld::kCurrentGenerationVersion == 6u);
    static_assert(static_cast<std::uint16_t>(BlockId::RedwoodLog) == 439u);
    static_assert(static_cast<std::uint16_t>(BlockId::RedwoodLeaves) == 442u);
    static_assert(static_cast<std::uint16_t>(BlockId::AutumnLog) == 454u);
    static_assert(static_cast<std::uint16_t>(BlockId::AutumnLeaves) == 457u);
    static_assert(static_cast<std::uint16_t>(BlockId::AlpineLog) == 469u);
    static_assert(static_cast<std::uint16_t>(BlockId::AlpineLeaves) == 472u);
    static_assert(static_cast<std::uint16_t>(BlockId::RedwoodGrass) == 484u);
    static_assert(static_cast<std::uint16_t>(BlockId::AutumnGrass) == 485u);
    static_assert(static_cast<std::uint16_t>(BlockId::AlpineGrass) == 486u);
    // The C++ world generator consumes the same Rust ABI that Android links.
    static_assert(sizeof(MfTerrainColumn) == 16u);
    static_assert(sizeof(MfTerrainNoiseColumn) == 1540u);
    std::array<MfTerrainColumn, MINEFADE_TERRAIN_COLUMN_COUNT> terrainColumns{};
    std::vector<MfTerrainNoiseColumn> terrainNoise(MINEFADE_TERRAIN_COLUMN_COUNT);
    assert(minefade_terrain_generate_chunk(
        0x4D464445u, -1, 2, 2u, 0u,
        terrainColumns.data(), static_cast<std::uint32_t>(terrainColumns.size()),
        terrainNoise.data(), static_cast<std::uint32_t>(terrainNoise.size())) == 1u);
    MfTerrainColumn edgeSample{};
    assert(minefade_terrain_sample_column(0x4D464445u, -1, 32, 2u, 0u, &edgeSample) == 1u);
    assert(terrainColumns[15].biome == edgeSample.biome);
    assert(terrainColumns[15].height == edgeSample.height);
    assert(terrainColumns[15].temperature == edgeSample.temperature);
    assert(terrainColumns[15].humidity == edgeSample.humidity);
    assert(std::isfinite(terrainNoise[15].cave_a[0]));
    assert(std::isfinite(terrainNoise[15].ore[static_cast<std::size_t>(terrainColumns[15].height)]));
    assert(minefade_terrain_generate_chunk(
        0x4D464445u, 0, 0, 2u, 1u,
        terrainColumns.data(), static_cast<std::uint32_t>(terrainColumns.size()),
        nullptr, 0u) == 1u);
    for (const MfTerrainColumn& column : terrainColumns) {
        assert(column.biome == 0u && column.height == 3);
    }

    static_assert(static_cast<std::uint16_t>(BlockId::Deepslate) == 285u);
    static_assert(static_cast<std::uint16_t>(BlockId::DeepslateDiamondOre) == 293u);
    static_assert(static_cast<std::uint16_t>(BlockId::Mud) == 321u);
    static_assert(static_cast<std::uint16_t>(BlockId::Sculk) == 326u);
    static_assert(sizeof(MfTerrainStructureDefinition) == 20u);
    static_assert(sizeof(MfTerrainStructureBlock) == 8u);
    static_assert(static_cast<std::uint16_t>(BlockId::Stonebrick) == 126u);
    static_assert(static_cast<std::uint16_t>(BlockId::Log) == 17u);
    static_assert(static_cast<std::uint16_t>(BlockId::Leaves) == 24u);
    static_assert(static_cast<std::uint16_t>(BlockId::Leaves2) == 202u);
    static_assert(static_cast<std::uint16_t>(BlockId::YellowFlower) == 50u);
    static_assert(static_cast<std::uint16_t>(BlockId::RedFlower) == 51u);
    static_assert(static_cast<std::uint16_t>(BlockId::BrownMushroom) == 52u);
    static_assert(static_cast<std::uint16_t>(BlockId::RedMushroom) == 53u);
    static_assert(static_cast<std::uint16_t>(BlockId::Cactus) == 99u);
    static_assert(static_cast<std::uint16_t>(BlockId::BlueIce) == 213u);
    static_assert(static_cast<std::uint16_t>(BlockId::CherryLog) == 306u);
    static_assert(static_cast<std::uint16_t>(BlockId::CherryLeaves) == 309u);
    static_assert(static_cast<std::uint16_t>(BlockId::MangroveLog) == 314u);
    static_assert(static_cast<std::uint16_t>(BlockId::MangroveLeaves) == 317u);
    static_assert(static_cast<std::uint16_t>(BlockId::MuddyMangroveRoots) == 320u);
    std::array<std::uint16_t, MINEFADE_TERRAIN_COLUMN_COUNT> customSurface{};
    std::array<std::uint16_t, MINEFADE_TERRAIN_COLUMN_COUNT> customFiller{};
    std::vector<std::uint16_t> builtBlocks(VoxelWorld::kChunkVolume, 0u);
    for (std::size_t i = 0; i < terrainColumns.size(); ++i) {
        terrainColumns[i].biome = 0u;
        terrainColumns[i].height = 40;
        terrainNoise[i] = MfTerrainNoiseColumn{};
        customSurface[i] = 400u;
        customFiller[i] = 401u;
    }
    assert(minefade_terrain_build_chunk(
        42u, 0, 0, 2u, terrainColumns.data(),
        static_cast<std::uint32_t>(terrainColumns.size()), terrainNoise.data(),
        static_cast<std::uint32_t>(terrainNoise.size()), customSurface.data(),
        customFiller.data(), static_cast<std::uint32_t>(customSurface.size()),
        builtBlocks.data(), static_cast<std::uint32_t>(builtBlocks.size())) == 1u);
    const auto voxelIndex = [](std::size_t x, std::size_t y, std::size_t z) {
        return (y * VoxelWorld::kChunkSize + z) * VoxelWorld::kChunkSize + x;
    };
    assert(builtBlocks[voxelIndex(8u, 40u, 8u)] == 400u);
    assert(builtBlocks[voxelIndex(8u, 39u, 8u)] == 401u);
    assert(builtBlocks[voxelIndex(8u, 35u, 8u)] == 1u);
    assert(minefade_terrain_place_vegetation(
        42u, 0, 0, terrainColumns.data(),
        static_cast<std::uint32_t>(terrainColumns.size()), builtBlocks.data(),
        static_cast<std::uint32_t>(builtBlocks.size())) == 1u);
    bool hasGroundCover = false;
    for (const std::uint16_t block : builtBlocks) {
        if (block == static_cast<std::uint16_t>(BlockId::YellowFlower) ||
            block == static_cast<std::uint16_t>(BlockId::RedFlower)) {
            hasGroundCover = true;
            break;
        }
    }
    assert(hasGroundCover);
    const MfTerrainStructureDefinition structureDefinition{
        0u, 1.0f, 0u, 1u, 0u, {0u, 0u, 0u}
    };
    const MfTerrainStructureBlock structureBlock{0, 2, 0, 500u};
    assert(minefade_terrain_place_structures(
        1u, -20, -18, terrainColumns.data(),
        static_cast<std::uint32_t>(terrainColumns.size()),
        &structureDefinition, 1u, &structureBlock, 1u,
        builtBlocks.data(), static_cast<std::uint32_t>(builtBlocks.size()), 1u) == 1u);
    assert(builtBlocks[voxelIndex(8u, 42u, 8u)] == 500u);
    assert(builtBlocks[voxelIndex(5u, 41u, 5u)] == 62u ||
           builtBlocks[voxelIndex(5u, 41u, 5u)] == 126u);
    for (std::size_t i = 0; i < terrainColumns.size(); ++i) {
        terrainColumns[i].biome = 4u; // ocean
        terrainColumns[i].height = 20;
        customSurface[i] = 0u;
        customFiller[i] = 0u;
    }
    assert(minefade_terrain_build_chunk(
        12u, 0, 0, 2u, terrainColumns.data(),
        static_cast<std::uint32_t>(terrainColumns.size()), terrainNoise.data(),
        static_cast<std::uint32_t>(terrainNoise.size()), customSurface.data(),
        customFiller.data(), static_cast<std::uint32_t>(customSurface.size()),
        builtBlocks.data(), static_cast<std::uint32_t>(builtBlocks.size())) == 1u);
    assert(builtBlocks[voxelIndex(4u, 20u, 4u)] == 12u);
    assert(builtBlocks[voxelIndex(4u, 21u, 4u)] == 9u);
    assert(builtBlocks[voxelIndex(4u, 34u, 4u)] == 9u);



    // Strict JSON parsing rejects duplicate keys, malformed nesting and invalid values.
    JsonValue parsedModJson;
    std::string jsonDiagnostic;
    const std::string modJson = R"({"id":"testmod:basalt","name":"Basalto","numbers":[1,2,3]})";
    assert(ParseJson(modJson, parsedModJson, jsonDiagnostic));
    assert(parsedModJson.Find("id") != nullptr);
    assert(*parsedModJson.Find("id")->String() == "testmod:basalt");
    assert(!ParseJson(R"({"id":"one","id":"two"})", parsedModJson, jsonDiagnostic));

    // MFMod v3 optional data sections may be absent, but a present malformed
    // section must fail the load instead of silently disabling that feature.
    const std::filesystem::path modJsonRoot = "/tmp/minefade-mod-v3-json-test";
    const std::filesystem::path modJsonPackage = modJsonRoot / "runtime_test";
    std::filesystem::remove_all(modJsonRoot);
    std::filesystem::create_directories(modJsonPackage / "data");
    {
        std::ofstream manifest(modJsonPackage / "manifest.json", std::ios::binary);
        const std::string gameplayContents =
            "id=runtime_test\nname=Runtime Test\nversion=1.0\nenabled=true\n";
        manifest << R"({"format":3,"id":"runtime_test","name":"Runtime Test","version":"1.0.0","engine_min":"1.1.5","engine_max":"1.1.99","entry":"data/gameplay.mfmod","description":"Runtime integrity fixture","capabilities":[],"dependencies":{},"files":{"data/gameplay.mfmod":{"size":59,"sha256":"55c1fb276f2c4a21f90454dc44f939fd850bba44f5df706ee0f7b56aa744259f"}}})";
        std::ofstream gameplay(modJsonPackage / "data" / "gameplay.mfmod", std::ios::binary);
        gameplay << gameplayContents;
    }
    std::vector<std::uint8_t> baseModAtlas(kBlockAtlasByteCount, 0u);
    std::vector<std::uint8_t> expandedModAtlas;
    int expandedModAtlasWidth = 0;
    int expandedModAtlasHeight = 0;
    std::string modRuntimeError;
    ModContentRegistry& modRegistry = ModContentRegistry::Instance();
    assert(modRegistry.Load(modJsonRoot, baseModAtlas.data(), baseModAtlas.size(),
        static_cast<int>(kBlockAtlasWidth), static_cast<int>(kBlockAtlasHeight),
        expandedModAtlas, expandedModAtlasWidth, expandedModAtlasHeight, modRuntimeError));
    modRegistry.Clear();
    {
        std::ofstream malformed(modJsonPackage / "data" / "blocks.json", std::ios::binary);
        assert(malformed.good());
        malformed << "{ invalid json";
    }
    const std::filesystem::path malformedBlocks = modJsonPackage / "data" / "blocks.json";
    assert(std::filesystem::is_regular_file(malformedBlocks));
    assert(std::filesystem::file_size(malformedBlocks) > 0u);
    JsonValue invalidOptionalJson;
    assert(!ParseJson("{ invalid json", invalidOptionalJson, jsonDiagnostic));
    const bool corruptedModAccepted = modRegistry.Load(modJsonRoot, baseModAtlas.data(), baseModAtlas.size(),
        static_cast<int>(kBlockAtlasWidth), static_cast<int>(kBlockAtlasHeight),
        expandedModAtlas, expandedModAtlasWidth, expandedModAtlasHeight, modRuntimeError);
    if (corruptedModAccepted) {
        std::cerr << "MFMod accepted corrupt data/blocks.json; diagnostic='"
                  << modRuntimeError << "' path='" << malformedBlocks.string() << "'\n";
    }
    assert(!corruptedModAccepted);
    assert(modRuntimeError.find("data/blocks.json") != std::string::npos);
    modRegistry.Clear();
    std::filesystem::remove_all(modJsonRoot);

    // Dynamic namespaced block IDs remain outside the 414 stable vanilla IDs.
    // The same registered block must survive mesh generation and MFVOX save/load.
    const std::size_t baseDefinitionCount = GetBlockDefinitionCount();
    ModBlockRegistration modBlock;
    modBlock.key = "testmod:basalt";
    modBlock.nameEs = "Basalto";
    modBlock.sound = "stone";
    modBlock.textureTop = "assets/textures/basalt.rgba";
    modBlock.textureSide = "assets/textures/basalt.rgba";
    modBlock.textureBottom = "assets/textures/basalt.rgba";
    modBlock.tileTop = 1242u;
    modBlock.tileSide = 1243u;
    modBlock.tileBottom = 1244u;
    modBlock.hardness = 3.0f;
    modBlock.flags = BlockCollidable | BlockOpaque | BlockPlaceable;
    modBlock.shape = BlockShape::Cube;
    BlockId modBlockId = BlockId::Air;
    assert(RegisterModBlock(modBlock, &modBlockId, &jsonDiagnostic));
    assert(static_cast<std::uint16_t>(modBlockId) >=
           static_cast<std::uint16_t>(BlockId::Count));
    assert(GetBlockDefinitionCount() == baseDefinitionCount + 1u);
    assert(GetBlockDefinition(modBlockId) != nullptr);
    assert(FindBlockDefinition("testmod:basalt") == GetBlockDefinition(modBlockId));
    assert(GetBlockDefinitionByIndex(GetBlockDefinitionCount() - 1u) != nullptr);

    VoxelWorld modBlockWorld(0x4d4f4433u);
    modBlockWorld.GenerateAround(8, 8, 0);
    assert(modBlockWorld.SetBlock(8, 80, 8, modBlockId));
    assert(modBlockWorld.GetBlock(8, 80, 8) == modBlockId);
    std::vector<WorldVertex> modBlockMesh;
    modBlockWorld.BuildMesh(modBlockMesh, 8, 8, 0);
    assert(!modBlockMesh.empty());
    const std::string modBlockSave = "/tmp/minefade-mod-block-smoke.mfworld";
    const Vec3 modBlockPlayer{8.0f, 82.0f, 8.0f};
    std::array<std::uint32_t, 36> modInventory{};
    assert(modBlockWorld.Save(modBlockSave, modBlockPlayer, modInventory));
    VoxelWorld modBlockLoaded;
    Vec3 modBlockLoadedPlayer{};
    std::array<std::uint32_t, 36> modLoadedInventory{};
    assert(modBlockLoaded.Load(modBlockSave, modBlockLoadedPlayer, modLoadedInventory));
    modBlockLoaded.GenerateAround(8, 8, 0);
    assert(modBlockLoaded.GetBlock(8, 80, 8) == modBlockId);

    // Corrupt a saved chunk coordinate: the loader must reject it before
    // publishing partially loaded world state or allowing world-coordinate overflow.
    const std::string badCoordinateSave = modBlockSave + ".bad-coordinate";
    std::filesystem::copy_file(modBlockSave, badCoordinateSave,
                               std::filesystem::copy_options::overwrite_existing);
    {
        std::fstream corrupt(badCoordinateSave, std::ios::binary | std::ios::in | std::ios::out);
        assert(corrupt.good());
        const std::streamoff chunkHeaderOffset = static_cast<std::streamoff>(
            8u + sizeof(std::uint32_t) * 2u + sizeof(Vec3) +
            sizeof(std::uint32_t) * 36u + sizeof(std::uint32_t));
        const std::int32_t invalidChunkCoordinate = 0x7fffffff;
        corrupt.seekp(chunkHeaderOffset);
        corrupt.write(reinterpret_cast<const char*>(&invalidChunkCoordinate),
                      sizeof(invalidChunkCoordinate));
        assert(corrupt.good());
    }
    VoxelWorld untouchedWorld(0x554e544fu);
    untouchedWorld.GenerateAround(8, 8, 0);
    const std::size_t untouchedBlockCount = untouchedWorld.CountNonAirBlocks();
    Vec3 untouchedPlayer{8.0f, 82.0f, 8.0f};
    std::array<std::uint32_t, 36> untouchedInventory{};
    assert(!untouchedWorld.Load(badCoordinateSave, untouchedPlayer, untouchedInventory));
    assert(untouchedWorld.CountNonAirBlocks() == untouchedBlockCount);
    std::filesystem::remove(badCoordinateSave);
    std::filesystem::remove(modBlockSave);
    ClearModBlockDefinitions();

    // Generator v3 landmarks must remain byte-for-byte deterministic for the
    // same seed, chunk and saved generation settings.
    VoxelWorld landmarkWorldA(0x564c4d33u, false, true);
    VoxelWorld landmarkWorldB(0x564c4d33u, false, true);
    landmarkWorldA.GenerateAround(8, 8, 0);
    landmarkWorldB.GenerateAround(8, 8, 0);
    for (int y = 0; y < VoxelWorld::kWorldHeight; ++y)
        for (int z = 0; z < VoxelWorld::kChunkSize; ++z)
            for (int x = 0; x < VoxelWorld::kChunkSize; ++x)
                assert(landmarkWorldA.GetBlock(x, y, z) ==
                       landmarkWorldB.GetBlock(x, y, z));

    // Inventory moves preserve quantities and durability. Equal stacks merge up
    // to the registered stack limit; splitting and dropping cannot create items.
    Inventory inventoryOps;
    inventoryOps.counts.fill(0u);
    inventoryOps.toolDurability.fill(0u);
    const auto dirtId = static_cast<std::uint16_t>(BlockId::Dirt);
    inventoryOps.counts[9] = static_cast<std::uint32_t>(dirtId) * 1000u + 20u;
    inventoryOps.counts[10] = static_cast<std::uint32_t>(dirtId) * 1000u + 60u;
    assert(inventoryOps.MoveOrMergeSlot(9u, 10u));
    assert(inventoryOps.counts[10] == static_cast<std::uint32_t>(dirtId) * 1000u + 64u);
    assert(inventoryOps.counts[9] == static_cast<std::uint32_t>(dirtId) * 1000u + 16u);
    assert(inventoryOps.SplitStack(9u, 11u));
    assert(inventoryOps.counts[9] == static_cast<std::uint32_t>(dirtId) * 1000u + 8u);
    assert(inventoryOps.counts[11] == static_cast<std::uint32_t>(dirtId) * 1000u + 8u);
    std::uint16_t removedId = 0u;
    assert(inventoryOps.RemoveFromSlot(11u, 3u, &removedId));
    assert(removedId == dirtId);
    assert(inventoryOps.counts[11] == static_cast<std::uint32_t>(dirtId) * 1000u + 5u);
    // A slot swap must carry the durability sidecar with the tool itself.
    const auto pickaxeId = static_cast<std::uint16_t>(BlockId::MinefadeIronPickaxe);
    inventoryOps.counts[12] = static_cast<std::uint32_t>(pickaxeId) * 1000u + 1u;
    inventoryOps.counts[13] = static_cast<std::uint32_t>(dirtId) * 1000u + 2u;
    inventoryOps.toolDurability[12] = 17u;
    assert(inventoryOps.MoveOrMergeSlot(12u, 13u));
    assert(inventoryOps.counts[12] == static_cast<std::uint32_t>(dirtId) * 1000u + 2u);
    assert(inventoryOps.counts[13] == static_cast<std::uint32_t>(pickaxeId) * 1000u + 1u);
    assert(inventoryOps.toolDurability[13] == 17u);
    assert(!inventoryOps.MoveOrMergeSlot(9u, 10u)); // The destination stack is full.
    assert(!inventoryOps.SplitStack(13u, 14u));     // Durable tools cannot be split.
    assert(!inventoryOps.RemoveFromSlot(9u, 100u, nullptr));

    // Phase 3 combat calculations are Rust-owned and preserve the previous
    // vanilla fallback and mod-armor mitigation curves.
    assert(std::abs(minefade_combat_mitigate_damage(10.0f, 0u, 4u) - 6.8f) < 0.001f);
    assert(std::abs(minefade_combat_mitigate_damage(10.0f, 20u, 4u) - 2.5f) < 0.001f);
    assert(minefade_combat_mitigate_damage(-1.0f, 0u, 0u) == 0.0f);

    Player swimmer;
    swimmer.fluidState = 1u;
    swimmer.Jump();
    assert(swimmer.verticalVelocity >= 3.8f);
    swimmer.fluidState = 0u;
    swimmer.grounded = true;
    swimmer.verticalVelocity = 0.0f;
    swimmer.Jump();
    assert(swimmer.verticalVelocity >= 7.2f);

    // Hostile entity hits have a short invulnerability window and apply a
    // collision-aware impulse instead of allowing frame-rate melee damage.
    VoxelWorld combatWorld(0x4D464445u, true, false);
    combatWorld.GenerateAround(8, 8, 1);
    const float combatGround = static_cast<float>(combatWorld.GetSurfaceHeight(8, 8)) + 1.0f;
    EntitySystem combatEntities;
    assert(combatEntities.SpawnModEntity(
        {8.0f, combatGround, 8.0f}, 64, 10.0f, 1.0f, true, combatWorld));
    const Vec3 combatOrigin{8.0f, combatGround + 0.7f, 8.0f};
    assert(combatEntities.DamageNearest(combatOrigin, {1.0f, 0.0f, 0.0f}, 4.0f, 1.0f));
    assert(combatEntities.Entities().front().hitCooldown > 0.0f);
    assert(combatEntities.Entities().front().knockbackVelocity.x > 0.0f);
    assert(!combatEntities.DamageNearest(combatOrigin, {1.0f, 0.0f, 0.0f}, 4.0f, 1.0f));
    Player combatPlayer;
    combatPlayer.position = {8.0f, combatGround, 8.0f};
    const float beforeKnockbackX = combatEntities.Entities().front().position.x;
    combatEntities.Update(combatWorld, combatPlayer, 0.05f);
    assert(combatEntities.Entities().front().position.x > beforeKnockbackX);

    // Passive animals can be carried by crouch-tapping and follow the player;
    // a second crouch-tap drops them safely back onto the terrain.
    EntitySystem carryEntities;
    assert(carryEntities.SpawnModEntity(
        {8.0f, combatGround, 8.0f}, 65, 5.0f, 0.0f, false, combatWorld));
    Player carrier;
    carrier.position = {8.0f, combatGround, 8.0f};
    carrier.yaw = 0.0f;
    assert(carryEntities.ToggleCarry(carrier, combatWorld));
    assert(carryEntities.Entities().front().carried);
    carryEntities.Update(combatWorld, carrier, 0.05f);
    assert(carryEntities.Entities().front().position.x > carrier.position.x);
    assert(carryEntities.ToggleCarry(carrier, combatWorld));
    assert(!carryEntities.Entities().front().carried);
    assert(carryEntities.Entities().front().grounded);

    // Phase 4: exercise the Rust fluid kernel through the actual C++ world
    // adapter. Legacy fluid block IDs remain unchanged in the save catalog.
    std::uint16_t nextFluid = 0u;
    assert(minefade_fluid_next_cell(
        0u, static_cast<std::uint16_t>(BlockId::Water), 0u,
        0u, 0u, 0u, 0u, &nextFluid) == 1u);
    assert(nextFluid == static_cast<std::uint16_t>(BlockId::FlowingWater));
    VoxelWorld fluidWorld(0x4D464445u, true, false);
    fluidWorld.GenerateAround(8, 8, 0);
    for (int x = 6; x <= 14; ++x)
        for (int z = 6; z <= 14; ++z)
            assert(fluidWorld.SetBlock(x, 79, z, BlockId::Stone));
    assert(fluidWorld.SetBlock(8, 80, 8, BlockId::Water));
    assert(fluidWorld.StepFluids(8, 80, 8, 2, 24u) > 0u);
    assert(fluidWorld.GetBlock(9, 80, 8) == BlockId::FlowingWater ||
           fluidWorld.GetBlock(7, 80, 8) == BlockId::FlowingWater ||
           fluidWorld.GetBlock(8, 80, 9) == BlockId::FlowingWater ||
           fluidWorld.GetBlock(8, 80, 7) == BlockId::FlowingWater);

    assert(fluidWorld.SetBlock(12, 85, 12, BlockId::Water));
    assert(fluidWorld.StepFluids(12, 85, 12, 1, 24u) > 0u);
    assert(fluidWorld.GetBlock(12, 84, 12) == BlockId::FlowingWater);
    assert(fluidWorld.SetBlock(13, 85, 12, BlockId::Water));
    assert(fluidWorld.SetBlock(12, 85, 12, BlockId::Lava));
    assert(fluidWorld.StepFluids(12, 85, 12, 1, 24u) > 0u);
    assert(fluidWorld.GetBlock(12, 85, 12) == BlockId::Obsidian);

    VoxelWorld world(123456u);
    // Exercise the exact default game seed and the same one-chunk spawn path
    // used by Engine::Initialise, not only arbitrary test seeds.
    VoxelWorld firstLaunchWorld(0x4D464445u);
    firstLaunchWorld.GenerateAround(8, 8, 0);
    Player firstLaunchPlayer;
    firstLaunchPlayer.position = {8.0f,
        static_cast<float>(firstLaunchWorld.GetSurfaceHeight(8, 8)) + 1.05f, 8.0f};
    assert(firstLaunchPlayer.ResolveSafeSpawn(firstLaunchWorld));
    assert(std::isfinite(firstLaunchPlayer.position.x));
    assert(std::isfinite(firstLaunchPlayer.position.y));
    assert(std::isfinite(firstLaunchPlayer.position.z));
    assert(firstLaunchPlayer.position.y > 0.0f);
    assert(!firstLaunchWorld.IsSolid(
        static_cast<int>(std::floor(firstLaunchPlayer.position.x)),
        static_cast<int>(std::floor(firstLaunchPlayer.position.y + 0.75f)),
        static_cast<int>(std::floor(firstLaunchPlayer.position.z))));

    VoxelWorld deterministic(123456u);
    world.GenerateAround(8, 8, 1);
    deterministic.GenerateAround(8, 8, 1);
    assert(world.GetSurfaceHeight(8, 8) == deterministic.GetSurfaceHeight(8, 8));
    std::size_t deepslateCount = 0u;
    for (int x = -16; x < 32; ++x) for (int z = -16; z < 32; ++z) {
        for (int y = 0; y < 17; ++y) {
            const BlockId id = world.GetBlock(x, y, z);
            if (id == BlockId::Deepslate || id == BlockId::DeepslateCoalOre ||
                id == BlockId::DeepslateIronOre || id == BlockId::DeepslateCopperOre ||
                id == BlockId::DeepslateGoldOre || id == BlockId::DeepslateRedstoneOre ||
                id == BlockId::DeepslateEmeraldOre || id == BlockId::DeepslateLapisOre ||
                id == BlockId::DeepslateDiamondOre) ++deepslateCount;
        }
    }
    assert(deepslateCount > 0u);
    assert(world.ChunkCount() == 9u);
    const int height = world.GetSurfaceHeight(8, 8);
    assert(height >= 3 && height < VoxelWorld::kWorldHeight);
    assert(world.IsSolid(8, height, 8));
    assert(!world.IsSolid(8, height + 1, 8));

    // Minimap samples are cached per chunk revision. Local edits invalidate
    // the summary; unrelated edits outside the 64x64 area do not invalidate
    // the map signature or change the historical world-save representation.
    MinimapSurfaceSample mapSample{};
    assert(world.GetMinimapSurfaceSample(8, 8, mapSample));
    assert(mapSample.height == world.GetSurfaceHeight(8, 8));
    // Clear any tree/foliage above this column so the test has a known top.
    for (int y = mapSample.height + 1; y < VoxelWorld::kWorldHeight; ++y)
        if (world.GetBlock(8, y, 8) != BlockId::Air)
            assert(world.SetBlock(8, y, 8, BlockId::Air));
    const std::uint64_t mapRegionBeforeEdit = world.MinimapRegionRevision(8, 8, 32);
    const std::uint64_t revisionBeforeMapEdit = world.WorldRevision();
    assert(world.SetBlock(8, mapSample.height + 1, 8, BlockId::Water));
    assert(world.WorldRevision() > revisionBeforeMapEdit);
    assert(world.MinimapRegionRevision(8, 8, 32) != mapRegionBeforeEdit);
    assert(world.GetMinimapSurfaceSample(8, 8, mapSample));
    assert(mapSample.water);
    assert(mapSample.height == world.GetSurfaceHeight(8, 8));
    const int cachedSurfaceHeight = mapSample.height;
    assert(world.SetBlock(8, cachedSurfaceHeight + 2, 8, BlockId::Stone));
    assert(world.GetMinimapSurfaceSample(8, 8, mapSample));
    assert(mapSample.height == cachedSurfaceHeight + 2);
    assert(mapSample.surfaceBlock == BlockId::Stone);
    // Restore the test column so later ray-placement checks see their original
    // surface and remain independent of this minimap cache scenario.
    assert(world.SetBlock(8, cachedSurfaceHeight + 2, 8, BlockId::Air));

    // Keep the remote-chunk invalidation check isolated so the primary
    // save/load fixture retains its exact original nine-chunk layout.
    VoxelWorld farRegionWorld(0x4d415052u);
    farRegionWorld.GenerateAround(8, 8, 1);
    const std::uint64_t localMapSignature = farRegionWorld.MinimapRegionRevision(8, 8, 32);
    farRegionWorld.GenerateAround(104, 8, 0);
    const BlockId farBlock = farRegionWorld.GetBlock(104, 80, 8);
    assert(farRegionWorld.SetBlock(104, 80, 8,
        farBlock == BlockId::Air ? BlockId::Stone : BlockId::Air));
    assert(farRegionWorld.MinimapRegionRevision(8, 8, 32) == localMapSignature);


    assert(world.SetBlock(8, height + 5, 8, BlockId::Stone));
    Vec3 broken{};
    BlockId brokenType = BlockId::Air;
    assert(world.BreakRay({8.5f, static_cast<float>(height) + 7.5f, 8.5f},
                          {0.0f, -1.0f, 0.0f}, 5.0f, &broken, &brokenType));
    assert(brokenType == BlockId::Stone);
    assert(world.GetBlock(8, height + 5, 8) == BlockId::Air);
    assert(world.SetBlock(8, height + 5, 8, BlockId::Bedrock));
    assert(!world.BreakRay({8.5f, static_cast<float>(height) + 7.5f, 8.5f},
                           {0.0f, -1.0f, 0.0f}, 5.0f));
    assert(world.GetBlock(8, height + 5, 8) == BlockId::Bedrock);
    assert(world.SetBlock(8, height + 5, 8, BlockId::Portal));
    assert(!world.BreakRay({8.5f, static_cast<float>(height) + 7.5f, 8.5f},
                           {0.0f, -1.0f, 0.0f}, 5.0f));
    assert(world.GetBlock(8, height + 5, 8) == BlockId::Portal);
    assert(world.SetBlock(8, height + 5, 8, BlockId::Air));
    // Biome decoration and rivers may legitimately occupy this cell in the new terrain.
    assert(world.SetBlock(8, height + 1, 8, BlockId::Air));
    assert(world.PlaceRay({8.5f, static_cast<float>(height) + 7.5f, 8.5f},
                          {0.0f, -1.0f, 0.0f}, 30.0f, BlockId::Dirt));
    assert(world.GetBlock(8, height + 1, 8) == BlockId::Dirt);

    std::vector<WorldVertex> mesh;
    world.BuildMesh(mesh);
    assert(!mesh.empty());
    assert(mesh.size() % 3u == 0u);
    // A 4x4x4 opaque stone volume inside one chunk must collapse to six
    // greedy rectangles (36 vertices), not 384 individual block faces.
    VoxelWorld greedyWorld(0x47524545u);
    greedyWorld.GenerateAround(8, 8, 0);
    std::vector<WorldVertex> greedyBefore;
    greedyWorld.BuildMesh(greedyBefore, 8, 8, 0);
    for (int y = 80; y < 84; ++y)
        for (int z = 4; z < 8; ++z)
            for (int x = 4; x < 8; ++x)
                assert(greedyWorld.SetBlock(x, y, z, BlockId::Stone));
    std::vector<WorldVertex> greedyAfter;
    greedyWorld.BuildMesh(greedyAfter, 8, 8, 0);
    assert(greedyAfter.size() == greedyBefore.size() + 36u);
    std::vector<WorldVertex> greedyTransparent;
    std::vector<ChunkMeshRange> greedyRanges;
    std::vector<WorldVertex> greedyOpaque;
    greedyWorld.BuildMesh(greedyOpaque, 8, 8, 0, &greedyTransparent, &greedyRanges);
    assert(greedyRanges.size() == 1u);
    assert(greedyRanges[0].chunkX == 0 && greedyRanges[0].chunkZ == 0);
    assert(greedyRanges[0].opaqueFirst == 0u);
    assert(greedyRanges[0].opaqueCount == greedyOpaque.size());
    assert(greedyRanges[0].lodLevel == 0);
    assert(greedyOpaque.size() >= 36u);
    assert(greedyRanges[0].revision > 0u);

    // Two solid blocks touching across a chunk seam must share no internal
    // face. Removing one block must expose exactly the neighbour's missing face.
    VoxelWorld seamWorld(0x5345414du);
    seamWorld.GenerateAround(8, 8, 1);
    assert(seamWorld.SetBlock(15, 80, 8, BlockId::Air));
    assert(seamWorld.SetBlock(16, 80, 8, BlockId::Air));
    assert(seamWorld.SetBlock(15, 80, 8, BlockId::Stone));
    assert(seamWorld.SetBlock(16, 80, 8, BlockId::Stone));
    std::vector<WorldVertex> seamMesh;
    std::vector<ChunkMeshRange> seamRanges;
    seamWorld.BuildMesh(seamMesh, 8, 8, 1, nullptr, &seamRanges);
    const auto hasVerticalFaceAt = [](const std::vector<WorldVertex>& vertices,
                                      float x, float minY, float maxY, float normalX) {
        for (std::size_t i = 0; i + 2u < vertices.size(); i += 3u) {
            const WorldVertex& a = vertices[i];
            const WorldVertex& b = vertices[i + 1u];
            const WorldVertex& c = vertices[i + 2u];
            if (std::abs(a.x - x) < 0.001f && std::abs(b.x - x) < 0.001f &&
                std::abs(c.x - x) < 0.001f && a.nx * normalX > 0.9f &&
                b.nx * normalX > 0.9f && c.nx * normalX > 0.9f &&
                a.y >= minY && a.y <= maxY && b.y >= minY && b.y <= maxY &&
                c.y >= minY && c.y <= maxY &&
                a.z >= 8.0f && a.z <= 9.0f && b.z >= 8.0f && b.z <= 9.0f &&
                c.z >= 8.0f && c.z <= 9.0f) return true;
        }
        return false;
    };
    assert(!hasVerticalFaceAt(seamMesh, 16.0f, 80.0f, 81.0f, 1.0f));
    assert(!hasVerticalFaceAt(seamMesh, 16.0f, 80.0f, 81.0f, -1.0f));
    assert(seamWorld.SetBlock(16, 80, 8, BlockId::Air));
    seamWorld.BuildMesh(seamMesh, 8, 8, 1, nullptr, &seamRanges);
    assert(hasVerticalFaceAt(seamMesh, 16.0f, 80.0f, 81.0f, 1.0f));
    assert(seamWorld.SetBlock(16, 80, 8, BlockId::Stone));
    seamWorld.BuildMesh(seamMesh, 8, 8, 1, nullptr, &seamRanges);
    assert(!hasVerticalFaceAt(seamMesh, 16.0f, 80.0f, 81.0f, 1.0f));

    // Repeated block removal/replacement must never leave stale faces in the
    // cached chunk mesh after hundreds of edits at a chunk boundary.
    for (int edit = 0; edit < 64; ++edit) {
        assert(seamWorld.SetBlock(16, 80, 8, BlockId::Air));
        seamWorld.BuildMesh(seamMesh, 8, 8, 1, nullptr, &seamRanges);
        assert(hasVerticalFaceAt(seamMesh, 16.0f, 80.0f, 81.0f, 1.0f));
        assert(!hasVerticalFaceAt(seamMesh, 16.0f, 80.0f, 81.0f, -1.0f));
        assert(seamWorld.SetBlock(16, 80, 8, BlockId::Stone));
        seamWorld.BuildMesh(seamMesh, 8, 8, 1, nullptr, &seamRanges);
        assert(!hasVerticalFaceAt(seamMesh, 16.0f, 80.0f, 81.0f, 1.0f));
        assert(!hasVerticalFaceAt(seamMesh, 16.0f, 80.0f, 81.0f, -1.0f));
    }

    // Repeat the seam visibility test on the Z axis. This catches face winding
    // and halo-index mistakes that an X-only test cannot detect.
    const auto hasDepthFaceAt = [](const std::vector<WorldVertex>& vertices,
                                   float z, float minY, float maxY, float normalZ) {
        for (std::size_t i = 0; i + 2u < vertices.size(); i += 3u) {
            const WorldVertex& a = vertices[i];
            const WorldVertex& b = vertices[i + 1u];
            const WorldVertex& d = vertices[i + 2u];
            if (std::abs(a.z - z) < 0.001f && std::abs(b.z - z) < 0.001f &&
                std::abs(d.z - z) < 0.001f && a.nz * normalZ > 0.9f &&
                b.nz * normalZ > 0.9f && d.nz * normalZ > 0.9f &&
                a.y >= minY && a.y <= maxY && b.y >= minY && b.y <= maxY &&
                d.y >= minY && d.y <= maxY &&
                a.x >= 8.0f && a.x <= 9.0f && b.x >= 8.0f && b.x <= 9.0f &&
                d.x >= 8.0f && d.x <= 9.0f) return true;
        }
        return false;
    };
    assert(seamWorld.SetBlock(8, 80, 15, BlockId::Air));
    assert(seamWorld.SetBlock(8, 80, 16, BlockId::Air));
    assert(seamWorld.SetBlock(8, 80, 15, BlockId::Stone));
    assert(seamWorld.SetBlock(8, 80, 16, BlockId::Stone));
    seamWorld.BuildMesh(seamMesh, 8, 8, 1, nullptr, &seamRanges);
    assert(!hasDepthFaceAt(seamMesh, 16.0f, 80.0f, 81.0f, 1.0f));
    assert(!hasDepthFaceAt(seamMesh, 16.0f, 80.0f, 81.0f, -1.0f));
    assert(seamWorld.SetBlock(8, 80, 16, BlockId::Air));
    seamWorld.BuildMesh(seamMesh, 8, 8, 1, nullptr, &seamRanges);
    assert(hasDepthFaceAt(seamMesh, 16.0f, 80.0f, 81.0f, 1.0f));

    // A second mesh collection without world edits must reuse every cached
    // chunk revision, including the visible outer border (the old renderer
    // rebuilt that ring unconditionally and stalled exploration).
    const std::uint64_t initialGreedyRevision = greedyRanges[0].revision;
    std::vector<WorldVertex> cachedOpaque;
    std::vector<WorldVertex> cachedTransparent;
    std::vector<ChunkMeshRange> cachedRanges;
    greedyWorld.BuildMesh(cachedOpaque, 8, 8, 0, &cachedTransparent, &cachedRanges);
    assert(cachedRanges.size() == 1u);
    assert(cachedRanges[0].revision == initialGreedyRevision);
    assert(cachedOpaque.size() == greedyOpaque.size());
    assert(cachedTransparent.size() == greedyTransparent.size());

    // Frame-budgeted startup: the first pass emits the nearest chunk only,
    // then fills the visible square over subsequent passes without rebuilding
    // previously completed chunks.
    VoxelWorld budgetWorld(0x42554447u);
    budgetWorld.GenerateAround(8, 8, 1);
    std::vector<WorldVertex> budgetOpaque;
    std::vector<WorldVertex> budgetTransparent;
    std::vector<ChunkMeshRange> budgetRanges;
    assert(budgetWorld.HasPendingMeshBuild(8, 8, 1));
    budgetWorld.BuildMesh(budgetOpaque, 8, 8, 1,
                          &budgetTransparent, &budgetRanges, 1u);
    assert(budgetRanges.size() == 1u);
    const auto firstBudgetRevision = budgetRanges.front().revision;
    assert(budgetWorld.HasPendingMeshBuild(8, 8, 1));
    for (int frame = 0; frame < 10 &&
         budgetWorld.HasPendingMeshBuild(8, 8, 1); ++frame) {
        budgetWorld.BuildMesh(budgetOpaque, 8, 8, 1,
                              &budgetTransparent, &budgetRanges, 1u);
        assert(budgetRanges.size() == static_cast<std::size_t>(frame + 2));
        assert(budgetRanges.front().revision == firstBudgetRevision);
    }
    assert(budgetRanges.size() == 9u);
    assert(!budgetWorld.HasPendingMeshBuild(8, 8, 1));

    VoxelWorld revisionWorld(0x52455631u);
    revisionWorld.GenerateAround(8, 8, 1);
    std::vector<WorldVertex> revisionOpaque;
    std::vector<WorldVertex> revisionTransparent;
    std::vector<ChunkMeshRange> revisionRanges;
    revisionWorld.BuildMesh(revisionOpaque, 8, 8, 1, &revisionTransparent, &revisionRanges);
    assert(revisionRanges.size() == 9u);
    std::array<std::uint64_t, 9> beforeRevisions{};
    for (const ChunkMeshRange& range : revisionRanges) {
        const auto index = static_cast<std::size_t>(
            (range.chunkX + 1) * 3 + (range.chunkZ + 1));
        beforeRevisions[index] = range.revision;
    }
    revisionWorld.BuildMesh(revisionOpaque, 8, 8, 1, &revisionTransparent, &revisionRanges);
    for (std::size_t i = 0; i < revisionRanges.size(); ++i)
        assert(revisionRanges[i].revision == beforeRevisions[i]);

    // Editing one interior chunk must increment only that chunk's revision;
    // unrelated chunks retain their GPU buffers.
    const int revisionGround = revisionWorld.GetSurfaceHeight(8, 8);
    assert(revisionWorld.SetBlock(8, VoxelWorld::kWorldHeight - 1, 8, BlockId::Stone));
    revisionWorld.BuildMesh(revisionOpaque, 8, 8, 1, &revisionTransparent, &revisionRanges);
    bool centreRevisionAdvanced = false;
    for (const ChunkMeshRange& range : revisionRanges) {
        if (range.chunkX == 0 && range.chunkZ == 0) {
            assert(range.revision > beforeRevisions[4]);
            centreRevisionAdvanced = true;
        } else {
            const auto index = static_cast<std::size_t>(
                (range.chunkX + 1) * 3 + (range.chunkZ + 1));
            assert(range.revision == beforeRevisions[index]);
        }
    }
    assert(centreRevisionAdvanced);

    // Every emitted terrain triangle must contain finite attributes, a unit
    // normal, non-degenerate winding consistent with that normal, and a valid
    // catalog tile. This catches broken face order and atlas references.
    const auto validateWorldMesh = [](const std::vector<WorldVertex>& vertices) {
        assert(vertices.size() % 3u == 0u);
        for (const WorldVertex& vertex : vertices) {
            assert(std::isfinite(vertex.x) && std::isfinite(vertex.y) && std::isfinite(vertex.z));
            assert(std::isfinite(vertex.nx) && std::isfinite(vertex.ny) && std::isfinite(vertex.nz));
            assert(std::isfinite(vertex.u) && std::isfinite(vertex.v));
            const float normalLength = std::sqrt(vertex.nx * vertex.nx +
                vertex.ny * vertex.ny + vertex.nz * vertex.nz);
            assert(normalLength > 0.98f && normalLength < 1.02f);
            assert(vertex.atlasTile >= 0.0f);
            assert(vertex.atlasTile < static_cast<float>(GetBlockDefinitionCount() * 3u));
        }
        for (std::size_t i = 0; i + 2u < vertices.size(); i += 3u) {
            const WorldVertex& a = vertices[i];
            const WorldVertex& b = vertices[i + 1u];
            const WorldVertex& c = vertices[i + 2u];
            const float abx = b.x - a.x, aby = b.y - a.y, abz = b.z - a.z;
            const float acx = c.x - a.x, acy = c.y - a.y, acz = c.z - a.z;
            const float nx = aby * acz - abz * acy;
            const float ny = abz * acx - abx * acz;
            const float nz = abx * acy - aby * acx;
            const float area = std::sqrt(nx * nx + ny * ny + nz * nz);
            assert(area > 0.00001f);
            assert(nx * a.nx + ny * a.ny + nz * a.nz > 0.00001f);
            assert(nx * b.nx + ny * b.ny + nz * b.nz > 0.00001f);
            assert(nx * c.nx + ny * c.ny + nz * c.nz > 0.00001f);
        }
    };
    validateWorldMesh(revisionOpaque);
    validateWorldMesh(revisionTransparent);

    // All visible distances use the same full voxel mesh: caves, lower
    // blocks and overhangs must not disappear into a heightfield silhouette.
    VoxelWorld lodWorld(0x4c4f4431u);
    lodWorld.GenerateAround(8, 8, 4);
    std::vector<WorldVertex> lodMesh;
    std::vector<WorldVertex> farTransparentMesh;
    std::vector<ChunkMeshRange> lodRanges;
    lodWorld.BuildMesh(lodMesh, 8, 8, 4, &farTransparentMesh, &lodRanges);
    assert(lodRanges.size() == 81u);
    for (const ChunkMeshRange& range : lodRanges) assert(range.lodLevel == 0);

    // Create two separated stone layers in a distant chunk. A heightfield LOD
    // would retain only the upper layer and silently discard the lower one.
    for (int y = 0; y < VoxelWorld::kWorldHeight; ++y) {
        assert(lodWorld.SetBlock(64, y, 8, BlockId::Air));
        assert(lodWorld.SetBlock(65, y, 8, BlockId::Air));
        assert(lodWorld.SetBlock(66, y, 8, BlockId::Air));
    }
    assert(lodWorld.SetBlock(64, 20, 8, BlockId::Stone));
    assert(lodWorld.SetBlock(64, 50, 8, BlockId::Stone));
    assert(lodWorld.SetBlock(65, 34, 8, BlockId::Water));
    assert(lodWorld.SetBlock(66, 34, 8, BlockId::Water));
    lodWorld.BuildMesh(lodMesh, 8, 8, 4, &farTransparentMesh, &lodRanges);

    const auto hasTopSurface = [](const std::vector<WorldVertex>& vertices,
                                  std::size_t first, std::size_t count,
                                  float topY, float minX, float maxX) {
        const std::size_t end = std::min(vertices.size(), first + count);
        for (std::size_t i = first; i < end; ++i) {
            const WorldVertex& vertex = vertices[i];
            if (std::abs(vertex.y - topY) < 0.001f && vertex.ny > 0.9f &&
                vertex.x >= minX - 0.001f && vertex.x <= maxX + 0.001f &&
                vertex.z >= 8.0f - 0.001f && vertex.z <= 9.0f + 0.001f) return true;
        }
        return false;
    };
    bool lowerLayerVisible = false;
    bool upperLayerVisible = false;
    bool farWaterSurfaceVisible = false;
    bool sharedWaterFaceMissing = true;
    for (const ChunkMeshRange& range : lodRanges) {
        if (range.chunkX != 4 || range.chunkZ != 0) continue;
        lowerLayerVisible = hasTopSurface(lodMesh, range.opaqueFirst,
            range.opaqueCount, 21.0f, 64.0f, 65.0f);
        upperLayerVisible = hasTopSurface(lodMesh, range.opaqueFirst,
            range.opaqueCount, 51.0f, 64.0f, 65.0f);
        for (std::size_t i = range.transparentFirst;
             i < range.transparentFirst + range.transparentCount; ++i) {
            const WorldVertex& vertex = farTransparentMesh[i];
            if (std::abs(vertex.y - 35.0f) < 0.001f && vertex.ny > 0.9f &&
                vertex.r < -0.5f && vertex.x >= 65.0f && vertex.x <= 66.0f &&
                vertex.z >= 8.0f && vertex.z <= 9.0f) farWaterSurfaceVisible = true;
            if (std::abs(vertex.x - 66.0f) < 0.001f && std::abs(vertex.nx) > 0.9f &&
                vertex.y >= 34.0f && vertex.y <= 35.0f &&
                vertex.z >= 8.0f && vertex.z <= 9.0f) sharedWaterFaceMissing = false;
        }
    }
    assert(lowerLayerVisible && upperLayerVisible);
    assert(farWaterSurfaceVisible);
    assert(sharedWaterFaceMissing);

    // Water must not draw its shared interface through a fully opaque block.
    // Keep the solid block's visible face, hide only the touching water face,
    // and retain the exposed water surface and far side.
    VoxelWorld waterWallWorld(0x57414c4cu);
    waterWallWorld.GenerateAround(8, 8, 0);
    for (int y = 48; y <= 52; ++y)
        for (int z = 7; z <= 9; ++z)
            for (int x = 7; x <= 10; ++x)
                assert(waterWallWorld.SetBlock(x, y, z, BlockId::Air));
    assert(waterWallWorld.SetBlock(8, 50, 8, BlockId::Stone));
    assert(waterWallWorld.SetBlock(9, 50, 8, BlockId::Water));
    std::vector<WorldVertex> wallOpaque, wallTransparent;
    waterWallWorld.BuildMesh(wallOpaque, 8, 8, 0, &wallTransparent);
    const auto hasWallFace = [](const std::vector<WorldVertex>& mesh,
                                float xPlane, float normalX,
                                float minY, float maxY,
                                float minZ, float maxZ) {
        return std::any_of(mesh.begin(), mesh.end(), [&](const WorldVertex& vertex) {
            return std::abs(vertex.x - xPlane) < 0.001f &&
                vertex.nx * normalX > 0.9f &&
                vertex.y >= minY - 0.001f && vertex.y <= maxY + 0.001f &&
                vertex.z >= minZ - 0.001f && vertex.z <= maxZ + 0.001f;
        });
    };
    assert(hasWallFace(wallOpaque, 9.0f, 1.0f, 50.0f, 51.0f, 8.0f, 9.0f));
    assert(!hasWallFace(wallTransparent, 9.0f, -1.0f, 50.0f, 51.0f, 8.0f, 9.0f));
    assert(hasWallFace(wallTransparent, 10.0f, 1.0f, 50.0f, 51.0f, 8.0f, 9.0f));
    const bool waterTopVisible = std::any_of(
        wallTransparent.begin(), wallTransparent.end(), [](const WorldVertex& vertex) {
            return std::abs(vertex.y - 51.0f) < 0.001f && vertex.ny > 0.9f &&
                vertex.r < -0.5f && vertex.x >= 9.0f && vertex.x <= 10.0f &&
                vertex.z >= 8.0f && vertex.z <= 9.0f;
        });
    assert(waterTopVisible);

    // Optional LOD uses three distance rings but keeps both separated terrain
    // layers and fluid surfaces in the far chunk. Turning it off restores LOD0.
    lodWorld.BuildMesh(lodMesh, 8, 8, 4, &farTransparentMesh, &lodRanges,
                       0u, true, true);
    bool sawLod0 = false, sawLod1 = false, sawLod2 = false;
    bool lodFarLowerLayerVisible = false, lodFarUpperLayerVisible = false;
    bool lodFarWaterVisible = false;
    for (const ChunkMeshRange& range : lodRanges) {
        sawLod0 = sawLod0 || range.lodLevel == 0;
        sawLod1 = sawLod1 || range.lodLevel == 1;
        sawLod2 = sawLod2 || range.lodLevel == 2;
        if (range.chunkX == 4 && range.chunkZ == 0) {
            lodFarLowerLayerVisible = hasTopSurface(lodMesh, range.opaqueFirst,
                range.opaqueCount, 21.0f, 64.0f, 65.0f);
            lodFarUpperLayerVisible = hasTopSurface(lodMesh, range.opaqueFirst,
                range.opaqueCount, 51.0f, 64.0f, 65.0f);
            for (std::size_t i = range.transparentFirst;
                 i < range.transparentFirst + range.transparentCount; ++i) {
                const WorldVertex& vertex = farTransparentMesh[i];
                if (std::abs(vertex.y - 35.0f) < 0.001f && vertex.ny > 0.9f &&
                    vertex.r < -0.5f && vertex.x >= 65.0f && vertex.x <= 66.0f)
                    lodFarWaterVisible = true;
            }
        }
    }
    assert(sawLod0 && sawLod1 && sawLod2);
    assert(lodFarLowerLayerVisible && lodFarUpperLayerVisible);
    assert(lodFarWaterVisible);
    lodWorld.BuildMesh(lodMesh, 8, 8, 4, &farTransparentMesh, &lodRanges,
                       0u, true, false);
    for (const ChunkMeshRange& range : lodRanges) assert(range.lodLevel == 0);

    // Frustum AABB tests use a simple [-4,+4] cube around the camera.
    CameraFrustum testFrustum;
    testFrustum.valid = true;
    testFrustum.planes = {{
        { 1.0f, 0.0f, 0.0f, 4.0f}, {-1.0f, 0.0f, 0.0f, 4.0f},
        { 0.0f, 1.0f, 0.0f, 4.0f}, { 0.0f,-1.0f, 0.0f, 4.0f},
        { 0.0f, 0.0f, 1.0f, 4.0f}, { 0.0f, 0.0f,-1.0f, 4.0f}
    }};
    assert(testFrustum.IntersectsAabb(-1.0f,-1.0f,-1.0f,1.0f,1.0f,1.0f));
    assert(!testFrustum.IntersectsAabb(8.0f,0.0f,0.0f,10.0f,1.0f,1.0f));
    assert(!testFrustum.IntersectsAabb(-1.0f,-1.0f,8.0f,1.0f,1.0f,10.0f));

    // A partial opaque shape must not erase the entire neighbouring cube face.
    VoxelWorld shapeWorld(0x53484150u);
    shapeWorld.GenerateAround(8, 8, 0);
    for (int z = 6; z <= 10; ++z)
        for (int x = 6; x <= 11; ++x)
            assert(shapeWorld.SetBlock(x, 50, z, BlockId::Air));
    assert(shapeWorld.SetBlock(8, 50, 8, BlockId::Stone));
    assert(shapeWorld.SetBlock(9, 50, 8, BlockId::StoneSlab));
    std::vector<WorldVertex> shapeMesh;
    shapeWorld.BuildMesh(shapeMesh, 8, 8, 0);
    const auto hasUpperEastFace = [&shapeMesh]() {
        return std::any_of(shapeMesh.begin(), shapeMesh.end(), [](const WorldVertex& vertex) {
            return std::abs(vertex.x - 9.0f) < 0.001f &&
                   vertex.nx > 0.9f && vertex.y > 50.75f;
        });
    };
    assert(hasUpperEastFace());
    assert(shapeWorld.SetBlock(9, 50, 8, BlockId::Stone));
    shapeWorld.BuildMesh(shapeMesh, 8, 8, 0);
    assert(!hasUpperEastFace());

    // Exercise the actual 1-chunk mobile path: CPU meshing completes off-thread,
    // then the render-side poll publishes the cached section on a later tick.
    VoxelWorld asyncMeshWorld(0x4153594eu);
    asyncMeshWorld.GenerateAround(8, 8, 0);
    std::vector<WorldVertex> asyncScratch;
    std::vector<ChunkMeshView> asyncViews;
    bool asyncMeshReady = false;
    for (int attempt = 0; attempt < 1000 && !asyncMeshReady; ++attempt) {
        asyncMeshWorld.BuildMesh(asyncScratch, 8, 8, 0, nullptr, nullptr, 1u, false);
        asyncMeshWorld.GetChunkMeshViews(8, 8, 0, asyncViews);
        asyncMeshReady = !asyncViews.empty() && asyncViews.front().revision > 0u &&
            asyncViews.front().opaque != nullptr && !asyncViews.front().opaque->empty();
        if (!asyncMeshReady) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    assert(asyncMeshReady);

    // A generated but excluded chunk must not hide the last visible ring's
    // boundary surfaces, as if its neighbour were unloaded.
    VoxelWorld edgeWorld(0x45444745u);
    edgeWorld.GenerateAround(8, 8, 1);
    for (int y = 80; y < 84; ++y)
        for (int z = 4; z < 8; ++z)
            for (int x = 15; x < 16; ++x)
                assert(edgeWorld.SetBlock(x, y, z, BlockId::Stone));
    std::vector<WorldVertex> edgeMesh;
    edgeWorld.BuildMesh(edgeMesh, 8, 8, 0);
    assert(edgeMesh.size() >= 36u);

    // Partial opaque shapes must not cull a neighbouring full cube face.
    // A slab occupies only half the cell, so the stone's +X face must remain.
    VoxelWorld partialOcclusionWorld(0x50415254u);
    partialOcclusionWorld.GenerateAround(8, 8, 0);
    assert(partialOcclusionWorld.SetBlock(8, 80, 8, BlockId::Stone));
    assert(partialOcclusionWorld.SetBlock(9, 80, 8, BlockId::StoneSlab));
    std::vector<WorldVertex> partialOcclusionMesh;
    partialOcclusionWorld.BuildMesh(partialOcclusionMesh, 8, 8, 0);
    const auto countPositiveXFaceTriangles = [](const std::vector<WorldVertex>& vertices,
                                                 float planeX) {
        std::size_t triangles = 0u;
        for (std::size_t i = 0; i + 2u < vertices.size(); i += 3u) {
            const WorldVertex& a = vertices[i];
            const WorldVertex& b = vertices[i + 1u];
            const WorldVertex& c = vertices[i + 2u];
            const bool onPlane = std::abs(a.x - planeX) < 0.0001f &&
                std::abs(b.x - planeX) < 0.0001f &&
                std::abs(c.x - planeX) < 0.0001f;
            const bool positiveNormal = a.nx > 0.99f && b.nx > 0.99f && c.nx > 0.99f;
            const float maximumY = std::max({a.y, b.y, c.y});
            if (onPlane && positiveNormal && maximumY > 80.9f) ++triangles;
        }
        return triangles;
    };
    assert(countPositiveXFaceTriangles(partialOcclusionMesh, 9.0f) == 2u);

    // Replacing the slab with a complete opaque cube must remove that internal
    // shared face, not leave a z-fighting surface inside the solid volume.
    assert(partialOcclusionWorld.SetBlock(9, 80, 8, BlockId::Stone));
    partialOcclusionMesh.clear();
    partialOcclusionWorld.BuildMesh(partialOcclusionMesh, 8, 8, 0);
    assert(countPositiveXFaceTriangles(partialOcclusionMesh, 9.0f) == 0u);

    std::vector<WorldVertex> transparentMesh;
    world.SetBlock(8, height + 8, 8, BlockId::Water);
    world.BuildMesh(mesh, 8, 8, 1, &transparentMesh);
    assert(!transparentMesh.empty());
    world.SetBlock(8, height + 8, 8, BlockId::Air);
    world.BuildMesh(mesh);

    const std::string path = (std::filesystem::temp_directory_path() / "minefade-native-world-test.mfworld").string();
    const Vec3 savedPlayer{8.25f, static_cast<float>(height) + 1.1f, 8.5f};
    const std::array<std::uint32_t, 36> inventory{
        static_cast<std::uint32_t>(BlockId::SeaLantern) * 1000u + 16u,
        static_cast<std::uint32_t>(BlockId::Dirt) * 1000u + 4u, 0u,0u,0u,0u,0u,0u,0u};
    assert(world.Save(path, savedPlayer, inventory));
    assert(world.GenerationVersion() == VoxelWorld::kCurrentGenerationVersion);
    std::ifstream savedFile(path, std::ios::binary);
    assert(savedFile.good());
    const std::vector<char> savedBytes(
        (std::istreambuf_iterator<char>(savedFile)), std::istreambuf_iterator<char>());
    assert(savedBytes.size() > 16u);
    assert(std::memcmp(savedBytes.data(), "MFVOX004", 8u) == 0);
    std::uint32_t persistedGenerationVersion = 0u;
    std::memcpy(&persistedGenerationVersion, savedBytes.data() + 12u,
                sizeof(persistedGenerationVersion));
    assert(persistedGenerationVersion == VoxelWorld::kCurrentGenerationVersion);

    // MFVOX004 files from the previous V4 generator remain readable. Their
    // saved voxels are preserved, while new chunks after loading use V1.
    std::vector<char> oldV4Bytes = savedBytes;
    const std::uint32_t oldV4Metadata = 4u;
    std::memcpy(oldV4Bytes.data() + 12u, &oldV4Metadata, sizeof(oldV4Metadata));
    const std::string oldV4Path = path + ".old-v4";
    {
        std::ofstream oldV4File(oldV4Path, std::ios::binary | std::ios::trunc);
        assert(oldV4File.good());
        oldV4File.write(oldV4Bytes.data(), static_cast<std::streamsize>(oldV4Bytes.size()));
        assert(oldV4File.good());
    }
    VoxelWorld oldV4Loaded(2u);
    Vec3 oldV4Player{};
    std::array<std::uint32_t, 36> oldV4Inventory{};
    assert(oldV4Loaded.Load(oldV4Path, oldV4Player, oldV4Inventory));
    assert(oldV4Loaded.GenerationVersion() == 4u);
    oldV4Loaded.GenerateAround(8, 8, 0);
    assert(oldV4Loaded.GetBlock(8, height + 1, 8) == world.GetBlock(8, height + 1, 8));
    std::filesystem::remove(oldV4Path);

    // A v3 save is the v4 header with only the new generation-version field removed.
    std::vector<char> v3Bytes;
    constexpr char v3Magic[8] = {'M','F','V','O','X','0','0','3'};
    v3Bytes.insert(v3Bytes.end(), std::begin(v3Magic), std::end(v3Magic));
    v3Bytes.insert(v3Bytes.end(), savedBytes.begin() + 8, savedBytes.begin() + 12);
    v3Bytes.insert(v3Bytes.end(), savedBytes.begin() + 16, savedBytes.end());
    const std::string v3Path = path + ".v3";
    {
        std::ofstream v3File(v3Path, std::ios::binary | std::ios::trunc);
        assert(v3File.good());
        v3File.write(v3Bytes.data(), static_cast<std::streamsize>(v3Bytes.size()));
        assert(v3File.good());
    }
    VoxelWorld legacyV3Loaded(2u);
    Vec3 legacyV3Player{};
    std::array<std::uint32_t, 36> legacyV3Inventory{};
    assert(legacyV3Loaded.Load(v3Path, legacyV3Player, legacyV3Inventory));
    // MFVOX003 has no generator metadata, so it retains the historical V1 algorithm.
    assert(legacyV3Loaded.GenerationVersion() == 1u);
    legacyV3Loaded.GenerateAround(8, 8, 0);
    assert(legacyV3Loaded.GetBlock(8, height + 1, 8) == world.GetBlock(8, height + 1, 8));
    const std::size_t legacyChunkCount = legacyV3Loaded.ChunkCount();
    legacyV3Loaded.GenerateAround(640, 640, 0);
    assert(legacyV3Loaded.ChunkCount() == legacyChunkCount + 1u);
    // Legacy v3 worlds keep the historical V1 generator for all future chunks.
    assert(legacyV3Loaded.GenerationVersion() == 1u);
    std::filesystem::remove(v3Path);

    VoxelWorld loaded(1u);
    Vec3 loadedPlayer{};
    std::array<std::uint32_t, 36> loadedInventory{};
    assert(loaded.Load(path, loadedPlayer, loadedInventory));
    assert(loaded.ChunkCount() == 9u);
    loaded.GenerateAround(8, 8, 0);
    assert(loaded.GetBlock(8, height + 1, 8) == BlockId::Dirt);
    assert(std::abs(loadedPlayer.x - savedPlayer.x) < 0.001f);
    assert(loadedInventory == inventory);
    std::filesystem::remove(path);

    // A truncated/invalid world must fail atomically: it must not partially
    // overwrite the currently loaded world, player position or inventory.
    const std::string damagedPath = path + ".damaged";
    {
        std::ofstream damaged(damagedPath, std::ios::binary | std::ios::trunc);
        damaged.write("MF", 2);
    }
    const Vec3 beforeFailedLoad = loadedPlayer;
    const auto inventoryBeforeFailedLoad = loadedInventory;
    const auto chunksBeforeFailedLoad = loaded.ChunkCount();
    assert(!loaded.Load(damagedPath, loadedPlayer, loadedInventory));
    assert(loaded.ChunkCount() == chunksBeforeFailedLoad);
    assert(std::abs(loadedPlayer.x - beforeFailedLoad.x) < 0.001f);
    assert(std::abs(loadedPlayer.y - beforeFailedLoad.y) < 0.001f);
    assert(std::abs(loadedPlayer.z - beforeFailedLoad.z) < 0.001f);
    assert(loadedInventory == inventoryBeforeFailedLoad);
    std::filesystem::remove(damagedPath);

    Inventory slots;
    assert(slots.SelectedItemId() == static_cast<std::uint16_t>(BlockId::Grass));
    assert(slots.Add(static_cast<std::uint16_t>(BlockId::Grass), 2));
    assert(slots.counts[0] == 2018u);
    assert(slots.ConsumeSelected());
    assert(slots.counts[0] == 2017u);
    assert(slots.Add(static_cast<std::uint16_t>(BlockId::Stone), 3));
    assert(slots.SelectedItemId() == static_cast<std::uint16_t>(BlockId::Grass));
    assert(slots.Add(static_cast<std::uint16_t>(BlockId::SeaLantern), 5));
    assert(slots.counts[2] == static_cast<std::uint32_t>(BlockId::SeaLantern) * 1000u + 5u);
    slots.selectedSlot = 2;
    assert(slots.ConsumeSelected());
    assert(slots.counts[2] == static_cast<std::uint32_t>(BlockId::SeaLantern) * 1000u + 4u);
    Inventory spill;
    spill.counts[0] = static_cast<std::uint32_t>(BlockId::Stone) * 1000u + 64u;
    spill.counts[1] = static_cast<std::uint32_t>(BlockId::Stone) * 1000u + 62u;
    assert(spill.Add(static_cast<std::uint16_t>(BlockId::Stone), 5));
    assert(spill.counts[0] == static_cast<std::uint32_t>(BlockId::Stone) * 1000u + 64u);
    assert(spill.counts[1] == static_cast<std::uint32_t>(BlockId::Stone) * 1000u + 64u);
    assert(spill.counts[2] == static_cast<std::uint32_t>(BlockId::Stone) * 1000u + 3u);
    Inventory full;
    full.counts.fill(static_cast<std::uint32_t>(BlockId::Stone) * 1000u + 64u);
    const auto fullBefore = full.counts;
    assert(!full.CanAdd(static_cast<std::uint16_t>(BlockId::Stone), 1));
    assert(!full.Add(static_cast<std::uint16_t>(BlockId::Stone), 1));
    assert(full.counts == fullBefore);

    VoxelWorld dropWorld(773u);
    dropWorld.GenerateAround(8, 8, 0);
    const int dropGround = dropWorld.GetSurfaceHeight(8, 8);
    Player dropPlayer;
    dropPlayer.position = {8.5f, static_cast<float>(dropGround) + 1.0f, 8.5f};
    Inventory dropInventory;
    DroppedItemSystem droppedItems;
    droppedItems.Spawn({8.8f, static_cast<float>(dropGround) + 2.0f, 8.5f},
                       static_cast<std::uint16_t>(BlockId::Stone), 1);
    assert(droppedItems.Count() == 1u);
    std::vector<WorldVertex> droppedItemMesh;
    droppedItems.AppendMesh(droppedItemMesh);
    assert(!droppedItemMesh.empty());
    std::uint16_t pickedItemId = 0u;
    std::size_t pickedCount = 0u;
    for (int frame = 0; frame < 40 && droppedItems.Count() > 0u; ++frame)
        pickedCount += droppedItems.Update(dropWorld, dropPlayer, dropInventory, 0.05f, &pickedItemId);
    assert(pickedCount == 1u);
    assert(pickedItemId == static_cast<std::uint16_t>(BlockId::Stone));
    assert(droppedItems.Count() == 0u);
    bool stoneDropWasPickedUp = false;
    for (const std::uint32_t encoded : dropInventory.counts) {
        if (encoded / 1000u == static_cast<std::uint32_t>(BlockId::Stone) && encoded % 1000u == 1u)
            stoneDropWasPickedUp = true;
    }
    assert(stoneDropWasPickedUp);

    assert(GetBlockDefinitionCount() == static_cast<std::size_t>(BlockId::Count));
    assert(GetBlockDefinitionCount() == 487u);
    assert(FindBlockDefinition("redwood_log") != nullptr);
    assert(FindBlockDefinition("autumn_leaves") != nullptr);
    assert(FindBlockDefinition("alpine_sapling") != nullptr);
    assert(FindBlockDefinition("redwood_grass") != nullptr);
    assert(FindBlockDefinition("autumn_grass") != nullptr);
    assert(FindBlockDefinition("alpine_grass") != nullptr);
    assert(FindBlockDefinition("minefade_stick") != nullptr);
    assert(FindBlockDefinition("minefade_wooden_pickaxe") != nullptr);
    assert(FindBlockDefinition("minefade_wooden_axe") != nullptr);
    assert(FindBlockDefinition("minefade_wooden_shovel") != nullptr);
    assert(FindBlockDefinition("minefade_wooden_sword") != nullptr);
    assert(FindBlockDefinition("seaLantern") != nullptr);
    assert(FindBlockDefinition("copper_ore") != nullptr);
    assert(FindBlockDefinition("deepslate_diamond_ore") != nullptr);
    assert(FindBlockDefinition("deepslate_redstone_ore") != nullptr);
    assert(FindBlockDefinition("ancient_debris") != nullptr);
    assert(FindBlockDefinition("cherry_planks") != nullptr);
    assert(FindBlockDefinition("mangrove_propagule") != nullptr);
    assert(FindBlockDefinition("mud_bricks") != nullptr);
    assert(FindBlockDefinition("sculk_catalyst") != nullptr);
    assert(FindBlockDefinition("reinforced_deepslate") != nullptr);
    assert(FindBlockDefinition("pearlescent_froglight") != nullptr);
    assert(GetBlockDefinition(BlockId::CopperOre)->shape == BlockShape::Cube);
    assert(GetBlockDefinition(BlockId::DeepslateDiamondOre)->shape == BlockShape::Cube);
    assert(GetBlockDefinition(BlockId::AmethystCluster)->shape == BlockShape::Thin);
    assert(GetBlockDefinition(BlockId::BuddingAmethyst)->hardness < 0.0f);
    assert(FindBlockDefinition("copper_ore") != nullptr);
    assert(FindBlockDefinition("deepslate_diamond_ore") != nullptr);
    assert(FindBlockDefinition("deepslate_redstone_ore") != nullptr);
    assert(FindBlockDefinition("ancient_debris") != nullptr);
    assert(GetBlockDefinition(BlockId::CopperOre)->shape == BlockShape::Cube);
    assert(GetBlockDefinition(BlockId::DeepslateDiamondOre)->shape == BlockShape::Cube);
    assert(GetBlockDefinition(BlockId::AmethystCluster)->shape == BlockShape::Thin);
    assert(GetBlockDefinition(BlockId::BuddingAmethyst)->hardness < 0.0f);
    const BlockDefinition* flowingWaterDefinition = GetBlockDefinition(BlockId::FlowingWater);
    assert(flowingWaterDefinition != nullptr);
    assert(flowingWaterDefinition->dropId == static_cast<std::uint16_t>(BlockId::Water));
    assert(HasBlockFlag(BlockId::Water, BlockFluid));
    assert(HasBlockFlag(BlockId::Water, BlockTransparent));
    assert(!HasBlockFlag(BlockId::Water, BlockCollidable));
    assert(GetBlockDefinition(BlockId::BrownMushroomBlock)->shape == BlockShape::Cube);
    assert(GetBlockDefinition(BlockId::NetherWartBlock)->shape == BlockShape::Cube);
    assert(GetBlockDefinition(BlockId::EndGateway)->shape == BlockShape::Thin);
    assert(!HasBlockFlag(BlockId::EndGateway, BlockPlaceable));
    assert(HasBlockFlag(BlockId::SeaLantern, BlockEmissive));
    assert(!HasBlockFlag(BlockId::Sapling, BlockEmissive));
    assert(HasBlockFlag(BlockId::Barrier, BlockCollidable));
    assert(!HasBlockFlag(BlockId::Barrier, BlockPlaceable));
    const BlockDefinition* grassDefinition = GetBlockDefinition(BlockId::Grass);
    assert(grassDefinition != nullptr && grassDefinition->nameEs != nullptr);
    for (std::size_t i = 0; i < GetBlockDefinitionCount(); ++i) {
        const auto* definition = GetBlockDefinition(static_cast<BlockId>(i));
        assert(definition != nullptr && definition->key != nullptr && definition->nameEs != nullptr);
        assert(definition->nameEs[0] != '\0');
        assert(definition->stackLimit > 0u);
        assert(definition->dropId < GetBlockDefinitionCount());
        float u0=0,v0=0,u1=0,v1=0;
        for (const std::uint16_t tile : {definition->tileTop, definition->tileSide, definition->tileBottom}) {
            GetAtlasUv(tile,u0,v0,u1,v1);
            assert(u0 >= 0.0f && v0 >= 0.0f && u1 <= 1.0f && v1 <= 1.0f && u1 > u0 && v1 > v0);
        }
    }

    Player player;
    player.grounded = true;
    player.Jump();
    assert(player.verticalVelocity > 0.0f);
    assert(!player.grounded);

    Player renderedPlayer;
    renderedPlayer.position = {4.0f, 10.0f, 7.0f};
    renderedPlayer.yaw = 0.0f;
    const std::array<int,6> avatarChoices{{5,4,1,3,4,2}};
    renderedPlayer.SetAppearance(avatarChoices);
    std::vector<WorldVertex> playerMesh;
    renderedPlayer.AppendMesh(playerMesh);
    assert(playerMesh.size() >= 400u);
    assert(playerMesh.size() % 3u == 0u);
    for (std::size_t i = 0; i + 2u < playerMesh.size(); i += 3u) {
        const WorldVertex& a = playerMesh[i];
        const WorldVertex& b = playerMesh[i + 1u];
        const WorldVertex& d = playerMesh[i + 2u];
        const float abx = b.x - a.x, aby = b.y - a.y, abz = b.z - a.z;
        const float adx = d.x - a.x, ady = d.y - a.y, adz = d.z - a.z;
        const float nx = aby * adz - abz * ady;
        const float ny = abz * adx - abx * adz;
        const float nz = abx * ady - aby * adx;
        assert(nx * a.nx + ny * a.ny + nz * a.nz > 0.0f);
    }
    // The first 18 triangles are the intentionally broad contact shadow;
    // measure the articulated character body separately from its ground projection.
    constexpr std::size_t shadowVertexCount = 18u * 3u;
    assert(playerMesh.size() > shadowVertexCount);
    float minX = playerMesh[shadowVertexCount].x, maxX = playerMesh[shadowVertexCount].x;
    float minZ = playerMesh[shadowVertexCount].z, maxZ = playerMesh[shadowVertexCount].z;
    for (std::size_t i = shadowVertexCount; i < playerMesh.size(); ++i) {
        const WorldVertex& vertex = playerMesh[i];
        minX = std::min(minX, vertex.x);
        maxX = std::max(maxX, vertex.x);
        minZ = std::min(minZ, vertex.z);
        maxZ = std::max(maxZ, vertex.z);
    }
    assert((maxZ - minZ) > (maxX - minX) * 1.35f);
    renderedPlayer.yaw = 1.5707963f;
    playerMesh.clear();
    renderedPlayer.AppendMesh(playerMesh);
    minX = maxX = playerMesh[shadowVertexCount].x;
    minZ = maxZ = playerMesh[shadowVertexCount].z;
    for (std::size_t i = shadowVertexCount; i < playerMesh.size(); ++i) {
        const WorldVertex& vertex = playerMesh[i];
        minX = std::min(minX, vertex.x);
        maxX = std::max(maxX, vertex.x);
        minZ = std::min(minZ, vertex.z);
        maxZ = std::max(maxZ, vertex.z);
    }
    assert((maxX - minX) > (maxZ - minZ) * 1.35f);

    // Phase 2: extreme-pose mesh validation with four armour slots, a held
    // sword and a second sheathed sword. This runs the actual mesh builder.
    Inventory equippedInventory;
    equippedInventory.equippedArmor = {{
        static_cast<std::uint16_t>(BlockId::MinefadeDiamondHelmet),
        static_cast<std::uint16_t>(BlockId::MinefadeDiamondChestplate),
        static_cast<std::uint16_t>(BlockId::MinefadeDiamondLeggings),
        static_cast<std::uint16_t>(BlockId::MinefadeDiamondBoots)
    }};
    equippedInventory.selectedSlot = 0u;
    equippedInventory.counts[0] =
        static_cast<std::uint32_t>(BlockId::MinefadeDiamondSword) * 1000u + 1u;
    equippedInventory.counts[1] =
        static_cast<std::uint32_t>(BlockId::MinefadeIronSword) * 1000u + 1u;
    assert(EquipmentRegistry::HasEquippedArmor(&equippedInventory));
    EquipmentVisualProfile armorProfile, heldProfile, stowedProfile;
    const std::array<std::string_view,4> armorKeySuffixes{{
        "_helmet", "_chestplate", "_leggings", "_boots"
    }};
    for (std::size_t slot = 0; slot < equippedInventory.equippedArmor.size(); ++slot) {
        assert(EquipmentRegistry::ResolveArmor(&equippedInventory, slot, armorProfile));
        assert(armorProfile.valid && armorProfile.definition != nullptr);
        assert(armorProfile.key.find(armorKeySuffixes[slot]) != std::string_view::npos);
    }
    assert(EquipmentRegistry::ResolveHeldWeapon(&equippedInventory, heldProfile));
    assert(EquipmentRegistry::ResolveStowedSword(&equippedInventory, stowedProfile));
    const Vec3 leftHandSocket = AttachmentSystem::Socket(EquipmentSocket::LeftHand);
    const Vec3 rightHandSocket = AttachmentSystem::Socket(EquipmentSocket::RightHand);
    const Vec3 headSocket = AttachmentSystem::Socket(EquipmentSocket::Head);
    const Vec3 backSocket = AttachmentSystem::Socket(EquipmentSocket::Back);
    assert(leftHandSocket.x < 0.0f && rightHandSocket.x > 0.0f);
    assert(headSocket.y > backSocket.y);
    assert(AttachmentSystem::LeftLegPivot().y >
           AttachmentSystem::Socket(EquipmentSocket::LeftFoot).y);

    Player equippedPlayer;
    equippedPlayer.position = {3.0f, 8.0f, 5.0f};
    equippedPlayer.yaw = 0.61f;
    equippedPlayer.grounded = true;
    equippedPlayer.SetAppearance(std::array<int,6>{{2,3,1,2,4,2}});
    std::vector<WorldVertex> equippedMesh;
    equippedPlayer.AppendMesh(equippedMesh, &equippedInventory);
    assert(!equippedMesh.empty() && equippedMesh.size() % 3u == 0u);
    for (const WorldVertex& vertex : equippedMesh) {
        assert(std::isfinite(vertex.x) && std::isfinite(vertex.y) &&
               std::isfinite(vertex.z) && std::isfinite(vertex.nx) &&
               std::isfinite(vertex.ny) && std::isfinite(vertex.nz));
        assert(std::abs(vertex.x - equippedPlayer.position.x) < 3.0f);
        assert(std::abs(vertex.y - equippedPlayer.position.y) < 3.0f);
        assert(std::abs(vertex.z - equippedPlayer.position.z) < 3.0f);
    }

    Player extremePosePlayer;
    extremePosePlayer.position = {2.0f, 5.0f, 2.0f};
    extremePosePlayer.contactShadows = false;
    const auto assertFinitePoseMesh = [&]() {
        std::vector<WorldVertex> poseMesh;
        extremePosePlayer.AppendMesh(poseMesh, &equippedInventory);
        assert(!poseMesh.empty() && poseMesh.size() % 3u == 0u);
        for (const WorldVertex& vertex : poseMesh) {
            assert(std::isfinite(vertex.x) && std::isfinite(vertex.y) &&
                   std::isfinite(vertex.z) && std::isfinite(vertex.nx) &&
                   std::isfinite(vertex.ny) && std::isfinite(vertex.nz));
            assert(std::abs(vertex.x - extremePosePlayer.position.x) < 3.0f);
            assert(std::abs(vertex.y - extremePosePlayer.position.y) < 3.0f);
            assert(std::abs(vertex.z - extremePosePlayer.position.z) < 3.0f);
        }
    };
    extremePosePlayer.grounded = true;
    extremePosePlayer.movementY = 1.0f;
    extremePosePlayer.speedMultiplier = 1.6f; // sprint
    assertFinitePoseMesh();
    extremePosePlayer.speedMultiplier = 1.0f;
    extremePosePlayer.crouching = true;
    assertFinitePoseMesh();
    extremePosePlayer.crouching = false;
    extremePosePlayer.grounded = false;
    extremePosePlayer.verticalVelocity = -9.0f; // fall
    assertFinitePoseMesh();
    extremePosePlayer.grounded = true;
    extremePosePlayer.verticalVelocity = 0.0f;
    extremePosePlayer.landingAmount = 1.0f; // landing
    assertFinitePoseMesh();
    extremePosePlayer.landingAmount = 0.0f;
    extremePosePlayer.actionKind = 1u;
    extremePosePlayer.actionAmount = 1.0f; // attack
    assertFinitePoseMesh();
    extremePosePlayer.actionKind = 0u;
    extremePosePlayer.actionAmount = 0.0f;
    extremePosePlayer.deathProgress = 1.0f; // death
    assertFinitePoseMesh();

    VoxelWorld collisionWorld(44u);
    collisionWorld.GenerateAround(8, 8, 1);
    const int collisionGround = collisionWorld.GetSurfaceHeight(8, 8);
    collisionWorld.SetBlock(9, collisionGround + 1, 8, BlockId::Stone);
    collisionWorld.SetBlock(9, collisionGround + 2, 8, BlockId::Stone);
    Player collisionPlayer;
    collisionPlayer.position = {8.5f, static_cast<float>(collisionGround) + 1.0f, 8.5f};
    collisionPlayer.yaw = 0.0f;
    collisionPlayer.SetMovement(0.0f, 1.0f);
    collisionPlayer.Update(collisionWorld, 0.05f);
    assert(collisionPlayer.position.x < 8.72f);

    collisionWorld.SetBlock(8, collisionGround + 1, 8, BlockId::Stone);
    collisionWorld.SetBlock(8, collisionGround + 2, 8, BlockId::Stone);
    Player recoveredPlayer;
    recoveredPlayer.position = {8.5f, static_cast<float>(collisionGround) + 1.0f, 8.5f};
    assert(recoveredPlayer.ResolveSafeSpawn(collisionWorld));
    assert(!collisionWorld.IsSolid(static_cast<int>(std::floor(recoveredPlayer.position.x)),
                                   static_cast<int>(std::floor(recoveredPlayer.position.y + 0.65f)),
                                   static_cast<int>(std::floor(recoveredPlayer.position.z))));
    assert(recoveredPlayer.position.y > 0.0f);
    assert(recoveredPlayer.position.y < static_cast<float>(VoxelWorld::kWorldHeight - 2));

    EntitySystem entities;
    entities.SpawnInitial(world);
    assert(entities.Count() == 3u);
    Player testPlayer;
    testPlayer.position = {8.0f, 14.0f, 8.0f};
    entities.Update(world, testPlayer, 0.016f);
    std::vector<WorldVertex> entityMesh;
    entities.AppendMesh(entityMesh);
    assert(!entityMesh.empty());
    assert(entities.SpawnEntity({8.0f, 0.0f, 8.0f}, 3, world)); // pig
    assert(entities.SpawnEntity({8.0f, 0.0f, 8.0f}, 4, world)); // zombie
    assert(entities.SpawnEntity({8.0f, 0.0f, 8.0f}, 5, world)); // skeleton
    assert(entities.SpawnEntity({8.0f, 0.0f, 8.0f}, 6, world)); // rabbit
    assert(entities.Count() == 7u);
    entityMesh.clear();
    entities.AppendMesh(entityMesh);
    assert(entityMesh.size() > 0u);
    assert(!entities.SpawnEntity({8.0f,0.0f,8.0f},7,world)); // unknown entity kind rejected

    EnvironmentSystem environment;
    const float initialDaylight = environment.Daylight();
    environment.Update(10.0f);
    assert(environment.Daylight() >= 0.17f && environment.Daylight() <= 1.0f);
    assert(environment.TimeOfDay() != 0.25f);
    assert(initialDaylight > 0.0f);
    environment.SetTimeOfDay(0.75f);
    assert(std::abs(environment.TimeOfDay() - 0.75f) < 0.001f);
    assert(environment.Daylight() < 0.5f);

    const std::size_t initialMeshSize = mesh.size();
    world.GenerateAround(40, 40, 1);
    assert(world.ChunkCount() == 17u);
    assert(world.GetBlock(8, height + 1, 8) == BlockId::Dirt);
    world.BuildMesh(mesh, 40, 40, 1);
    const std::size_t visibleMeshSize = mesh.size();
    world.BuildMesh(mesh);
    assert(mesh.size() > visibleMeshSize);
    assert(visibleMeshSize > 0u && initialMeshSize > 0u);
    assert(world.Save(path, savedPlayer, inventory));
    VoxelWorld streamedLoaded;
    Vec3 streamedPlayer{};
    std::array<std::uint32_t, 36> streamedInventory{};
    assert(streamedLoaded.Load(path, streamedPlayer, streamedInventory));
    assert(streamedLoaded.ChunkCount() == 17u);
    streamedLoaded.GenerateAround(8, 8, 0);
    assert(streamedLoaded.GetBlock(8, height + 1, 8) == BlockId::Dirt);
    std::filesystem::remove(path);

    VoxelWorld asyncWorld(987u);
    asyncWorld.GenerateAround(0, 0, 0);
    asyncWorld.RequestGenerateAround(32, 32, 1);
    const std::size_t pendingForWindow = asyncWorld.PendingChunkCount();
    assert(pendingForWindow > 0u);
    // Repeated frame-loop requests for the same center/radius must not
    // invalidate running workers or queue duplicate copies of missing chunks.
    asyncWorld.RequestGenerateAround(32, 32, 1);
    assert(asyncWorld.PendingChunkCount() == pendingForWindow);
    asyncWorld.WaitForChunkGeneration();
    assert(asyncWorld.PendingChunkCount() == 0u);
    assert(asyncWorld.ChunkCount() == 10u);
    std::vector<WorldVertex> asyncMesh;
    asyncWorld.BuildMesh(asyncMesh, 32, 32, 1);
    assert(!asyncMesh.empty());
    // MAES Phase 1: validate and render the first external entity model while
    // preserving every historical kind and the old visual fallback.
    const std::filesystem::path sheepModelPath =
        "app/src/main/assets/entities/sheep/sheep.mfmodel";
    std::ifstream sheepModelFile(sheepModelPath, std::ios::binary);
    assert(sheepModelFile.good());
    std::vector<char> sheepModelChars((std::istreambuf_iterator<char>(sheepModelFile)),
                                      std::istreambuf_iterator<char>());
    std::vector<std::uint8_t> sheepModelBytes(sheepModelChars.size());
    for (std::size_t i = 0; i < sheepModelChars.size(); ++i)
        sheepModelBytes[i] = static_cast<std::uint8_t>(static_cast<unsigned char>(sheepModelChars[i]));
    ModelData sheepModel;
    std::string modelError;
    const bool sheepModelLoaded = ModelLoader::Load(
        sheepModelBytes.data(), sheepModelBytes.size(), sheepModel, modelError);
    if (!sheepModelLoaded)
        std::cerr << "MAES .mfmodel load failed: " << modelError
                  << " (bytes=" << sheepModelBytes.size() << ")\\n";
    assert(sheepModelLoaded);
    assert(sheepModel.versionMajor == 1u);
    assert(sheepModel.bones.size() >= 8u);
    assert(sheepModel.cubes.size() >= 10u);
    assert(sheepModel.materials.size() == 1u);
    assert(sheepModel.clips.size() >= 3u);
    assert(sheepModel.states.size() >= 3u);
    assert(ModelValidator::Validate(sheepModel, modelError));

    // CRC corruption must reject only the optional visual resource.
    std::vector<std::uint8_t> corruptSheep = sheepModelBytes;
    corruptSheep.back() ^= 0x40u;
    ModelData rejectedModel;
    assert(!ModelLoader::Load(corruptSheep.data(), corruptSheep.size(), rejectedModel, modelError));

    EntityRegistry entityRegistry;
    assert(entityRegistry.Register(MakeSheepEntityDefinition(), modelError));
    assert(entityRegistry.Exists("minefade:sheep"));
    assert(entityRegistry.FindByLegacyKind(0) != nullptr);
    EntityDefinition duplicateSheep = MakeSheepEntityDefinition();
    assert(!entityRegistry.Register(duplicateSheep, modelError));
    EntityDefinition unsafeSheep = MakeSheepEntityDefinition();
    unsafeSheep.identifier = "minefade:unsafe";
    unsafeSheep.modelPath = "../outside.mfmodel";
    assert(!entityRegistry.Register(unsafeSheep, modelError));

    LegacyModelAdapter legacyAuto;
    LegacyModelAdapter legacyOnly(LegacyModelMode::Legacy);
    assert(legacyAuto.UseMaes(true));
    assert(!legacyAuto.UseMaes(false));
    assert(!legacyOnly.UseMaes(true));

    EntityAnimationState idlePose;
    idlePose.condition = 0u;
    idlePose.previousCondition = 0u;
    idlePose.time = 0.35f;
    std::vector<AnimatedBonePose> evaluatedPose;
    assert(AnimationController::Evaluate(sheepModel, idlePose, evaluatedPose));
    assert(evaluatedPose.size() == sheepModel.bones.size());
    std::vector<ModelVec3> boneTranslations;
    std::vector<ModelQuaternion> boneRotations;
    std::vector<ModelVec3> boneScales;
    for (const auto& bonePose : evaluatedPose) {
        boneTranslations.push_back(bonePose.translation);
        boneRotations.push_back(bonePose.rotation);
        boneScales.push_back(bonePose.scale);
    }
    std::vector<ModelMatrix> boneMatrices;
    assert(Skeleton::BuildMatrices(sheepModel, boneTranslations, boneRotations,
                                    boneScales, boneMatrices));
    assert(boneMatrices.size() == sheepModel.bones.size());

    EntityVisualSystem sheepVisuals;
    assert(sheepVisuals.LoadSheepModel(sheepModelBytes.data(),
                                      sheepModelBytes.size(), modelError));
    assert(sheepVisuals.IsSheepReady());
    std::vector<WorldVertex> maesMesh;
    sheepVisuals.AppendMesh(entities.Entities(), maesMesh, nullptr, false);
    assert(!maesMesh.empty());
    assert(maesMesh.size() % 3u == 0u);
    for (const WorldVertex& vertex : maesMesh) {
        assert(std::isfinite(vertex.x) && std::isfinite(vertex.y) &&
               std::isfinite(vertex.z) && std::isfinite(vertex.nx) &&
               std::isfinite(vertex.ny) && std::isfinite(vertex.nz));
    }
    sheepVisuals.Clear();
    assert(!sheepVisuals.IsSheepReady());

    // Cactus survival: support, adjacency and upper-segment break propagation.
    VoxelWorld cactusWorld(123u, true, false);
    cactusWorld.GenerateAround(8, 8, 0);
    assert(cactusWorld.SetBlock(8, 3, 8, BlockId::Grass));
    assert(cactusWorld.SetBlock(8, 4, 8, BlockId::Cactus));
    assert(cactusWorld.SetBlock(8, 5, 8, BlockId::Cactus));
    assert(cactusWorld.SetBlock(8, 6, 8, BlockId::Cactus));
    assert(cactusWorld.GetBlock(8, 6, 8) == BlockId::Cactus);
    assert(cactusWorld.SetBlock(9, 4, 8, BlockId::Stone));
    assert(cactusWorld.GetBlock(8, 4, 8) == BlockId::Air);
    assert(cactusWorld.GetBlock(8, 5, 8) == BlockId::Air);
    assert(cactusWorld.GetBlock(8, 6, 8) == BlockId::Air);
    assert(cactusWorld.SetBlock(11, 3, 8, BlockId::Grass));
    assert(cactusWorld.SetBlock(12, 4, 8, BlockId::Stone));
    assert(!cactusWorld.SetBlock(11, 4, 8, BlockId::Cactus));
    assert(!cactusWorld.SetBlock(13, 4, 8, BlockId::Cactus)); // no support

    // A world transition must wait for workers that captured the previous world
    // object, discard their pending chunks, and permit a clean new request window.
    VoxelWorld cancellationWorld(445u, true, false);
    cancellationWorld.RequestGenerateAround(8, 8, 4);
    assert(cancellationWorld.PendingChunkCount() > 0u);
    cancellationWorld.CancelBackgroundWork();
    assert(cancellationWorld.PendingChunkCount() == 0u);
    assert(cancellationWorld.ChunkCount() == 0u);
    cancellationWorld.RequestGenerateAround(8, 8, 0);
    cancellationWorld.WaitForChunkGeneration();
    assert(cancellationWorld.ChunkCount() == 1u);

    // MFVOX004 lazy residency: save, evict distant persisted chunks, reload the
    // save without loading every voxel volume, and verify edits survive another
    // save after the old chunks remain non-resident.
    const std::filesystem::path lazyRoot =
        std::filesystem::temp_directory_path() / "minefade-lazy-chunk-smoke";
    std::error_code lazyError;
    std::filesystem::remove_all(lazyRoot, lazyError);
    std::filesystem::create_directories(lazyRoot);
    const std::string lazySavePath = (lazyRoot / "world.mfworld").string();
    VoxelWorld lazySource(0x55112233u, true, false);
    assert(lazySource.GenerationVersion() == 6u);
    lazySource.GenerateAround(8, 8, 1);
    assert(lazySource.ChunkCount() == 9u);
    assert(lazySource.SetBlock(8, 95, 8, BlockId::Stone));
    assert(lazySource.Save(lazySavePath, Vec3{8.0f, 96.0f, 8.0f},
                           std::array<std::uint32_t, 36>{}));
    const std::size_t beforeEvictionBytes = lazySource.ChunkStorageBytes();
    assert(beforeEvictionBytes >= 9u * VoxelWorld::kChunkVolume * sizeof(BlockId));
    lazySource.PruneResidentChunks(8, 8, 0);
    assert(lazySource.ChunkCount() == 9u);
    assert(lazySource.ChunkStorageBytes() <
           beforeEvictionBytes - VoxelWorld::kChunkVolume * sizeof(BlockId));

    VoxelWorld lazyReload;
    Vec3 lazyPlayer{};
    std::array<std::uint32_t, 36> lazyInventory{};
    assert(lazyReload.Load(lazySavePath, lazyPlayer, lazyInventory));
    assert(lazyReload.GenerationVersion() == 6u);
    assert(lazyReload.ChunkCount() == 9u);
    assert(lazyReload.ChunkStorageBytes() == 0u);
    lazyReload.SetGenerationOptions(true, false);
    lazyReload.GenerateAround(8, 8, 0);
    assert(lazyReload.ChunkStorageBytes() == VoxelWorld::kChunkVolume * sizeof(BlockId));
    assert(lazyReload.GetBlock(8, 95, 8) == BlockId::Stone);
    assert(lazyReload.SetBlock(8, 94, 8, BlockId::Dirt));
    assert(lazyReload.Save(lazySavePath, lazyPlayer, lazyInventory));
    lazyReload.PruneResidentChunks(8, 8, 0);

    VoxelWorld lazyThirdLoad;
    Vec3 thirdPlayer{};
    std::array<std::uint32_t, 36> thirdInventory{};
    assert(lazyThirdLoad.Load(lazySavePath, thirdPlayer, thirdInventory));
    lazyThirdLoad.SetGenerationOptions(true, false);
    lazyThirdLoad.GenerateAround(8, 8, 0);
    assert(lazyThirdLoad.GetBlock(8, 95, 8) == BlockId::Stone);
    assert(lazyThirdLoad.GetBlock(8, 94, 8) == BlockId::Dirt);
    std::filesystem::remove_all(lazyRoot, lazyError);

    // Rust owns the hit envelope used by the visible player attack.
    Player attackWindowPlayer;
    attackWindowPlayer.actionKind = 1u;
    attackWindowPlayer.actionAmount = 0.62f;
    assert(attackWindowPlayer.AttackHitWindow() > 0.55f);
    attackWindowPlayer.actionAmount = 0.95f; // wind-up
    assert(attackWindowPlayer.AttackHitWindow() == 0.0f);
    attackWindowPlayer.actionAmount = 0.10f; // recovery
    assert(attackWindowPlayer.AttackHitWindow() == 0.0f);
    attackWindowPlayer.actionKind = 0u;
    attackWindowPlayer.actionAmount = 0.62f;
    assert(attackWindowPlayer.AttackHitWindow() == 0.0f);

    // Load the generated MFMod package through Rust integrity validation and
    // the real C++ registry, with the exact same enabled marker as Android.
    const char* frontierModsPath = std::getenv("MINEFADE_FRONTIER_DEMO_ROOT");
    assert(frontierModsPath != nullptr && frontierModsPath[0] != '\\0');
    const std::filesystem::path frontierModsDirectory(frontierModsPath);
    assert(std::filesystem::is_directory(frontierModsDirectory / "frontier_demo"));
    std::vector<std::uint8_t> baseAtlas(kBlockAtlasByteCount, 0u);
    std::vector<std::uint8_t> expandedAtlas;
    int expandedAtlasWidth = static_cast<int>(kBlockAtlasWidth);
    int expandedAtlasHeight = static_cast<int>(kBlockAtlasHeight);
    std::string frontierError;
    ModContentRegistry& registry = ModContentRegistry::Instance();
    assert(registry.Load(frontierModsDirectory, baseAtlas.data(), baseAtlas.size(),
        static_cast<int>(kBlockAtlasWidth), static_cast<int>(kBlockAtlasHeight),
        expandedAtlas, expandedAtlasWidth, expandedAtlasHeight, frontierError));
    const BlockId frontierOreId = ResolveModBlockId("frontier_demo:crystal_ore");
    const BlockId crystalShardId = ResolveModBlockId("frontier_demo:crystal_shard");
    assert(frontierOreId != BlockId::Air && crystalShardId != BlockId::Air);
    const BlockDefinition* frontierOre = GetBlockDefinition(frontierOreId);
    const BlockDefinition* crystalShard = GetBlockDefinition(crystalShardId);
    assert(frontierOre != nullptr && crystalShard != nullptr);
    assert(frontierOre->tileTop >= kBlockAtlasTileCount);
    assert(registry.PackageRoots().size() == 1u);
    assert(registry.FindRecipe("frontier_demo:polished_crystal_recipe") != nullptr);
    const auto* crystalEvents = registry.BlockBreakEvents(frontierOreId);
    assert(crystalEvents != nullptr && crystalEvents->size() == 1u);
    assert(crystalEvents->front().itemId == static_cast<std::uint16_t>(crystalShardId));
    assert(expandedAtlasWidth == static_cast<int>(kBlockAtlasWidth));
    assert(expandedAtlas.size() >= baseAtlas.size());
    registry.Clear();
    assert(ResolveModBlockId("frontier_demo:crystal_ore") == BlockId::Air);

    std::cout << "Minefade world smoke tests passed.\n";
    return 0;
}
