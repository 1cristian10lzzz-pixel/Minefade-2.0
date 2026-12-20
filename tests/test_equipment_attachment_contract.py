#!/usr/bin/env python3
"""Regression checks for the single player equipment/attachment system."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
REGISTRY = (ROOT / "app/src/main/cpp/game/EquipmentAttachmentSystem.h").read_text(encoding="utf-8")
PLAYER = (ROOT / "app/src/main/cpp/game/Player.cpp").read_text(encoding="utf-8")
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")


def test_one_registry_exposes_all_player_equipment_slots_and_sockets():
    assert "class EquipmentRegistry final" in REGISTRY
    assert "class AttachmentSystem final" in REGISTRY
    for socket in ("LeftHand", "RightHand", "Head", "Torso", "Belt", "Back", "LeftFoot", "RightFoot"):
        assert socket in REGISTRY
    assert "ResolveArmor" in REGISTRY and "ResolveHeldWeapon" in REGISTRY
    assert "ResolveStowedSword" in REGISTRY
    assert "slot < 9u" in REGISTRY


def test_armor_and_held_items_follow_animated_player_pivots():
    assert "AttachmentSystem::LeftArmPivot()" in PLAYER
    assert "AttachmentSystem::RightArmPivot()" in PLAYER
    assert "AttachmentSystem::LeftLegPivot()" in PLAYER
    assert "AttachmentSystem::RightLegPivot()" in PLAYER
    assert "EquipmentRegistry::ResolveArmor(inventory, 3u" in PLAYER
    assert "EquipmentRegistry::ResolveHeldWeapon(inventory, equipment)" in PLAYER
    assert "EquipmentRegistry::ResolveStowedSword(inventory, equipment)" in PLAYER


def test_local_third_person_receives_inventory_without_replacing_first_person_renderer():
    assert "player_.AppendMesh(entityMesh_, &inventory_);" in ENGINE
    assert "firstPersonRenderer_.Build(player_, selected, definition, leftHandedControls_);" in ENGINE



def test_equipped_armor_masks_covered_base_mesh_regions():
    assert "hasHelmet = EquipmentRegistry::ResolveArmor" in PLAYER
    assert "hasChestplate = EquipmentRegistry::ResolveArmor" in PLAYER
    assert "hasLeggings = EquipmentRegistry::ResolveArmor" in PLAYER
    assert "hasBoots = EquipmentRegistry::ResolveArmor" in PLAYER
    assert "if (!hasChestplate)" in PLAYER
    assert "if (!hasLeggings)" in PLAYER
    assert "if (!hasBoots)" in PLAYER
    assert "if (!hasHelmet)" in PLAYER



def test_equipped_cosmetic_chest_armour_is_masked_per_slot_not_globally():
    assert "if(appearance[4]>0 && !hasChestplate)" in PLAYER
    assert "EquipmentRegistry::HasEquippedArmor(inventory)" not in PLAYER
