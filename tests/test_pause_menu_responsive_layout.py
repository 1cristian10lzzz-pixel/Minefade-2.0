from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RML = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
SMOKE = (ROOT / "tests/emulator_world_entry_smoke.py").read_text(encoding="utf-8")


def test_pause_dialog_content_uses_block_flow_to_prevent_intrinsic_width_collapse():
    start = RML.index("/* Final pause layout fallback")
    pause = RML[start:RML.index("</style>", start)]
    assert "#pause-panel .pause-shell" in pause
    assert "display: block; width: 92%; max-width: 560dp" in pause
    assert "#pause-panel .pause-heading" in pause
    assert "#pause-panel .pause-columns" in pause
    assert "#pause-panel .pause-main-actions" in pause
    assert "display: block; width: 100%; min-width: 100%; box-sizing: border-box" in pause
    assert "display: block; width: 100%; min-width: 100%; box-sizing: border-box;" in pause
    assert "#pause-panel .pause-main-actions button" in pause
    assert "margin: 0dp 0dp 8dp 0dp" in pause


def test_emulator_resume_tap_uses_live_rml_button_bounds():
    assert "HUD pause resume bounds:" in SMOKE
    assert 're.findall(' in SMOKE
    assert "RmlUi did not report the live resume-button bounds." in SMOKE
    assert "x0 + width > framebuffer_width" in SMOKE
    assert "x = left + round(x0 + width * 0.5)" in SMOKE
    assert "y = top + round(y0 + height * 0.5)" in SMOKE
    assert "heading block=80dp" not in SMOKE
    assert 'wait_for_log_count("HUD action received: resume"' in SMOKE
    assert '"HUD pause state: visible=0 paused=0"' in SMOKE
