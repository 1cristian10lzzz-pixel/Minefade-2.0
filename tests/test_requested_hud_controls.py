from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HUD = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
FALLBACK = (ROOT / "app/src/main/java/com/minefade/nativeengine/MainActivity.java").read_text(encoding="utf-8")


def test_quickbar_uses_item_icons_and_counts_without_slot_numbers():
    for slot in range(9):
        assert f'id="slot-{slot}"></button>' in HUD
        assert f'id="slot-{slot}">{slot + 1}</button>' not in HUD
    assert "slot-count" in ENGINE
    assert "minefade://block/" in ENGINE
    assert 'Integer.toString(i + 1)' not in FALLBACK
    assert '(i + 1) + "\\n"' not in FALLBACK


def test_fps_and_minimap_are_present_in_the_live_hud():
    assert 'id="stats"' in HUD
    assert "FPS %.0f" in ENGINE
    assert 'id="minimap"' in HUD
    assert 'id="minimap-grid"' in HUD


def test_inventory_does_not_offer_crafting_without_a_workbench():
    assert 'id="crafting-open"' not in HUD
    assert 'std::string_view(lookedDefinition->key) == "crafting_table"' in ENGINE
    assert 'HandleUiAction("crafting-open")' in ENGINE
    close = ENGINE[ENGINE.index('action == "crafting-close"'):]
    close = close[:close.index('} else if (action == "eat")')]
    assert "inventoryVisible_ = true" not in close


def test_attack_uses_screen_tap_and_no_dedicated_attack_button():
    assert '<button id="attack">' not in HUD
    assert 'TextView attack = statusButton("⚔", false)' not in FALLBACK
    assert "TryAttackTarget(false)" in ENGINE
    assert "bool Engine::TryAttackTarget(bool showMiss)" in ENGINE
    assert "entities_.DamageNearest" in ENGINE


def test_health_bar_uses_heart_red_and_inventory_has_pixel_edges():
    assert "#vitals-health-fill { background: #e34b55; }" in HUD
    assert "border-radius: 0dp" in HUD
    assert "crafting_table" in ENGINE


def test_save_and_exit_returns_to_the_in_app_home_screen():
    exit_branch = FALLBACK[FALLBACK.index("if (NativeBridge.nativeConsumeExitRequest())"):]
    exit_branch = exit_branch[:exit_branch.index("} catch")]
    assert "showHome();" in exit_branch
    assert "finish();" not in exit_branch
