#!/usr/bin/env python3
"""Regression tests for the real clickable target and world-ready signal."""
from pathlib import Path
import sys
import struct
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(Path(__file__).resolve().parent))
import emulator_world_entry_smoke as smoke  # noqa: E402

MAIN = (ROOT / "app/src/main/java/com/minefade/nativeengine/MainActivity.java").read_text(encoding="utf-8")
SMOKE = (ROOT / "tests/emulator_world_entry_smoke.py").read_text(encoding="utf-8")


def test_home_button_text_resolves_to_its_clickable_parent():
    root = ET.fromstring(
        '<hierarchy><node class="android.widget.FrameLayout" clickable="true" '
        'bounds="[10,10][110,50]"><node class="android.widget.TextView" '
        'text="JUGAR" clickable="false" bounds="[200,200][260,230]"/>'
        '</node></hierarchy>'
    )
    assert smoke.clickable_target_center(root, "JUGAR") == (60, 30)


def test_accessibility_hierarchy_exposes_world_ready_and_error_states():
    assert 'setContentDescription("Minefade: partida lista")' in MAIN
    assert 'setContentDescription("Minefade: error al cargar la partida")' in MAIN
    assert 'Log.i("MinefadeWorldEntry", "WORLD_ENTRY_READY")' in MAIN
    assert smoke.GAMEPLAY_READY == "Minefade: partida lista"
    assert "ready_count > previous_ready_count" in SMOKE
    assert "native_world_ready" in SMOKE
    assert "World ready:" in SMOKE
    assert "Initial mesh upload complete:" in SMOKE
    assert "first_ready_count = world_entry_ready_count()" in SMOKE
    assert "second_ready_count = world_entry_ready_count()" in SMOKE
    assert "def verify_pause_button_round_trip()" in SMOKE
    assert "pause_result = verify_pause_button_round_trip()" in SMOKE
    assert "HUD action received: pause" in SMOKE
    assert "HUD touch action dispatched: pause" in SMOKE
    assert "HUD pause state: visible=1 paused=1" in SMOKE
    assert "HUD pause state: visible=0 paused=0" in SMOKE
    assert "GLES startup vendor=" in SMOKE
    assert "Full world shader compiled and linked" in SMOKE
    assert "Fallback GLES world shader" not in SMOKE


def test_pause_button_screen_point_uses_saved_hud_layout_and_window_bounds(monkeypatch):
    # The EGL framebuffer can be wider than Android's app-window bounds;
    # RmlUi positions the pause button from the framebuffer and saved HUD layout.
    png = b"\x89PNG\r\n\x1a\n" + b"\x00" * 8 + struct.pack(">II", 1920, 1080)

    class Screenshot:
        stdout = png

    saved_layout = "0.02,0.60,0.91,0.73,0.34,0.90,0.50,0.251,0.98,0.20,0.02,0.86"

    def fake_adb(*args, **kwargs):
        if "cat" in args:
            return ('<map><string name="hud_control_layout_v1">' +
                    saved_layout + '</string></map>')
        return "Physical density: 160"

    monkeypatch.setattr(smoke.subprocess, "run", lambda *args, **kwargs: Screenshot())
    monkeypatch.setattr(smoke, "adb", fake_adb)
    root = ET.fromstring('<hierarchy><node bounds="[0,0][1794,1080]"/></hierarchy>')
    monkeypatch.setattr(smoke, "hierarchy", lambda: root)

    assert smoke.pause_button_screen_point() == (1090, 286)

def test_pause_resume_button_screen_point_uses_live_native_bounds(monkeypatch):
    monkeypatch.setattr(smoke, "app_window_metrics", lambda: (0, 0, 1794, 1080, 2.0))
    monkeypatch.setattr(smoke, "screenshot_dimensions", lambda: (1920, 1080))
    monkeypatch.setattr(
        smoke,
        "adb",
        lambda *args, **kwargs: (
            "12-19 I MinefadeRmlUi: HUD pause resume bounds: "
            "x=250.9 y=385.2 width=1381.2 height=131.8"
        ),
    )

    assert smoke.pause_resume_button_screen_point() == (942, 451)


def test_world_map_close_button_screen_point_uses_rml_panel_geometry(monkeypatch):
    monkeypatch.setattr(smoke, "app_window_metrics", lambda: (0, 0, 1794, 1080, 2.625))
    monkeypatch.setattr(smoke, "screenshot_dimensions", lambda: (1920, 1080))

    assert smoke.world_map_close_button_screen_point() == (992, 865)
