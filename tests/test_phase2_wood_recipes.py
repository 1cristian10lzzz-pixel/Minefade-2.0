from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
GENERATOR = (ROOT / "tools/generate_block_catalog.py").read_text(encoding="utf-8")
CATALOG_TEST = (ROOT / "tests/test_block_catalog.py").read_text(encoding="utf-8")


def test_all_three_wood_families_have_recipe_and_crafting_ui_entries():
    for family in ("redwood", "autumn", "alpine"):
        assert f'recipe.rfind("{family}_", 0u)' in ENGINE
        assert f'const std::string prefix=family.first' in ENGINE
        for part in ("planks", "stairs", "slab", "fence", "fence_gate", "door",
                     "trapdoor", "button", "pressure_plate", "standing_sign", "wall_sign"):
            assert f'"{part}"' in ENGINE
        assert f'addRecipe(prefix+"_planks"' in ENGINE
        assert f'addRecipe(prefix+"_stairs"' in ENGINE
        assert f'addRecipe(prefix+"_wall_sign"' in ENGINE


def test_new_wood_recipes_consume_the_matching_family_materials():
    assert 'findId(family + "_planks")' in ENGINE
    assert 'findId(family + "_log")' in ENGINE
    assert 'findId(family + "_stripped_log")' in ENGINE
    assert 'addIngredient(planks, 6u)' in ENGINE
    assert 'addIngredient(findId("minefade_stick"),2u)' in ENGINE
    assert 'return HasNearbyCraftingTable();' in ENGINE


def test_appended_catalog_keeps_old_item_range_and_new_wood_ids_stable():
    assert "minefade_netherite_scrap" in GENERATOR
    assert "PHASE2_WOOD_BLOCKS" in GENERATOR
    assert "PHASE2_BIOME_GRASS_BLOCKS" in GENERATOR
    assert "enumerate(phase2_wood_keys, start=439)" in CATALOG_TEST
    assert "enumerate(phase2_grass_keys, start=484)" in CATALOG_TEST
