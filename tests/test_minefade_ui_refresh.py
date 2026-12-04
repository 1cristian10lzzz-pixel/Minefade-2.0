"""Regression checks for the Minefade 2.5 visual refresh."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HOME = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeHomeScreen.java").read_text(encoding="utf-8")
RML = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")


def test_mod_manager_uses_responsive_cards_and_real_package_metadata():
    start = HOME.index("private void renderModCards(")
    end = HOME.index("private void showModDiagnostics()", start)
    page = HOME[start:end]
    assert "widthPixels >= dp(760)" in page
    assert "addModCard(gridRow, filtered.get(itemIndex), column, columns)" in page
    assert "mod.description" in page
    assert "modManager.setEnabled(mod, checked)" in page
    assert "modManager.removeMod(mod)" in page
    assert "showModEditor(mod)" in page


def test_mod_manager_actions_keep_existing_enable_edit_and_remove_flows():
    start = HOME.index("private void addModCard(")
    end = HOME.index("private void showModDiagnostics()", start)
    card = HOME[start:end]
    assert "setOnCheckedChangeListener" in card
    assert "modManager.setEnabled(mod, checked)" in card
    assert "showModEditor(mod)" in card
    assert "modManager.removeMod(mod)" in card
    assert "otro mod depende de este paquete" in card


def test_ingame_ui_uses_saturated_blue_cyan_gold_theme_without_changing_actions():
    assert "Minefade 2.5 vivid blue / cyan / gold UI system" in RML
    assert "#153c5deF" in RML
    assert "#75c7e4" in RML
    assert "#ffd477" in RML
    assert 'id="inventory-panel"' in RML
    assert 'id="crafting-panel"' in RML
    assert 'id="jump"' in RML
    assert 'id="attack"' in RML
