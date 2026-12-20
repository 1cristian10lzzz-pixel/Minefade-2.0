from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RML = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
RML_H = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.h").read_text(encoding="utf-8")
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
ENGINE_H = (ROOT / "app/src/main/cpp/engine/Engine.h").read_text(encoding="utf-8")


def test_inventory_is_a_fixed_36_slot_nine_column_grid():
    assert "for (std::size_t slot = 0; slot < 36u; ++slot)" in ENGINE
    assert "id='inventory-slot-" in ENGINE
    assert "class='inventory-count'" in ENGINE
    assert "width: 9.7%" in RML
    assert "flex: 0 0 9.7%" in RML
    assert "MOCHILA · 36 ESPACIOS · 9 COLUMNAS" in RML
    assert "inventory-materials" not in RML[RML.index('<div id="inventory-panel"'):RML.index('<div id="crafting-panel"')]


def test_inventory_selection_shows_item_name_quantity_and_durability():
    assert "escapeMarkup(detailDefinition->nameEs)" in ENGINE
    assert 'std::to_string(detailCount)' in ENGINE
    assert "selected-durability" in ENGINE
    assert "SetSelectedItem(selectedMarkup)" in ENGINE


def test_crafting_search_and_only_available_filter_are_connected():
    assert 'id="crafting-search"' in RML
    assert "GetCraftingSearchValue() const" in RML
    assert "GetCraftingSearchValue() const" in RML_H
    assert 'action == "craft-search"' in ENGINE
    assert "craftingSearch_ = ui_.GetCraftingSearchValue()" in ENGINE
    assert 'action == "craft-only-available"' in ENGINE
    assert "craftingOnlyAvailable_" in ENGINE_H


def test_recipe_cards_show_output_ingredients_amounts_and_availability():
    assert "craft-recipe-output" in ENGINE
    assert "craft-ingredient" in ENGINE
    assert "craft-ingredient-count" in ENGINE
    assert "recipe-craftable" in ENGINE
    assert "recipe-unavailable" in ENGINE
    assert "inventory_.CountItem(ingredient.first) < ingredient.second" in ENGINE
    assert "mod->outputCount" in ENGINE


def test_crafting_only_opens_from_workbench_and_closes_to_world():
    panel = RML[RML.index('<div id="crafting-panel"'):RML.index('<div id="pause-panel"')]
    assert 'id="crafting-close"' in panel
    assert 'id="crafting-open"' not in panel
    assert 'HandleUiAction("crafting-open")' in ENGINE
    close = ENGINE[ENGINE.index('action == "crafting-close"'):]
    close = close[:close.index('} else if (action == "eat")')]
    assert "inventoryVisible_ = false" in close


def test_inventory_and_major_menus_use_warm_pixel_surfaces_not_black_panels():
    assert "background: #e4d2b3" in RML
    assert "background: #d6bd98" in RML
    assert "background: #ead9b9" in RML
    assert "#pause-panel, #pause-settings-panel, #death-panel" in RML


def test_inventory_and_crafting_use_column_layout_display_mode():
    assert 'columnPanel ? "flex" : "block"' in RML
    assert "height: auto; flex: 1; min-height: 0dp" in RML


def test_inventory_left_column_contains_real_clickable_recipe_catalog():
    panel = RML[RML.index('<div id="inventory-panel"'):RML.index('<div id="crafting-panel"')]
    assert 'id="inventory-catalog"' in panel
    assert 'class="inventory-catalog"' in panel
    assert "SetInventoryCatalogContents(inventoryMarkup)" in ENGINE
    assert 'inventory-recipe-' in RML
    assert "inventoryCatalogListeners_" in RML_H


def test_inventory_recipe_catalog_and_crafting_panel_have_separate_listener_ids():
    assert 'replaceAll(inventoryMarkup, "crafting-recipe-", "inventory-recipe-")' in ENGINE
    assert 'replaceAll(inventoryMarkup, "crafting-favorite-", "inventory-favorite-")' in ENGINE
    assert 'replaceAll(inventoryMarkup, "crafting-transfer-", "inventory-transfer-")' in ENGINE
    assert 'id="crafting-recipes"' in RML


def test_inventory_catalog_listeners_are_released_after_rml_context_shutdown():
    shutdown = RML[RML.index("void RmlUiRuntime::Shutdown()"):RML.index("void RmlUiRuntime::SetBlockAtlas")]
    assert "inventoryCatalogListeners_.clear();" in shutdown


def test_recipe_catalog_keeps_the_existing_responsive_inventory_column_rules():
    assert 'layout->SetProperty("flex-direction", wideLandscape ? "row" : "column")' in RML
    assert 'left->SetProperty("width", wideLandscape ? "34%" : "100%")' in RML
    assert 'right->SetProperty("width", wideLandscape ? "63%" : "100%")' in RML
    assert ".inventory-left { min-width:0dp; display:flex; flex-direction:column;" in RML
    assert ".inventory-left { width:42%; flex:0 0 42%; }" not in RML
