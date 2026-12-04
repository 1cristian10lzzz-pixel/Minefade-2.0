from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
UI = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")


def test_quickbar_has_nine_empty_slots_and_no_visible_slot_numbers():
    start = UI.index('<div id="quickbar">')
    end = UI.index("</div>", start)
    quickbar = UI[start:end]
    for slot in range(9):
        assert f'id="slot-{slot}"' in quickbar
        assert f'id="slot-{slot}">{slot + 1}</button>' not in quickbar


def test_quickbar_keeps_dynamic_item_icon_and_quantity_renderer():
    assert 'slotMarkup="<img src=\'minefade://block/' in ENGINE
    assert "class='slot-count'" in ENGINE
    assert "ui_.SetQuickbarSlot(static_cast<int>(i),slotMarkup" in ENGINE


def test_attack_button_is_removed_and_touch_uses_entity_hit_detection():
    assert 'id="attack"' not in UI
    assert "entities_.DamageNearest(player_.CameraPosition(), player_.Forward()," in ENGINE
    assert "firstPersonActionKind_ = 1;" in ENGINE


def test_inventory_has_all_36_slots_and_workbench_is_separate():
    assert "for (int slot = 0; slot < 36; ++slot)" in UI
    assert "for(std::size_t i=0;i<inventory_.counts.size();++i)" in ENGINE
    assert 'id="crafting-open"' not in UI
    assert 'std::string_view(lookedDefinition->key) == "crafting_table"' in ENGINE
    assert 'HandleUiAction("crafting-open")' in ENGINE


def test_inventory_uses_pixel_art_palette_and_health_is_red():
    assert "background:#ead4ad" in UI
    assert "border:3dp #5b3a22" in UI
    assert "#vitals-health-fill { background:#ef3340; }" in UI
