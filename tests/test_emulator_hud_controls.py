from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SMOKE = (ROOT / "tests/emulator_world_entry_smoke.py").read_text(encoding="utf-8")
RML = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")


def test_emulator_pause_coordinates_use_the_landscape_safe_width():
    assert "landscape_navigation_inset_dp = 48.0 if screenshot_width > screenshot_height else 0.0" in SMOKE
    assert "effective_width_dp = max(0.0, surface_width_dp - landscape_navigation_inset_dp)" in SMOKE
    assert "topbar_left_dp = layout[6] * max(0.0, effective_width_dp - 340.0)" in SMOKE
    assert "surface_width_dp = screenshot_width / density" in SMOKE
    assert "framebuffer_width, framebuffer_height = screenshot_dimensions()" in SMOKE


def test_emulator_checks_minimap_open_and_close_by_touching_the_map_itself():
    assert "def minimap_button_screen_point():" in SMOKE
    assert 'HUD touch action dispatched: map-toggle' in SMOKE
    assert 'HUD touch action dispatched: map-close' in SMOKE
    assert 'map_result = verify_minimap_open_and_close()' in SMOKE
    assert 'def world_map_close_button_screen_point():' in SMOKE
    assert 'x = left + round(framebuffer_width * 0.50 + 12.0 * density)' in SMOKE
    assert 'y = top + round(framebuffer_height * 0.06 + 305.0 * density)' in SMOKE
    assert 'emulator-minimap-open-screen.png' in SMOKE
    assert 'id="map-open"' not in RML


def test_minimap_uses_a_dark_rmlui_supported_color_and_no_light_override():
    assert 'background: #10171d' in RML
    assert 'minimap->SetProperty("background-color", "#10171d")' in RML
    assert 'background: rgba(16, 23, 29, 0.82)' not in RML

def test_rmlui_touch_hit_test_accepts_actionable_hit_element_itself():
    assert "touchActionByElementId_.find(hitId) != touchActionByElementId_.end()" in RML
    assert "control = hit;" in RML
    assert 'control = hit->Closest("button");' in RML
