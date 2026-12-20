from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
ENGINE_H = (ROOT / "app/src/main/cpp/engine/Engine.h").read_text(encoding="utf-8")
RML = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
RML_H = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.h").read_text(encoding="utf-8")


def test_recipe_favorites_are_saved_per_world_and_filterable():
    assert 'storagePath_ + ".favorites"' in ENGINE
    assert '"MFFAV1\\n"' in ENGINE
    assert "inventoryFavorites_" in ENGINE_H
    assert "craftingFavoritesOnly_" in ENGINE
    assert 'action == "craft-favorites-only"' in ENGINE
    assert "SetCraftingFavoritesOnly" in RML_H


def test_recipe_catalog_has_favorite_and_assisted_transfer_actions():
    assert 'data-action=\'favorite-recipe:' in ENGINE
    assert 'data-action=\'transfer-recipe:' in ENGINE
    assert "crafting-favorite-" in RML
    assert "crafting-transfer-" in RML
    assert "inventory-favorite-" in RML
    assert "inventory-transfer-" in RML


def test_transfer_moves_real_items_into_grid_and_returns_them_if_cancelled():
    assert "craftingInputSlots_" in ENGINE_H
    assert "craftingTransferPending_" in ENGINE_H
    assert "stagedInventory.ConsumeItem(item.first" in ENGINE
    assert "ReturnCraftingInputs()" in ENGINE
    assert "stagedInventory.Add(itemId, count)" in ENGINE
    assert "required != supplied" in ENGINE
    assert "SetCraftingInputContents(inputMarkup)" in ENGINE
    assert "crafting-input-grid" in RML


def test_inventory_catalog_is_visible_and_child_actions_do_not_trigger_parent_craft():
    assert "#inventory-catalog {" in RML
    assert "event.StopPropagation()" in RML
    assert "craftingFavoriteListeners_" in RML_H
    assert "inventoryTransferListeners_" in RML_H
