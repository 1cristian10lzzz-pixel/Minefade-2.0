from pathlib import Path
import re

ROOT = Path(__file__).resolve().parents[1]
RMLUI = ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp"


def test_rmlui_initialization_log_has_no_unmatched_format_placeholder():
    source = RMLUI.read_text(encoding="utf-8")
    assert re.search(
        r'__android_log_print\(\s*ANDROID_LOG_INFO,\s*kTag,\s*'
        r'"RmlUi %s initialised with OpenGL ES backend",\s*'
        r'Rml::GetVersion\(\)\.c_str\(\)\s*\);',
        source,
        re.DOTALL,
    )
    assert "RmlUi %s initialised with OpenGL ES backend%s" not in source
