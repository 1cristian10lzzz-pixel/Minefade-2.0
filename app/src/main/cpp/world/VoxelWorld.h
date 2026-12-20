#pragma once

#include "../blocks/BlockRegistry.h"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <future>
#include <set>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace minefade {

struct Vec3 {
    float x{0.0f};
    float y{0.0f};
    float z{0.0f};
};

// Interleaved vertex format for the OpenGL ES world renderer.
struct UsedModBlockId {
    std::uint16_t runtimeId{0u};
    std::string namespacedId;
};

struct WorldVertex {
    float x, y, z;
    float nx, ny, nz;
    float r, g, b;
    float u, v;
    // Atlas tile index; UVs are local and may repeat across greedy-merged faces.
    float atlasTile{0.0f};
};

struct FrustumPlane { float x{0.0f}, y{0.0f}, z{0.0f}, d{0.0f}; };

struct CameraFrustum {
    std::array<FrustumPlane, 6> planes{};
    bool valid{false};

    bool IntersectsAabb(float minX, float minY, float minZ,
                        float maxX, float maxY, float maxZ) const noexcept {
        if (!valid) return true;
        for (const FrustumPlane& plane : planes) {
            const float px = plane.x >= 0.0f ? maxX : minX;
            const float py = plane.y >= 0.0f ? maxY : minY;
            const float pz = plane.z >= 0.0f ? maxZ : minZ;
            if (plane.x * px + plane.y * py + plane.z * pz + plane.d < 0.0f) return false;
        }
        return true;
    }
};

struct ChunkMeshRange {
    int chunkX{0};
    int chunkZ{0};
    std::size_t opaqueFirst{0};
    std::size_t opaqueCount{0};
    std::size_t transparentFirst{0};
    std::size_t transparentCount{0};
    int lodLevel{0};
    std::uint64_t revision{0};
    float minY{0.0f};
    float maxY{0.0f};
};

struct ChunkMeshView {
    int chunkX{0};
    int chunkZ{0};
    int lodLevel{0};
    std::uint64_t revision{0};
    float minY{0.0f};
    float maxY{0.0f};
    const std::vector<WorldVertex>* opaque{nullptr};
    const std::vector<WorldVertex>* transparent{nullptr};
};

struct MinimapSurfaceSample {
    int height{0};
    BlockId surfaceBlock{BlockId::Air};
    bool water{false};
};

class VoxelWorld {
public:
    static constexpr int kChunkSize = 16;
    static constexpr int kWorldHeight = 96;
    static constexpr int kSeaLevel = 34;
    // V1 is retained for existing saves; V2 is selected for newly created worlds.
    static constexpr std::uint32_t kCurrentGenerationVersion = 6u;
    static constexpr std::size_t kChunkVolume =
        static_cast<std::size_t>(kChunkSize * kWorldHeight * kChunkSize);

    explicit VoxelWorld(std::uint32_t seed = 0x4D464445u, bool flatWorld = false, bool generateStructures = true);

    void GenerateAround(int worldX, int worldZ, int radiusInChunks = 1);
    // Restore per-world terrain settings after loading an existing save so
    // subsequently generated chunks keep the world's original terrain rules.
    void SetGenerationOptions(bool flatWorld, bool generateStructures) noexcept {
        flatWorld_ = flatWorld;
        generateStructures_ = generateStructures;
    }
    void RequestGenerateAround(int worldX, int worldZ, int radiusInChunks = 1,
                               float forwardX = 0.0f, float forwardZ = 0.0f);
    bool PumpChunkGeneration();
    void WaitForChunkGeneration();
    // Stop all workers before saving or replacing this world. Results from the
    // cancelled streaming window are discarded after their futures are joined.
    void CancelBackgroundWork();
    std::size_t PendingChunkCount() const;
    BlockId GetBlock(int x, int y, int z) const;
    bool SetBlock(int x, int y, int z, BlockId block);
    // Advances nearby water/lava using a bounded, immutable-snapshot tick. Returns committed edits.
    std::size_t StepFluids(int centerWorldX, int centerWorldY, int centerWorldZ, int radiusInBlocks = 6,
                           std::size_t maxChanges = 24);
    bool IsSolid(int x, int y, int z) const;
    bool IsOpaque(int x, int y, int z) const;
    int GetSurfaceHeight(int x, int z) const;
    bool GetMinimapSurfaceSample(int x, int z, MinimapSurfaceSample& output) const noexcept;
    std::uint64_t WorldRevision() const noexcept { return worldRevision_; }
    // Revision signature for chunks intersecting a square minimap region.
    std::uint64_t MinimapRegionRevision(int centerX, int centerZ, int radius) const noexcept;
    float LastChunkBuildMs() const noexcept {
        return lastChunkBuildMs_->load(std::memory_order_relaxed);
    }

    bool GetRayTargetBlock(const Vec3& origin, const Vec3& direction, float maxDistance,
                           Vec3* targetBlock = nullptr, BlockId* targetType = nullptr) const;
    bool BreakRay(const Vec3& origin, const Vec3& direction, float maxDistance,
                  Vec3* brokenBlock = nullptr, BlockId* brokenType = nullptr);
    bool GetPlacementTargetBlock(const Vec3& origin, const Vec3& direction, float maxDistance,
                                 Vec3* placementBlock = nullptr) const;
    bool PlaceRay(const Vec3& origin, const Vec3& direction, float maxDistance, BlockId block,
                  Vec3* placedBlock = nullptr);

    void BuildMesh(std::vector<WorldVertex>& output, int centerWorldX = 0,
                   int centerWorldZ = 0, int radiusInChunks = -1,
                   std::vector<WorldVertex>* transparentOutput = nullptr,
                   std::vector<ChunkMeshRange>* chunkRanges = nullptr,
                   std::size_t meshBuildBudget = 0u,
                   bool collectMergedMesh = true,
                   bool lodEnabled = false) const;
    void GetChunkMeshViews(int centerWorldX, int centerWorldZ, int radiusInChunks,
                           std::vector<ChunkMeshView>& output) const;
    bool HasPendingMeshBuild(int centerWorldX, int centerWorldZ,
                             int radiusInChunks, bool lodEnabled = false) const;
    bool Save(const std::string& filePath, const Vec3& playerPosition,
              const std::array<std::uint32_t, 36>& inventory);
    // Only persisted chunks may be evicted from RAM.
    void PruneResidentChunks(int centerWorldX, int centerWorldZ, int radiusInChunks);
    bool Load(const std::string& filePath, Vec3& playerPosition,
              std::array<std::uint32_t, 36>& inventory);

    std::uint32_t Seed() const { return seed_; }
    std::uint32_t GenerationVersion() const { return generationVersion_; }
    bool IsFlatWorld() const { return flatWorld_; }
    std::size_t ChunkCount() const;
    std::size_t CountNonAirBlocks() const;
    std::vector<UsedModBlockId> UsedModBlocks() const;
    // Approximate CPU residency; save files and block IDs are unchanged.
    std::size_t ChunkStorageBytes() const noexcept;
    std::size_t MeshCacheMemoryBytes() const noexcept;

private:
    struct Chunk {
        int x{0};
        int z{0};
        // Keep the 24,576-voxel payload on the heap, not in every worker's stack frame.
        std::vector<BlockId> blocks = std::vector<BlockId>(kChunkVolume, BlockId::Air);
        // Runtime-only revision. It is deliberately not serialized to MFVOX.
        std::uint64_t revision{1};
        // Runtime-only top-surface cache used by the minimap; never serialized.
        mutable std::array<MinimapSurfaceSample, kChunkSize * kChunkSize> minimapSurfaceCache{};
        mutable std::uint64_t minimapSurfaceCacheRevision{0};
    };

    struct ChunkMeshCache {
        std::vector<WorldVertex> opaque;
        std::vector<WorldVertex> transparent;
        int lod{0};
        std::uint64_t revision{0};
        float minY{0.0f};
        float maxY{0.0f};
    };

    struct AsyncMeshBuildResult {
        std::pair<int, int> key;
        std::uint64_t sourceRevision{0};
        // target, west, east, north, south; zero means the neighbour was absent.
        std::array<std::uint64_t, 5> neighbourhoodRevisions{};
        ChunkMeshCache mesh;
    };

    enum class Biome : std::uint8_t {
        Plains, Forest, Desert, Snow, Ocean, Mountains, Swamp, Savanna, River,
        Beach, Taiga, BirchForest, DarkForest, Jungle, CherryGrove, Badlands,
        MushroomFields, IceSpikes, MangroveSwamp, StonyPeaks,
        SavannaPlateau, WindsweptSavanna, OldGrowthPineTaiga, SnowyTaiga,
        SnowyPlains, WarmOcean, LukewarmOcean, ColdOcean, DeepOcean,
        DeepColdOcean, DeepFrozenOcean, DesertLakes,
        RedwoodForest, AutumnForest, AlpineGrove
    };

    static int FloorDiv(int value, int divisor);
    static int PositiveMod(int value, int divisor);
    static std::size_t Index(int x, int y, int z);
    Biome GetBiome(int x, int z) const;
    int TerrainHeight(int x, int z) const;
    Chunk MakeChunk(int chunkX, int chunkZ) const;
    bool HasStoredChunk(int chunkX, int chunkZ) const;
    bool LoadStoredChunk(int chunkX, int chunkZ, Chunk& output) const;
    void StartNextChunkJob();
    void DiscardPendingMeshBuild();
    const Chunk* FindChunk(int chunkX, int chunkZ) const;
    Chunk* FindChunk(int chunkX, int chunkZ);
    void InvalidateChunkMesh(int chunkX, int chunkZ);
    void InvalidateChunkAndNeighbors(int chunkX, int chunkZ);

    std::uint32_t seed_;
    std::uint32_t generationVersion_{kCurrentGenerationVersion};
    std::string storagePath_;
    // Offsets point at the voxel payload in the last atomically committed MFVOX file.
    // A resident chunk always takes precedence over this older on-disk snapshot.
    std::map<std::pair<int, int>, std::uint64_t> storedChunkOffsets_;
    std::uint64_t worldRevision_{1u};
    std::shared_ptr<std::atomic<float>> lastChunkBuildMs_{
        std::make_shared<std::atomic<float>>(0.0f)
    };
    bool flatWorld_{false};
    bool generateStructures_{true};
    std::map<std::pair<int, int>, Chunk> chunks_;
    mutable std::map<std::pair<int, int>, ChunkMeshCache> chunkMeshCache_;
    mutable std::set<std::pair<int, int>> dirtyChunkMeshes_;
    std::deque<std::pair<int, int>> generationQueue_;
    std::set<std::pair<int, int>> queuedChunks_;
    // Results from an older player streaming window must never enter the active world.
    std::uint64_t generationRequestEpoch_{1};
    // RequestGenerateAround is called from the frame loop. Keep the active
    // streaming window stable so identical per-frame requests do not stale
    // worker results or enqueue duplicate chunk jobs.
    bool generationWindowValid_{false};
    int generationWindowCenterX_{0};
    int generationWindowCenterZ_{0};
    int generationWindowRadius_{-1};
    int generationWindowDirectionX_{0};
    int generationWindowDirectionZ_{0};
    struct ChunkJob {
        std::pair<int, int> key;
        std::uint64_t requestEpoch{0};
        std::future<Chunk> future;
    };
    // Reserve CPU for the renderer and the background mesher on mobile devices.
    static constexpr std::size_t kChunkWorkerCount = 1;
    static constexpr std::size_t kMeshWorkerCount = 1;
    std::vector<ChunkJob> pendingChunkJobs_;
    mutable std::future<AsyncMeshBuildResult> pendingMeshBuild_;
    mutable bool asyncMeshBuildDisabled_{false};
    bool asyncGenerationDisabled_{false};
};

void AppendCube(std::vector<WorldVertex>& output, const Vec3& center, const Vec3& half,
                const std::array<float, 3>& color);
void AppendTexturedBlockCube(std::vector<WorldVertex>& output, BlockId block,
                             const Vec3& center, const Vec3& half);
void AppendAnimatedTexturedBlockCube(std::vector<WorldVertex>& output, BlockId block,
                                     const Vec3& center, const Vec3& half,
                                     float yawRadians, float verticalOffset);

} // namespace minefade
