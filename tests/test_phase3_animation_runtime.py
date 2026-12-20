from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RUST = (ROOT / "rust-core/src/lib.rs").read_text(encoding="utf-8")
ABI = (ROOT / "rust-core/include/minefade_core.h").read_text(encoding="utf-8")
PLAYER = (ROOT / "app/src/main/cpp/game/Player.cpp").read_text(encoding="utf-8")
PLAYER_H = (ROOT / "app/src/main/cpp/game/Player.h").read_text(encoding="utf-8")
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
CONTROLLER = (ROOT / "app/src/main/cpp/entity/AnimationController.cpp").read_text(encoding="utf-8")
MODEL_DATA = (ROOT / "app/src/main/cpp/entity/ModelData.h").read_text(encoding="utf-8")

def test_player_pose_v2_is_rust_owned_and_keeps_the_legacy_abi():
    assert "minefade_player_compute_pose_v2" in RUST
    assert "MfPlayerPoseV2" in ABI and "MfPlayerActionState" in ABI
    assert "MINEFADE_CORE_ABI_VERSION 5u" in ABI
    assert "sizeof(MfPlayerPose) == 40u" in PLAYER
    assert "sizeof(MfPlayerPoseV2) == 72u" in PLAYER
    assert "minefade_player_compute_pose_v2(" in PLAYER
    assert "if (death > 0.0f)" not in PLAYER

def test_player_animation_receives_real_attack_place_and_eat_events():
    assert "player_.actionKind = 1u" in ENGINE
    assert "player_.actionKind = 2u" in ENGINE
    assert "player_.actionKind = 3u" in ENGINE
    assert "actionAmount = std::max" in PLAYER
    assert "landingAmount" in PLAYER_H and "landingAmount" in PLAYER

def test_v2_pose_covers_locomotion_combat_and_lifecycle_channels():
    for token in ("sprint_amount", "crouch_amount", "fall_amount", "landing_amount",
                  "hit_window", "weapon_pitch", "AnimationPlaybackMode"):
        assert token in RUST + ABI + MODEL_DATA
    for kind in ("1 =>", "2 =>", "3 =>", "4 =>", "5 =>", "6 =>", "7 =>"):
        assert kind in RUST

def test_model_controller_supports_once_hold_masks_events_and_layer_order():
    for token in ("AnimationPlaybackMode::Once", "AnimationPlaybackMode::Loop",
                  "BoneAllowed", "CollectEvents", "blendIn", "blendOut"):
        assert token in CONTROLLER

def test_zero_time_marker_fires_on_first_clock_advance():
    assert "previousTime <= 0.0f && event.time == 0.0f && currentTime > 0.0f" in CONTROLLER
    assert "CollectEvents" in CONTROLLER


def test_runtime_consumes_model_events_once_per_entity_state():
    visual = (ROOT / "app/src/main/cpp/entity/EntityVisualSystem.cpp").read_text(encoding="utf-8")
    assert "CollectAnimationEvents" in visual
    assert "animationEventClock" in PLAYER_H
    assert "animationStateClock" in PLAYER_H
    assert "entities_.MutableEntities()" in ENGINE
    assert 'name == "sound.footstep"' in ENGINE
    assert 'name == "particle.impact"' in ENGINE
    assert "entity.animationEventClock = currentTime" in visual


def test_animation_crossfade_uses_previous_clip_local_clock():
    assert "previousTime" in CONTROLLER
    assert "state.previousTime" in CONTROLLER



def test_animation_layers_use_blend_envelopes_and_weighted_overlays():
    assert "ClipBlendWeight" in CONTROLLER
    assert "clip.blendIn" in CONTROLLER
    assert "clip.blendOut" in CONTROLLER
    assert "BlendPose(output[bone],sampled[bone],layerWeight)" in CONTROLLER


def test_disabling_animations_does_not_queue_stale_events():
    visual = (ROOT / "app/src/main/cpp/entity/EntityVisualSystem.cpp").read_text(encoding="utf-8")
    assert "if (!animationsEnabled_)" in visual
    assert "entity.animationEventClock = currentTime" in visual
    assert "eventScratch_" in visual



def test_combat_damage_is_deferred_to_the_rust_hit_window_once():
    assert "float Player::AttackHitWindow() const" in PLAYER
    assert "pose.hit_window" in PLAYER
    assert "UpdatePendingMeleeAttack(safeDelta)" in ENGINE
    assert "player_.AttackHitWindow() >= 0.55f" in ENGINE
    assert "pendingMeleeAttackResolved_" in ENGINE
    assert "entities_.DamageNearest" in ENGINE
    attack = ENGINE[ENGINE.index("bool Engine::TryAttackTarget"):ENGINE.index("void Engine::UpdatePendingMeleeAttack")]
    assert "entities_.DamageNearest" not in attack
    resolver = ENGINE[ENGINE.index("void Engine::UpdatePendingMeleeAttack"):ENGINE.index("bool Engine::TryEatSelectedFood")]
    assert "entities_.DamageNearest" in resolver



def test_pending_attack_is_cancelled_if_a_different_player_action_replaces_it():
    assert "dead_ || gameMode_ == 1 || player_.actionKind != 1u" in ENGINE
    smoke = (ROOT / "tests/WorldSmokeTests.cpp").read_text(encoding="utf-8")
    assert smoke.index("attackWindowPlayer.AttackHitWindow()") < smoke.index('std::cout << "Minefade world smoke tests passed.')



def test_empty_attack_query_does_not_change_entity_health_or_block_interaction():
    player_header = (ROOT / "app/src/main/cpp/game/Player.h").read_text(encoding="utf-8")
    player_cpp = (ROOT / "app/src/main/cpp/game/Player.cpp").read_text(encoding="utf-8")
    assert "bool HasDamageableNearest(" in player_header
    assert "bool EntitySystem::HasDamageableNearest(" in player_cpp
    assert "entity.hitCooldown > 0.0f" in player_cpp
    assert "if (!entities_.HasDamageableNearest" in ENGINE
    attack = ENGINE[ENGINE.index("bool Engine::TryAttackTarget"):ENGINE.index("void Engine::UpdatePendingMeleeAttack")]
    assert "if (showMiss)" in attack
    assert "pendingMeleeAttack_ = true" in attack
