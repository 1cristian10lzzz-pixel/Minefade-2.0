#!/usr/bin/env python3
"""Regression checks for material particles and native frame pacing."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENGINE_H = (ROOT / "app/src/main/cpp/engine/Engine.h").read_text(encoding="utf-8")
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
NATIVE = (ROOT / "app/src/main/cpp/NativeEngine.cpp").read_text(encoding="utf-8")
BRIDGE = (ROOT / "app/src/main/java/com/minefade/nativeengine/NativeBridge.java").read_text(encoding="utf-8")
SURFACE = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeSurfaceView.java").read_text(encoding="utf-8")
HOME = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeHomeScreen.java").read_text(encoding="utf-8")


def test_fps_limit_exposes_30_60_120_and_unlimited_choices():
    assert 'settingChoice("Límite de FPS"' in HOME
    for label in ("30 FPS", "60 FPS", "120 FPS", "Ilimitado"):
        assert label in HOME
    assert '"fps_limit"' in HOME and '"fps_limit"' in SURFACE
    assert "nativeSetTargetFps" in BRIDGE and "nativeSetTargetFps" in NATIVE
    assert "void SetTargetFps(int fps);" in ENGINE_H
    assert "targetFps_ = (fps == 30 || fps == 60 || fps == 120) ? fps : 0;" in ENGINE
    assert "std::this_thread::sleep_until(nextFrame)" in ENGINE


def test_surface_particles_are_material_specific_bounded_and_optional():
    assert 'settingSwitch("Partículas de superficie"' in HOME
    assert '"surface_particles"' in SURFACE
    assert "nativeSetParticleOptions" in BRIDGE and "nativeSetParticleOptions" in NATIVE
    assert "void SetParticleOptions(bool enabled, int quality);" in ENGINE_H
    assert "surfaceParticles_.size() >= 192u" in ENGINE
    assert "key.find(\"sand\")" in ENGINE
    assert "key.find(\"dirt\")" in ENGINE
    assert "key.find(\"deepslate\")" in ENGINE
    assert "key.find(\"stone\")" in ENGINE
    assert "key.find(\"snow\")" in ENGINE


def test_water_splash_and_lava_entry_particles_are_distinguished():
    assert "inWater && !wasInWater_" in ENGINE
    assert "inLava && !wasInLava_" in ENGINE
    assert "SpawnFluidEntryParticles(true" in ENGINE
    assert "SpawnFluidEntryParticles(false" in ENGINE
    assert "const std::array<float,3> color = water" in ENGINE


if __name__ == "__main__":
    test_fps_limit_exposes_30_60_120_and_unlimited_choices()
    test_surface_particles_are_material_specific_bounded_and_optional()
    test_water_splash_and_lava_entry_particles_are_distinguished()
    print("Minefade FPS and surface particle regressions passed.")
