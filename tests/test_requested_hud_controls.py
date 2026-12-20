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

def test_android_fallback_hud_keeps_fps_and_minimap_when_rmlui_is_unavailable():
    assert 'output << "v2|"' in ENGINE
    assert "minimapSnapshot_" in ENGINE
    assert "fallbackStatsLabel" in FALLBACK
    assert "fallbackMinimapLabel" in FALLBACK
    assert "updateFallbackMinimap(values[11], mapX, mapZ)" in FALLBACK
    assert "requestHudSnapshot" in FALLBACK


def test_inventory_grid_keeps_nine_columns_at_mobile_landscape_widths():
    assert "#inventory-items .inventory-row { width: 9.5%;" in HUD
    assert "flex-shrink: 0" in HUD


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
    assert "#vitals-health-fill { background: #ff5e63; }" in HUD
    assert "border-radius: 0dp" in HUD
    assert "crafting_table" in ENGINE


def test_save_and_exit_returns_to_the_in_app_home_screen():
    exit_branch = FALLBACK[FALLBACK.index("if (NativeBridge.nativeConsumeExitRequest())"):]
    exit_branch = exit_branch[:exit_branch.index("} catch")]
    assert "showHome();" in exit_branch
    assert "finish();" not in exit_branch


def test_quickbar_parent_is_transparent_and_jump_target_is_compact():
    start = HUD.index("void RmlUiRuntime::ApplyResponsiveLayout()")
    end = HUD.index("\nvoid RmlUiRuntime::UpdateAndRender()", start)
    layout = HUD[start:end]
    assert 'quickbar->SetProperty("background-color", "transparent");' in layout
    assert 'quickbar->SetProperty("background-image", "none");' in layout
    assert 'quickbar->SetProperty("border", "0dp transparent");' in layout
    assert 'quickbar->SetProperty("box-shadow", "none");' in layout
    assert "constexpr float kJumpSizeDp = 48.0f;" in layout
    assert 'jump->SetProperty("width", std::to_string(kJumpSizeDp) + "dp");' in layout
    assert 'jump->SetProperty("height", std::to_string(kJumpSizeDp) + "dp");' in layout
    assert 'minimap->SetProperty("background-color", "#10171de0");' in layout
    assert '"chat", "minimap", "inventory"' in layout
    assert 'applyAbsolute(document_->GetElementById("minimap")' in layout
    assert 'positionX(4u, kMinimapWidthDp)' not in layout
    for control in ("starter-chest-open", "chat", "minimap", "inventory", "perspective",
                    "pause", "jump", "crouch", "attack", "resume", "save", "save-exit"):
        assert f'"{control}"' in layout


def test_android_fallback_topbar_has_working_chat_and_map_actions():
    assert "FALLBACK_TAG_CHAT = -105" in FALLBACK
    assert 'statusButton("▱", false)' in FALLBACK
    assert 'statusButton("◎", false)' in FALLBACK
    assert "else if (tag == FALLBACK_TAG_CHAT) showCommandDialog();" in FALLBACK
    assert "if (tag == FALLBACK_TAG_MINIMAP) surfaceView.dispatchFallbackAction(11, true);" in FALLBACK
    assert "fallbackOverlay" in FALLBACK and "dispatchFallbackOverlayTouch" in FALLBACK


def test_core_game_hud_actions_are_registered_for_direct_tap_dispatch():
    assert 'AttachAction("chat", "chat");' in HUD
    assert 'AttachAction("minimap", "map-toggle");' in HUD
    assert 'AttachAction("map-open", "map-toggle");' not in HUD
    assert 'AttachAction("inventory", "inventory");' in HUD
    assert 'AttachAction("perspective", "perspective");' in HUD
    assert 'AttachAction("pause", "pause");' in HUD
    assert 'AttachAction("jump", "jump");' in HUD
    assert "for (int slot = 0; slot < 9; ++slot)" in HUD
    assert "action == \"jump\"" in ENGINE
    assert "action == \"inventory\"" in ENGINE
    assert "action == \"pause\"" in ENGINE
