from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
FIRST_PERSON = (ROOT / "app/src/main/cpp/render/FirstPersonRenderer.cpp").read_text(encoding="utf-8")


def test_first_person_viewmodel_is_offset_right_and_back_without_changing_camera():
    assert "const float handSide = leftHandedControls_ ? -1.0f : 1.0f;" in ENGINE
    assert "viewModel.v[12] = handSide * 0.035f" in ENGINE
    assert "viewModel.v[14] = -0.045f;" in ENGINE
    assert "const Mat4 viewModelProjection = Multiply(projection, viewModel);" in ENGINE


def test_first_person_hand_keeps_player_skin_and_sleeve_appearance():
    assert "player.FirstPersonSleeveColor()" in FIRST_PERSON
    assert "player.FirstPersonSkinColor()" in FIRST_PERSON
    assert "AppendSolidBox(armVertices_" in FIRST_PERSON


def test_item_models_keep_distinct_tool_silhouettes_and_real_block_atlas_tiles():
    for kind in ("_pickaxe", "_axe", "_shovel", "_sword", "_hoe"):
        assert kind in FIRST_PERSON
    assert "AppendTexturedBlockCube(heldAtlasVertices_" in FIRST_PERSON
    assert "heldColorVertices_" in FIRST_PERSON


def test_viewmodel_animation_has_walk_idle_switch_and_action_motion():
    assert "walkSway" in ENGINE
    assert "idleSway" in ENGINE
    assert "switchDip" in ENGINE
    assert "actionAngle" in ENGINE
    assert "walkBob" in ENGINE
