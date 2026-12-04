from pathlib import Path


def test_quickbar_has_no_visible_slot_numbers():
    source = Path("app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
    start = source.index('<div id="quickbar">')
    end = source.index("</div>", start)
    quickbar = source[start:end]
    for slot in range(9):
        assert f'id="slot-{slot}"' in quickbar
        assert f'id="slot-{slot}">{slot + 1}</button>' not in quickbar

    # Quantity is injected dynamically by the inventory renderer; verify its
    # styling hook and the native slot update path rather than static markup.
    assert ".slot .slot-count" in source
    assert 'element->SetInnerRML(label)' in source


def test_hud_keeps_fps_and_minimap_elements():
    source = Path("app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
    assert 'id="stats">FPS -- · Chunks --' in source
    assert 'id="minimap"' in source
    assert 'id="minimap-grid"' in source
