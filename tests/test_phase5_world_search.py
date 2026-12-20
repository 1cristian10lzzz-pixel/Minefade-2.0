from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
HOME = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeHomeScreen.java").read_text(encoding="utf-8")
WORLDS = (ROOT / "app/src/main/java/com/minefade/nativeengine/WorldManager.java").read_text(encoding="utf-8")


def test_world_search_filters_names_and_seeds_without_mutating_world_records():
    assert 'private void showWorlds(String rawQuery)' in HOME
    assert 'candidate.name + " " + candidate.seed' in HOME
    assert 'searchable.contains(query)' in HOME
    assert 'showWorlds(input.getText().toString())' in HOME
    assert 'showWorlds("")' in HOME
    assert 'worldManager.listWorlds()' in HOME
    assert 'deleteWorld(' not in HOME[HOME.index('private void showWorldSearchDialog'):HOME.index('private void addWorldThumbnail')]
    assert 'public synchronized List<WorldInfo> listWorlds()' in WORLDS

def test_world_search_dialog_can_clear_filter_and_cancel_safely():
    start = HOME.index("private void showWorldSearchDialog")
    end = HOME.index("private void addWorldThumbnail", start)
    dialog = HOME[start:end]
    assert '.setNeutralButton("MOSTRAR TODOS", (dialog, which) -> showWorlds(""))' in dialog
    assert '.setNegativeButton("CANCELAR", null)' in dialog
    assert '.setPositiveButton("BUSCAR", (dialog, which) -> showWorlds(input.getText().toString()))' in dialog

def test_achievement_search_covers_titles_descriptions_and_safe_empty_result():
    assert 'actionButton("⌕ BUSCAR LOGRO", this::showAchievementSearchDialog)' in HOME
    start = HOME.index("private void showAchievementSearchDialog")
    end = HOME.index("private static final class AchievementGlyph", start)
    dialog = HOME[start:end]
    assert 'titles[i].toLowerCase(java.util.Locale.ROOT).contains(query)' in dialog
    assert 'details[i].toLowerCase(java.util.Locale.ROOT).contains(query)' in dialog
    assert '"No se encontraron logros."' in dialog
    assert 'preferences.getInt("achievement_blocks_mined", 0)' in dialog
    assert '.setNegativeButton("CANCELAR", null)' in dialog
