#!/usr/bin/env python3
"""Static integration checks for Minefade's GLES chunk renderer and atlas path."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
CPP = ROOT / "app/src/main/cpp"
ENGINE = (CPP / "engine/Engine.cpp").read_text(encoding="utf-8")
ENGINE_H = (CPP / "engine/Engine.h").read_text(encoding="utf-8")
WORLD = (CPP / "world/VoxelWorld.cpp").read_text(encoding="utf-8")
WORLD_H = (CPP / "world/VoxelWorld.h").read_text(encoding="utf-8")
RENDERER = (CPP / "render/WorldMeshRenderer.cpp").read_text(encoding="utf-8")
RENDERER_H = (CPP / "render/WorldMeshRenderer.h").read_text(encoding="utf-8")
CMAKE = (CPP / "CMakeLists.txt").read_text(encoding="utf-8")


def test_lod_is_optional_and_never_replaces_voxel_terrain():
    assert "SelectChunkLod" in WORLD
    assert "bool lodEnabled = false" in WORLD_H
    assert "result.lod = SelectChunkLod" in WORLD
    assert "if (result.lod >= 1 && def->shape == BlockShape::CrossPlant) continue;" in WORLD
    assert "IsLodDecorativeThin(*def)" in WORLD
    assert 'key == "waterlily" || key == "end_rod"' in WORLD
    assert "fluidHeights" not in WORLD
    assert "outerBorder" not in WORLD
    assert "outerBorder" not in WORLD_H
    assert "lod_enabled" in (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeHomeScreen.java").read_text(encoding="utf-8")
    assert "lodEnabled" in (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeSurfaceView.java").read_text(encoding="utf-8")
    assert "bool lodEnabled" in ENGINE_H


def test_terrain_gpu_resources_are_incremental_per_chunk():
    assert "render/WorldMeshRenderer.cpp" in CMAKE
    assert '#include "../render/WorldMeshRenderer.h"' in ENGINE_H
    assert "WorldMeshRenderer worldRenderer_;" in ENGINE_H
    assert "worldRenderer_.Sync(worldChunkViews_, player_.CameraPosition(),\n                             uploadBudget, byteBudget, timeBudgetMs, residentGpuBudget)" in ENGINE
    assert "world_.GetChunkMeshViews(centerX, centerZ, renderDistanceChunks_, worldChunkViews_)" in ENGINE
    assert "world_.BuildMesh(meshBuildScratch_" in ENGINE
    assert "meshBudget, false, lodEnabled_);" in ENGINE
    assert "existing->second.revision == view.revision" in RENDERER
    assert "const std::vector<ChunkMeshView>& chunkViews" in RENDERER_H
    assert "const std::vector<WorldVertex>* opaque" in WORLD_H
    assert "GL_DYNAMIC_DRAW" in RENDERER
    assert "glBufferSubData" in RENDERER
    assert "glBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(newCapacity)" in RENDERER
    assert "worldRenderer_.DrawOpaque(frustum)" in ENGINE
    assert "worldRenderer_.DrawTransparent(frustum, eye, worldChunkViews_)" in ENGINE
    assert "glBufferData(GL_ARRAY_BUFFER,\n                 static_cast<GLsizeiptr>(worldMesh_.size()" not in ENGINE
    assert "worldVao_" not in ENGINE and "transparentVao_" not in ENGINE
    assert "worldChunkRanges_" not in ENGINE
    assert "worldMesh_" not in ENGINE and "transparentWorldMesh_" not in ENGINE
    assert "worldChunkViews_.clear();" in ENGINE
    assert "meshBuildScratch_.clear();" in ENGINE
    assert "ResidentChunkCount" in RENDERER_H


def test_frustum_uses_real_mesh_height_bounds():
    assert "float minY{0.0f};" in WORLD_H
    assert "float maxY{0.0f};" in WORLD_H
    assert "range.minY=data.minY;" in WORLD
    assert "range.maxY=data.maxY;" in WORLD
    assert "staged.minY = view.minY;" in RENDERER
    assert "staged.maxY = view.maxY;" in RENDERER
    assert "existing->second = staged;" in RENDERER


def test_chunk_mesh_work_is_budgeted_and_nearby_first():
    signature = WORLD[WORLD.index("void VoxelWorld::BuildMesh"):WORLD.index("bool VoxelWorld::HasPendingMeshBuild")]
    assert "std::size_t meshBuildBudget" in signature
    assert "if (meshBuildBudget > 0u)" in WORLD
    assert "if (scheduled < meshBuildBudget)" in WORLD
    assert "constexpr std::size_t meshBudget = 1u;" in ENGINE
    assert "immutable one-chunk background path" in ENGINE
    assert "GPU upload throughput still follows the selected graphics profile" in ENGINE
    assert "kMeshWorkerCount,dirtyMeshCount" in WORLD
    assert "return distanceA < distanceB;" in WORLD
    assert "bool VoxelWorld::HasPendingMeshBuild" in WORLD
    assert "constexpr float kChunkMeshInterval = 1.0f / 30.0f;" in ENGINE
    assert "world_.HasPendingMeshBuild(meshCenterX, meshCenterZ, renderDistanceChunks_, lodEnabled_)" in ENGINE
    assert "worldChunkViews_)" in ENGINE
    assert "collectMergedMesh" in WORLD
    assert "if (!collectMergedMesh) return;" in WORLD
    assert "worldMesh_" not in ENGINE and "transparentWorldMesh_" not in ENGINE


def test_both_shaders_sample_raw_opengl_atlas_rows_without_double_flip():
    uv = "return vec2(pixel.x / atlasSize.x, pixel.y / atlasSize.y);"
    assert ENGINE.count(uv) == 2
    assert "1.0 - pixel.y / atlasSize.y" not in ENGINE
    assert "if (vColor.r < -1.5) material = SrgbToLinear(vec3(1.0, 0.43, 0.16));" in ENGINE
    assert "else if (vColor.r < -0.5) material = SrgbToLinear(vec3(0.36, 0.72, 0.91));" in ENGINE
    assert "vec3 nightSky = vec3(0.22, 0.29, 0.46);" in ENGINE
    assert "vec3 daySky = vec3(0.70, 0.82, 1.00);" in ENGINE
    assert "vec3 nightGround = vec3(0.12, 0.13, 0.20);" in ENGINE
    assert "vec3 dayGround = vec3(0.60, 0.46, 0.32);" in ENGINE
    assert "moonToSunTint" in ENGINE
    assert "in mediump vec3 vLighting;" in ENGINE
    assert ENGINE.count("SrgbToLinear(texel.rgb)") >= 2
    assert ENGINE.count("LinearToSrgb(mapped)") >= 2
    assert "SrgbToLinear(texel.rgb) * material * vLighting" in ENGINE


def test_gpu_chunk_uploads_are_bounded_and_nearest_first():
    assert "std::size_t maxChunkUploads" in RENDERER_H
    assert "PendingUploadCount()" in RENDERER_H
    assert "LastUploadCount()" in RENDERER_H
    assert "LastUploadBytes()" in RENDERER_H
    assert "PendingUploadBytes()" in RENDERER_H
    assert "ResidentGpuBytes()" in RENDERER_H
    assert "maxUploadBytes" in RENDERER_H
    assert "maxUploadMilliseconds" in RENDERER_H
    assert "std::sort(dirty.begin(), dirty.end()" in RENDERER
    assert "a.distanceSquared < b.distanceSquared" in RENDERER
    assert "if (attemptedUploads >= maxChunkUploads) break;" in RENDERER
    render = ENGINE[ENGINE.index("void Engine::Render()"):ENGINE.index("void Engine::Touch")]
    assert "UploadWorldMesh();" in render
    assert "glDisable(GL_SCISSOR_TEST);" in render
    assert "glViewport(0, 0, width_, height_);" in render
    assert "glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);" in render
    assert "glDepthMask(GL_TRUE);" in render


if __name__ == "__main__":
    test_lod_is_optional_and_never_replaces_voxel_terrain()
    test_terrain_gpu_resources_are_incremental_per_chunk()
    test_frustum_uses_real_mesh_height_bounds()
    test_chunk_mesh_work_is_budgeted_and_nearby_first()
    test_both_shaders_sample_raw_opengl_atlas_rows_without_double_flip()
    test_gpu_chunk_uploads_are_bounded_and_nearest_first()
    print("Minefade renderer invariants passed.")

def test_world_camera_and_fog_scale_with_render_distance():
    assert "WorldFarPlane(renderDistanceChunks_)" in ENGINE
    assert "WorldFogRange(renderDistanceChunks_, graphicsQuality_, worldFarPlane)" in ENGINE
    assert "out highp float vFogDistanceSquared;" in ENGINE
    assert "in highp float vFogDistanceSquared;" in ENGINE
    assert "uniform highp float uFogNear;" in ENGINE
    assert "uniform highp float uFogFar;" in ENGINE
    assert "0.08f, worldFarPlane" in ENGINE
    assert "std::min(120.0f, fogStart" not in ENGINE


def test_gpu_residency_has_a_profile_budget_and_far_chunk_eviction():
    assert "maxResidentGpuBytes" in RENDERER_H
    assert "maxResidentGpuBytes" in RENDERER
    assert "residentGpuBudget" in ENGINE
    assert "while (residentBytes > maxResidentGpuBytes" in RENDERER
    assert "farthestDistance" in RENDERER
    assert "Make room before rejecting a near chunk" in RENDERER
    assert "residentWithoutPrevious > maxResidentGpuBytes - candidate.uploadBytes" in RENDERER



def test_shader_paths_declare_matching_varyings_and_report_fallback():
    assert "Full world shader compiled and linked" in ENGINE
    assert "Fallback GLES world shader compiled and linked" in ENGINE
    fallback = ENGINE.split("constexpr char fallbackFragment[]", 1)[1]
    assert "in mediump vec3 vLighting;" in fallback
    assert "vWaterGlint" in ENGINE and "vLavaEmission" in ENGINE
    assert "uLavaAnimations == 1" in ENGINE

