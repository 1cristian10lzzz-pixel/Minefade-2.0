#include "WorldMeshRenderer.h"
#include "minefade_core.h"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <limits>
#include <set>
#include <utility>
#include <vector>

namespace minefade {
namespace {
bool RustIntersectsAabb(const CameraFrustum& frustum,
                        float minX, float minY, float minZ,
                        float maxX, float maxY, float maxZ) noexcept {
    const float bounds[6] = {minX, minY, minZ, maxX, maxY, maxZ};
    float planes[24]{};
    for (std::size_t i = 0; i < frustum.planes.size(); ++i) {
        const FrustumPlane& plane = frustum.planes[i];
        planes[i * 4u] = plane.x;
        planes[i * 4u + 1u] = plane.y;
        planes[i * 4u + 2u] = plane.z;
        planes[i * 4u + 3u] = plane.d;
    }
    return minefade_render_aabb_visible(bounds, planes,
        frustum.valid ? 1u : 0u, 1.0f) != 0u;
}
} // namespace


WorldMeshRenderer::~WorldMeshRenderer() {
    Shutdown();
}

void WorldMeshRenderer::ReleasePass(GLuint& vao, GLuint& vbo,
                                    std::size_t& capacityBytes, GLsizei& drawCount) {
    if (vbo != 0) glDeleteBuffers(1, &vbo);
    if (vao != 0) glDeleteVertexArrays(1, &vao);
    vao = 0;
    vbo = 0;
    capacityBytes = 0u;
    drawCount = 0;
}

bool WorldMeshRenderer::UploadPass(GLuint& vao, GLuint& vbo,
                                   std::size_t& capacityBytes, GLsizei& drawCount,
                                   const std::vector<WorldVertex>& source,
                                   std::size_t first, std::size_t count) {
    if (count == 0u) {
        ReleasePass(vao, vbo, capacityBytes, drawCount);
        return true;
    }

    const std::size_t maxBufferBytes =
        static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max());
    if (first > source.size() || count > source.size() - first ||
        count > static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) ||
        count > maxBufferBytes / sizeof(WorldVertex)) {
        ReleasePass(vao, vbo, capacityBytes, drawCount);
        return false;
    }
    const std::size_t requiredBytes = count * sizeof(WorldVertex);
    if (requiredBytes == 0u || requiredBytes > maxBufferBytes) return false;

    GLint previousVertexArray = 0;
    GLint previousArrayBuffer = 0;
    glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVertexArray);
    glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previousArrayBuffer);

    if (vao == 0) glGenVertexArrays(1, &vao);
    if (vbo == 0) glGenBuffers(1, &vbo);
    if (vao == 0 || vbo == 0) {
        glBindVertexArray(static_cast<GLuint>(previousVertexArray));
        glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(previousArrayBuffer));
        ReleasePass(vao, vbo, capacityBytes, drawCount);
        return false;
    }

    glBindVertexArray(vao);
    glBindBuffer(GL_ARRAY_BUFFER, vbo);
    if (requiredBytes > capacityBytes) {
        // Grow geometrically so repeated edits do not reallocate the same VBO
        // every time its mesh changes size.
        std::size_t newCapacity = capacityBytes == 0u ? sizeof(WorldVertex) * 64u : capacityBytes;
        while (newCapacity < requiredBytes &&
               newCapacity <= maxBufferBytes / 2u) {
            newCapacity *= 2u;
        }
        if (newCapacity < requiredBytes || newCapacity > maxBufferBytes) {
            newCapacity = requiredBytes;
        }
        glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(newCapacity),
                     nullptr, GL_DYNAMIC_DRAW);
        capacityBytes = newCapacity;
    }
    glBufferSubData(GL_ARRAY_BUFFER, 0,
                    static_cast<GLsizeiptr>(requiredBytes),
                    source.data() + first);
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, x)));
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, nx)));
    glEnableVertexAttribArray(2);
    glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, r)));
    glEnableVertexAttribArray(3);
    glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, u)));
    glEnableVertexAttribArray(4);
    glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                          reinterpret_cast<const void*>(offsetof(WorldVertex, atlasTile)));

    // RmlUi and the world renderer share one GLES context. Do not leak our VAO
    // or array-buffer binding into the next renderer pass.
    glBindVertexArray(static_cast<GLuint>(previousVertexArray));
    glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(previousArrayBuffer));

    if (glGetError() != GL_NO_ERROR) {
        ReleasePass(vao, vbo, capacityBytes, drawCount);
        return false;
    }
    drawCount = static_cast<GLsizei>(count);
    return true;
}

bool WorldMeshRenderer::Sync(const std::vector<ChunkMeshView>& chunkViews,
                             const Vec3& cameraPosition,
                             std::size_t maxChunkUploads,
                             std::size_t maxUploadBytes,
                             double maxUploadMilliseconds,
                             std::size_t maxResidentGpuBytes) {
    struct DirtyChunk {
        const ChunkMeshView* view{nullptr};
        float distanceSquared{0.0f};
        std::size_t uploadBytes{0u};
    };

    std::set<std::pair<int, int>> active;
    std::vector<DirtyChunk> dirty;
    dirty.reserve(chunkViews.size());
    lastUploadCount_ = 0;
    pendingUploadCount_ = 0;
    lastUploadBytes_ = 0u;
    pendingUploadBytes_ = 0u;
    bool success = true;
    std::size_t totalDirtyBytes = 0u;

    const auto addSaturated = [](std::size_t a, std::size_t b) {
        return b > std::numeric_limits<std::size_t>::max() - a
            ? std::numeric_limits<std::size_t>::max() : a + b;
    };

    const auto residentBytesNow = [this, &addSaturated]() {
        std::size_t bytes = sortedTransparentCapacityBytes_;
        for (const auto& entry : chunks_) {
            bytes = addSaturated(bytes, entry.second.opaqueCapacityBytes);
            bytes = addSaturated(bytes, entry.second.transparentCapacityBytes);
        }
        return bytes;
    };
    std::size_t residentBytes = residentBytesNow();
    // A zero value means no additional cap was requested by the caller.
    if (maxResidentGpuBytes == 0u)
        maxResidentGpuBytes = std::numeric_limits<std::size_t>::max();

    for (const ChunkMeshView& view : chunkViews) {
        if (view.opaque == nullptr || view.transparent == nullptr) continue;
        const auto key = std::make_pair(view.chunkX, view.chunkZ);
        active.insert(key);
        const auto existing = chunks_.find(key);
        if (existing != chunks_.end() && existing->second.revision == view.revision) continue;

        const std::size_t opaqueBytes = view.opaque->size() >
                std::numeric_limits<std::size_t>::max() / sizeof(WorldVertex)
            ? std::numeric_limits<std::size_t>::max()
            : view.opaque->size() * sizeof(WorldVertex);
        const std::size_t transparentBytes = view.transparent->size() >
                std::numeric_limits<std::size_t>::max() / sizeof(WorldVertex)
            ? std::numeric_limits<std::size_t>::max()
            : view.transparent->size() * sizeof(WorldVertex);
        const std::size_t requiredBytes = addSaturated(opaqueBytes, transparentBytes);
        totalDirtyBytes = addSaturated(totalDirtyBytes, requiredBytes);

        const float centerX = static_cast<float>(view.chunkX * VoxelWorld::kChunkSize)
            + static_cast<float>(VoxelWorld::kChunkSize) * 0.5f;
        const float centerZ = static_cast<float>(view.chunkZ * VoxelWorld::kChunkSize)
            + static_cast<float>(VoxelWorld::kChunkSize) * 0.5f;
        const float dx = centerX - cameraPosition.x;
        const float dy = (view.minY + view.maxY) * 0.5f - cameraPosition.y;
        const float dz = centerZ - cameraPosition.z;
        dirty.push_back({&view, dx * dx + dy * dy + dz * dz, requiredBytes});
    }

    std::sort(dirty.begin(), dirty.end(), [](const DirtyChunk& a, const DirtyChunk& b) {
        if (a.distanceSquared != b.distanceSquared) return a.distanceSquared < b.distanceSquared;
        if (a.view->chunkX != b.view->chunkX) return a.view->chunkX < b.view->chunkX;
        return a.view->chunkZ < b.view->chunkZ;
    });

    const auto uploadStart = std::chrono::steady_clock::now();
    std::size_t attemptedUploads = 0u;
    for (const DirtyChunk& candidate : dirty) {
        if (attemptedUploads >= maxChunkUploads) break;
        if (attemptedUploads > 0u) {
            const double elapsedMs = std::chrono::duration<double, std::milli>(
                std::chrono::steady_clock::now() - uploadStart).count();
            if (elapsedMs >= std::max(0.0, maxUploadMilliseconds)) break;
            const std::size_t remainingBytes = lastUploadBytes_ >= maxUploadBytes
                ? 0u : maxUploadBytes - lastUploadBytes_;
            // Skip a too-large candidate but keep looking for smaller nearby
            // chunks that still fit. The first chunk is always admitted so a
            // large chunk cannot remain permanently stuck in the queue.
            if (candidate.uploadBytes > remainingBytes) continue;
        }

        const ChunkMeshView& view = *candidate.view;
        const auto key = std::make_pair(view.chunkX, view.chunkZ);
        const auto resident = chunks_.find(key);
        const std::size_t previousBytes = resident == chunks_.end() ? 0u :
            addSaturated(resident->second.opaqueCapacityBytes,
                         resident->second.transparentCapacityBytes);
        std::size_t residentWithoutPrevious = residentBytes >= previousBytes
            ? residentBytes - previousBytes : 0u;
        if (candidate.uploadBytes > maxResidentGpuBytes) continue;

        // Make room before rejecting a near chunk. Without this loop, the cache
        // could remain just below its cap forever and refuse every larger incoming
        // chunk even though distant GPU buffers are safe to discard.
        while (residentWithoutPrevious > maxResidentGpuBytes - candidate.uploadBytes) {
            auto farthest = chunks_.end();
            float farthestDistanceSquared = -1.0f;
            for (auto it = chunks_.begin(); it != chunks_.end(); ++it) {
                if (it->first == key) continue;
                const float centerX = static_cast<float>(it->first.first * VoxelWorld::kChunkSize) +
                                      static_cast<float>(VoxelWorld::kChunkSize) * 0.5f;
                const float centerZ = static_cast<float>(it->first.second * VoxelWorld::kChunkSize) +
                                      static_cast<float>(VoxelWorld::kChunkSize) * 0.5f;
                const float dx = centerX - cameraPosition.x;
                const float dy = (it->second.minY + it->second.maxY) * 0.5f -
                                 cameraPosition.y;
                const float dz = centerZ - cameraPosition.z;
                const float distanceSquared = dx * dx + dy * dy + dz * dz;
                if (distanceSquared > farthestDistanceSquared) {
                    farthestDistanceSquared = distanceSquared;
                    farthest = it;
                }
            }
            if (farthest == chunks_.end()) break;
            GpuChunk& gpu = farthest->second;
            const std::size_t releasedBytes = addSaturated(
                gpu.opaqueCapacityBytes, gpu.transparentCapacityBytes);
            ReleasePass(gpu.opaqueVao, gpu.opaqueVbo,
                        gpu.opaqueCapacityBytes, gpu.opaqueCount);
            ReleasePass(gpu.transparentVao, gpu.transparentVbo,
                        gpu.transparentCapacityBytes, gpu.transparentCount);
            chunks_.erase(farthest);
            residentBytes = residentBytes >= releasedBytes
                ? residentBytes - releasedBytes : 0u;
            residentWithoutPrevious = residentBytes >= previousBytes
                ? residentBytes - previousBytes : 0u;
        }
        if (residentWithoutPrevious > maxResidentGpuBytes - candidate.uploadBytes) continue;

        ++attemptedUploads;

        // Build both render passes into fresh GPU buffers. Never invalidate the
        // currently visible chunk if either new pass fails: the previous opaque
        // and transparent meshes remain a coherent pair until both uploads pass.
        GpuChunk staged{};
        const bool opaqueOk = UploadPass(staged.opaqueVao, staged.opaqueVbo,
            staged.opaqueCapacityBytes, staged.opaqueCount, *view.opaque, 0u, view.opaque->size());
        const bool transparentOk = UploadPass(staged.transparentVao, staged.transparentVbo,
            staged.transparentCapacityBytes, staged.transparentCount,
            *view.transparent, 0u, view.transparent->size());
        if (!opaqueOk || !transparentOk) {
            ReleasePass(staged.opaqueVao, staged.opaqueVbo,
                        staged.opaqueCapacityBytes, staged.opaqueCount);
            ReleasePass(staged.transparentVao, staged.transparentVbo,
                        staged.transparentCapacityBytes, staged.transparentCount);
            // Do not keep drawing the previous revision when its replacement
            // failed. That would make removed blocks reappear as stale GPU faces.
            // The next Sync call will retry because no resident revision remains.
            const auto stale = chunks_.find(key);
            if (stale != chunks_.end()) {
                const std::size_t oldBytes = addSaturated(
                    stale->second.opaqueCapacityBytes, stale->second.transparentCapacityBytes);
                residentBytes = residentBytes >= oldBytes ? residentBytes - oldBytes : 0u;
                GpuChunk& previous = stale->second;
                ReleasePass(previous.opaqueVao, previous.opaqueVbo,
                            previous.opaqueCapacityBytes, previous.opaqueCount);
                ReleasePass(previous.transparentVao, previous.transparentVbo,
                            previous.transparentCapacityBytes, previous.transparentCount);
                chunks_.erase(stale);
            }
            success = false;
            continue;
        }

        staged.revision = view.revision;
        staged.minY = view.minY;
        staged.maxY = view.maxY;
        const std::size_t stagedBytes = addSaturated(
            staged.opaqueCapacityBytes, staged.transparentCapacityBytes);
        const auto existing = chunks_.find(key);
        if (existing == chunks_.end()) {
            chunks_.emplace(key, staged);
            residentBytes = addSaturated(residentBytes, stagedBytes);
        } else {
            GpuChunk previous = existing->second;
            const std::size_t oldBytes = addSaturated(
                previous.opaqueCapacityBytes, previous.transparentCapacityBytes);
            existing->second = staged;
            residentBytes = addSaturated(
                residentBytes >= oldBytes ? residentBytes - oldBytes : 0u, stagedBytes);
            ReleasePass(previous.opaqueVao, previous.opaqueVbo,
                        previous.opaqueCapacityBytes, previous.opaqueCount);
            ReleasePass(previous.transparentVao, previous.transparentVbo,
                        previous.transparentCapacityBytes, previous.transparentCount);
        }

        lastUploadBytes_ = addSaturated(lastUploadBytes_, candidate.uploadBytes);
        ++lastUploadCount_;
    }

    for (auto it = chunks_.begin(); it != chunks_.end();) {
        if (active.find(it->first) == active.end()) {
            GpuChunk& gpu = it->second;
            const std::size_t releasedBytes = addSaturated(
                gpu.opaqueCapacityBytes, gpu.transparentCapacityBytes);
            residentBytes = residentBytes >= releasedBytes
                ? residentBytes - releasedBytes : 0u;
            ReleasePass(gpu.opaqueVao, gpu.opaqueVbo,
                        gpu.opaqueCapacityBytes, gpu.opaqueCount);
            ReleasePass(gpu.transparentVao, gpu.transparentVbo,
                        gpu.transparentCapacityBytes, gpu.transparentCount);
            it = chunks_.erase(it);
        } else {
            ++it;
        }
    }

    // The hard cap applies to active GPU chunk buffers too. Keep the nearest
    // resident chunks and release the farthest ones when the camera moves or
    // the selected graphics profile lowers its memory allowance.
    while (residentBytes > maxResidentGpuBytes && !chunks_.empty()) {
        auto farthest = chunks_.end();
        float farthestDistance = -1.0f;
        for (auto it = chunks_.begin(); it != chunks_.end(); ++it) {
            const float centerX = static_cast<float>(it->first.first * VoxelWorld::kChunkSize) +
                                  static_cast<float>(VoxelWorld::kChunkSize) * 0.5f;
            const float centerZ = static_cast<float>(it->first.second * VoxelWorld::kChunkSize) +
                                  static_cast<float>(VoxelWorld::kChunkSize) * 0.5f;
            const float dx = centerX - cameraPosition.x;
            const float dy = (it->second.minY + it->second.maxY) * 0.5f - cameraPosition.y;
            const float dz = centerZ - cameraPosition.z;
            const float distanceSquared = dx * dx + dy * dy + dz * dz;
            if (distanceSquared > farthestDistance) {
                farthestDistance = distanceSquared;
                farthest = it;
            }
        }
        if (farthest == chunks_.end()) break;
        GpuChunk& gpu = farthest->second;
        const std::size_t releasedBytes = addSaturated(
            gpu.opaqueCapacityBytes, gpu.transparentCapacityBytes);
        ReleasePass(gpu.opaqueVao, gpu.opaqueVbo,
                    gpu.opaqueCapacityBytes, gpu.opaqueCount);
        ReleasePass(gpu.transparentVao, gpu.transparentVbo,
                    gpu.transparentCapacityBytes, gpu.transparentCount);
        chunks_.erase(farthest);
        residentBytes = residentBytes >= releasedBytes ? residentBytes - releasedBytes : 0u;
    }

    std::size_t opaqueTotal = 0u;
    std::size_t transparentTotal = 0u;
    residentGpuBytes_ = 0u;
    for (const auto& entry : chunks_) {
        opaqueTotal += static_cast<std::size_t>(entry.second.opaqueCount);
        transparentTotal += static_cast<std::size_t>(entry.second.transparentCount);
        residentGpuBytes_ = addSaturated(residentGpuBytes_, entry.second.opaqueCapacityBytes);
        residentGpuBytes_ = addSaturated(residentGpuBytes_, entry.second.transparentCapacityBytes);
    }
    residentGpuBytes_ = addSaturated(residentGpuBytes_, sortedTransparentCapacityBytes_);
    opaqueVertexCount_ = static_cast<GLsizei>(std::min(
        opaqueTotal, static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())));
    transparentVertexCount_ = static_cast<GLsizei>(std::min(
        transparentTotal, static_cast<std::size_t>(std::numeric_limits<GLsizei>::max())));
    pendingUploadCount_ = dirty.size() - std::min(dirty.size(), lastUploadCount_);
    pendingUploadBytes_ = totalDirtyBytes > lastUploadBytes_
        ? totalDirtyBytes - lastUploadBytes_ : 0u;
    return success;
}
bool WorldMeshRenderer::IsVisible(const ChunkMeshRange& range,
                                  const CameraFrustum& frustum) noexcept {
    const float minX = static_cast<float>(range.chunkX * VoxelWorld::kChunkSize);
    const float minZ = static_cast<float>(range.chunkZ * VoxelWorld::kChunkSize);
    const float minY = std::max(0.0f, range.minY - 1.0f);
    const float maxY = std::min(static_cast<float>(VoxelWorld::kWorldHeight),
                                range.maxY + 1.0f);
    return RustIntersectsAabb(frustum, minX, minY, minZ,
        minX + static_cast<float>(VoxelWorld::kChunkSize), maxY,
        minZ + static_cast<float>(VoxelWorld::kChunkSize));
}

void WorldMeshRenderer::DrawOpaque(const CameraFrustum& frustum) const {
    for (const auto& entry : chunks_) {
        const auto& key = entry.first;
        const GpuChunk& gpu = entry.second;
        if (gpu.opaqueVao == 0 || gpu.opaqueCount <= 0) continue;
        const float minX = static_cast<float>(key.first * VoxelWorld::kChunkSize);
        const float minZ = static_cast<float>(key.second * VoxelWorld::kChunkSize);
        const float minY = std::max(0.0f, gpu.minY - 1.0f);
        const float maxY = std::min(static_cast<float>(VoxelWorld::kWorldHeight),
                                    gpu.maxY + 1.0f);
        if (!RustIntersectsAabb(frustum, minX, minY, minZ,
                minX + static_cast<float>(VoxelWorld::kChunkSize), maxY,
                minZ + static_cast<float>(VoxelWorld::kChunkSize))) continue;
        glBindVertexArray(gpu.opaqueVao);
        glDrawArrays(GL_TRIANGLES, 0, gpu.opaqueCount);
    }
    glBindVertexArray(0);
}

void WorldMeshRenderer::DrawTransparent(
        const CameraFrustum& frustum, const Vec3& cameraPosition,
        const std::vector<ChunkMeshView>& chunkViews) {
    struct TriangleRef {
        float distanceSquared{0.0f};
        const WorldVertex* vertices{nullptr};
    };
    std::vector<TriangleRef> triangles;
    // Bound the transient sort list on mobile. Extremely dense distant water
    // falls back to stable far-to-near chunk sorting instead of allocating
    // unbounded temporary memory or stalling the frame.
    // 24k triangles cap the CPU vertex payload at roughly 3.3 MiB; the temporary
    // GPU upload is bounded to the same payload size, before vector overhead. If the visible scene is
    // denser, draw the complete per-chunk transparent meshes through the
    // bounded far-to-near fallback instead of truncating visible geometry.
    constexpr std::size_t kMaxSortedTriangles = 24000u;
    bool exceededSortBudget = false;

    for (const ChunkMeshView& view : chunkViews) {
        if (view.transparent == nullptr || view.transparent->size() < 3u) continue;
        const float minX = static_cast<float>(view.chunkX * VoxelWorld::kChunkSize);
        const float minZ = static_cast<float>(view.chunkZ * VoxelWorld::kChunkSize);
        const float minY = std::max(0.0f, view.minY - 1.0f);
        const float maxY = std::min(static_cast<float>(VoxelWorld::kWorldHeight),
                                    view.maxY + 1.0f);
        if (!RustIntersectsAabb(frustum, minX, minY, minZ,
                minX + static_cast<float>(VoxelWorld::kChunkSize), maxY,
                minZ + static_cast<float>(VoxelWorld::kChunkSize))) continue;

        const std::vector<WorldVertex>& source = *view.transparent;
        for (std::size_t i = 0; i + 2u < source.size(); i += 3u) {
            const WorldVertex* triangle = source.data() + i;
            const float cx = (triangle[0].x + triangle[1].x + triangle[2].x) / 3.0f;
            const float cy = (triangle[0].y + triangle[1].y + triangle[2].y) / 3.0f;
            const float cz = (triangle[0].z + triangle[1].z + triangle[2].z) / 3.0f;
            const float dx = cx - cameraPosition.x;
            const float dy = cy - cameraPosition.y;
            const float dz = cz - cameraPosition.z;
            if (triangles.size() >= kMaxSortedTriangles) {
                exceededSortBudget = true;
                break;
            }
            triangles.push_back({dx * dx + dy * dy + dz * dz, triangle});
        }
        if (exceededSortBudget) break;
    }

    if (!exceededSortBudget && !triangles.empty() && triangles.size() <= kMaxSortedTriangles &&
        triangles.size() <= static_cast<std::size_t>(std::numeric_limits<GLsizei>::max()) / 3u) {
        std::sort(triangles.begin(), triangles.end(),
            [](const TriangleRef& a, const TriangleRef& b) {
                return a.distanceSquared > b.distanceSquared;
            });

        sortedTransparentVertices_.clear();
        sortedTransparentVertices_.reserve(triangles.size() * 3u);
        for (const TriangleRef& triangle : triangles) {
            sortedTransparentVertices_.push_back(triangle.vertices[0]);
            sortedTransparentVertices_.push_back(triangle.vertices[1]);
            sortedTransparentVertices_.push_back(triangle.vertices[2]);
        }

        const std::size_t maxBufferBytes =
            static_cast<std::size_t>(std::numeric_limits<GLsizeiptr>::max());
        const std::size_t requiredBytes = sortedTransparentVertices_.size() * sizeof(WorldVertex);
        if (requiredBytes > 0u && requiredBytes <= maxBufferBytes) {
            GLint previousVertexArray = 0;
            GLint previousArrayBuffer = 0;
            glGetIntegerv(GL_VERTEX_ARRAY_BINDING, &previousVertexArray);
            glGetIntegerv(GL_ARRAY_BUFFER_BINDING, &previousArrayBuffer);

            if (sortedTransparentVao_ == 0) glGenVertexArrays(1, &sortedTransparentVao_);
            if (sortedTransparentVbo_ == 0) glGenBuffers(1, &sortedTransparentVbo_);
            bool uploaded = sortedTransparentVao_ != 0 && sortedTransparentVbo_ != 0;
            if (uploaded) {
                glBindVertexArray(sortedTransparentVao_);
                glBindBuffer(GL_ARRAY_BUFFER, sortedTransparentVbo_);
                if (requiredBytes > sortedTransparentCapacityBytes_) {
                    std::size_t capacity = sortedTransparentCapacityBytes_ == 0u
                        ? sizeof(WorldVertex) * 1024u : sortedTransparentCapacityBytes_;
                    while (capacity < requiredBytes && capacity <= maxBufferBytes / 2u)
                        capacity *= 2u;
                    if (capacity < requiredBytes || capacity > maxBufferBytes)
                        capacity = requiredBytes;
                    glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(capacity),
                                 nullptr, GL_STREAM_DRAW);
                    sortedTransparentCapacityBytes_ = capacity;
                }
                glBufferSubData(GL_ARRAY_BUFFER, 0,
                    static_cast<GLsizeiptr>(requiredBytes), sortedTransparentVertices_.data());
                glEnableVertexAttribArray(0);
                glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                    reinterpret_cast<const void*>(offsetof(WorldVertex, x)));
                glEnableVertexAttribArray(1);
                glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                    reinterpret_cast<const void*>(offsetof(WorldVertex, nx)));
                glEnableVertexAttribArray(2);
                glVertexAttribPointer(2, 3, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                    reinterpret_cast<const void*>(offsetof(WorldVertex, r)));
                glEnableVertexAttribArray(3);
                glVertexAttribPointer(3, 2, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                    reinterpret_cast<const void*>(offsetof(WorldVertex, u)));
                glEnableVertexAttribArray(4);
                glVertexAttribPointer(4, 1, GL_FLOAT, GL_FALSE, sizeof(WorldVertex),
                    reinterpret_cast<const void*>(offsetof(WorldVertex, atlasTile)));
                uploaded = glGetError() == GL_NO_ERROR;
            }

            glBindVertexArray(static_cast<GLuint>(previousVertexArray));
            glBindBuffer(GL_ARRAY_BUFFER, static_cast<GLuint>(previousArrayBuffer));
            if (uploaded) {
                glBindVertexArray(sortedTransparentVao_);
                glDrawArrays(GL_TRIANGLES, 0, static_cast<GLsizei>(sortedTransparentVertices_.size()));
                glBindVertexArray(static_cast<GLuint>(previousVertexArray));
                return;
            }
        }
    }

    // Safe fallback for empty, oversized, or failed transient uploads.
    struct VisibleChunk {
        float distanceSquared{0.0f};
        const GpuChunk* gpu{nullptr};
    };
    std::vector<VisibleChunk> visible;
    visible.reserve(chunks_.size());
    for (const auto& entry : chunks_) {
        const auto& key = entry.first;
        const GpuChunk& gpu = entry.second;
        if (gpu.transparentVao == 0 || gpu.transparentCount <= 0) continue;
        const float minX = static_cast<float>(key.first * VoxelWorld::kChunkSize);
        const float minZ = static_cast<float>(key.second * VoxelWorld::kChunkSize);
        const float minY = std::max(0.0f, gpu.minY - 1.0f);
        const float maxY = std::min(static_cast<float>(VoxelWorld::kWorldHeight),
                                    gpu.maxY + 1.0f);
        if (!RustIntersectsAabb(frustum, minX, minY, minZ,
                minX + static_cast<float>(VoxelWorld::kChunkSize), maxY,
                minZ + static_cast<float>(VoxelWorld::kChunkSize))) continue;
        const float dx = minX + VoxelWorld::kChunkSize * 0.5f - cameraPosition.x;
        const float dy = (minY + maxY) * 0.5f - cameraPosition.y;
        const float dz = minZ + VoxelWorld::kChunkSize * 0.5f - cameraPosition.z;
        visible.push_back({dx * dx + dy * dy + dz * dz, &gpu});
    }
    std::sort(visible.begin(), visible.end(),
        [](const VisibleChunk& a, const VisibleChunk& b) {
            return a.distanceSquared > b.distanceSquared;
        });
    for (const VisibleChunk& chunk : visible) {
        glBindVertexArray(chunk.gpu->transparentVao);
        glDrawArrays(GL_TRIANGLES, 0, chunk.gpu->transparentCount);
    }
    glBindVertexArray(0);
}
void WorldMeshRenderer::Shutdown() {
    for (auto& entry : chunks_) {
        GpuChunk& gpu = entry.second;
        ReleasePass(gpu.opaqueVao, gpu.opaqueVbo, gpu.opaqueCapacityBytes, gpu.opaqueCount);
        ReleasePass(gpu.transparentVao, gpu.transparentVbo,
                    gpu.transparentCapacityBytes, gpu.transparentCount);
    }
    chunks_.clear();
    if (sortedTransparentVbo_ != 0) glDeleteBuffers(1, &sortedTransparentVbo_);
    if (sortedTransparentVao_ != 0) glDeleteVertexArrays(1, &sortedTransparentVao_);
    sortedTransparentVbo_ = 0;
    sortedTransparentVao_ = 0;
    sortedTransparentCapacityBytes_ = 0u;
    sortedTransparentVertices_.clear();
    opaqueVertexCount_ = 0;
    transparentVertexCount_ = 0;
    lastUploadCount_ = 0;
    pendingUploadCount_ = 0;
    lastUploadBytes_ = 0u;
    pendingUploadBytes_ = 0u;
    residentGpuBytes_ = 0u;
}

} // namespace minefade
