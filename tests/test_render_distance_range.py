#!/usr/bin/env python3
"""Render distance must remain bounded consistently across UI, engine and world streaming."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
ENGINE_H = (ROOT / "app/src/main/cpp/engine/Engine.h").read_text(encoding="utf-8")
WORLD = (ROOT / "app/src/main/cpp/world/VoxelWorld.cpp").read_text(encoding="utf-8")
UI = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
UI_H = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.h").read_text(encoding="utf-8")


def test_render_distance_is_two_to_sixteen_chunks_everywhere():
    assert "renderDistanceChunks_{8}" in ENGINE_H
    assert "pendingRenderDistanceChunks_{8}" in ENGINE_H
    assert "std::clamp(renderDistanceChunks,2,16)" in ENGINE
    assert "std::clamp(renderDistanceChunks_ + direction, 2, 16)" in ENGINE
    assert WORLD.count("std::clamp(radiusInChunks, 0, 16)") == 1
    assert WORLD.count("std::clamp(radiusInChunks,0,16)") == 1
    assert "float forwardX = 0.0f, float forwardZ = 0.0f" in (ROOT / "app/src/main/cpp/world/VoxelWorld.h").read_text(encoding="utf-8")
    assert "const float aheadA" in WORLD and "return aheadA > aheadB" in WORLD
    assert "generationWindowDirectionX_" in WORLD and "generationWindowDirectionZ_" in WORLD
    assert "Eight-way heading quantisation" in WORLD
    assert "player_.Forward().x, player_.Forward().z" in ENGINE
    assert "constexpr std::size_t meshBudget = 1u;" in ENGINE
    assert "immutable one-chunk background path" in ENGINE


def test_pause_menu_has_operational_increment_and_decrement_controls():
    assert 'id="render-distance-down"' in UI
    assert 'id="render-distance-up"' in UI
    assert 'id="render-distance-value"' in UI
    assert 'AttachAction("render-distance-down", "render-distance-down")' in UI
    assert 'AttachAction("render-distance-up", "render-distance-up")' in UI
    assert "void SetRenderDistanceChunks(int chunks);" in UI_H
    assert "std::clamp(chunks, 2, 16)" in UI
    assert "SetRenderDistanceChunks(renderDistanceChunks_)" in ENGINE


if __name__ == "__main__":
    test_render_distance_is_two_to_sixteen_chunks_everywhere()
    test_pause_menu_has_operational_increment_and_decrement_controls()
    print("Minefade render distance 2-16 checks passed.")
