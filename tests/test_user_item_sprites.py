from pathlib import Path
import importlib.util

ROOT = Path(__file__).resolve().parents[1]
GENERATOR_PATH = ROOT / "tools/generate_block_catalog.py"
SPEC = importlib.util.spec_from_file_location("minefade_block_catalog_generator", GENERATOR_PATH)
GENERATOR = importlib.util.module_from_spec(SPEC)
UI_RENDERER = (ROOT / "app/src/main/cpp/ui/RmlUiOpenGLES.cpp").read_text(encoding="utf-8")
assert SPEC.loader is not None
SPEC.loader.exec_module(GENERATOR)


def test_uploaded_tool_and_armor_sprites_replace_only_existing_item_icons():
    icons = GENERATOR.USER_ITEM_ICONS
    assert len(icons) == 53
    assert set(icons).issubset(GENERATOR.SYNTHETIC_ITEMS)
    assert all(len(pixels) == 16 * 16 * 4 for pixels in icons.values())
    assert "minefade_diamond_pickaxe" in icons
    assert "minefade_iron_sword" in icons
    assert "minefade_wooden_axe" in icons
    assert "minefade_iron_chestplate" in icons
    assert "minefade_diamond_helmet" in icons
    assert GENERATOR.make_tile("minefade_diamond_pickaxe", 0, 0) == icons["minefade_diamond_pickaxe"]


def test_user_sprite_transparency_and_alpha_are_preserved():
    icons = GENERATOR.USER_ITEM_ICONS
    for key, rgba in icons.items():
        alpha = rgba[3::4]
        assert 0 in alpha, f"{key} lost transparent pixels"
        assert 255 in alpha, f"{key} has no visible pixels"


def test_inventory_item_icons_use_authored_top_tiles_for_non_cube_items():
    assert "definition->shape == BlockShape::Cube" in UI_RENDERER
    assert "? definition->tileSide : definition->tileTop" in UI_RENDERER
    assert "kBlockAtlasTileCount" in UI_RENDERER
    assert "textureCache_[cacheKey]" in UI_RENDERER
