#!/usr/bin/env python3
"""Regression checks for animal facing, step motion and crouch support."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
PLAYER_CPP = (ROOT / "app/src/main/cpp/game/Player.cpp").read_text(encoding="utf-8")
PLAYER_H = (ROOT / "app/src/main/cpp/game/Player.h").read_text(encoding="utf-8")


def test_entity_mesh_uses_the_heading_calculated_from_its_motion():
    assert "AppendEntityBoxAnimatedFacing" in PLAYER_CPP
    assert "AppendPlayerBoxAnimated(output, anchor, yaw" in PLAYER_CPP
    assert "kPi * 0.5f - entity.yaw" in PLAYER_CPP
    assert "if (movedDistance > 0.0005f)" in PLAYER_CPP
    assert "entity.yaw = std::atan2(movedX, movedZ);" in PLAYER_CPP
    legacy = PLAYER_CPP[PLAYER_CPP.index("void EntitySystem::AppendLegacyMesh("):
                        PLAYER_CPP.index("void EnvironmentSystem::SetTimeOfDay(")]
    assert "AppendEntityBoxAnimated(output, entity.position" not in legacy
    assert "AppendEntityBoxAnimated(output,entity.position" not in legacy
    assert "AppendEntityBoxAnimatedFacing(output,entity.position,entity.yaw" in legacy


def test_animals_step_and_fall_using_runtime_vertical_velocity():
    update = PLAYER_CPP[PLAYER_CPP.index("void EntitySystem::Update("):
                        PLAYER_CPP.index("void EntitySystem::AppendMesh(")]
    assert "UpdateEntityVerticalMotion(entity, world, dt);" in update
    assert "entity.verticalVelocity = 6.5f;" in PLAYER_CPP
    assert "constexpr float gravity = 18.0f;" in PLAYER_CPP
    assert "nextY <= targetY" in PLAYER_CPP
    assert "entity.position.y = static_cast<float>(world.GetSurfaceHeight(" not in update


def test_crouching_requires_support_at_the_current_level():
    update = PLAYER_CPP[PLAYER_CPP.index("void Player::Update("):
                        PLAYER_CPP.index("bool Inventory::EquipArmorFromSlot")]
    assert "sameLevelSupport" in update
    assert "oneBlockStep" in update
    assert "state.movement_x = 0.0f;" in update
    assert "state.movement_y = 0.0f;" in update
