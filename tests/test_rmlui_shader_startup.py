from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
RML_RENDERER = (ROOT / "app/src/main/cpp/ui/RmlUiOpenGLES.cpp").read_text(encoding="utf-8")
SMOKE = (ROOT / "tests/emulator_world_entry_smoke.py").read_text(encoding="utf-8")


def test_rmlui_glsl_version_is_first_character_of_both_shader_sources():
    vertex_start = RML_RENDERER.index('constexpr char kVertexShader[] = R"(')
    fragment_start = RML_RENDERER.index('constexpr char kFragmentShader[] = R"(')
    vertex = RML_RENDERER[vertex_start:].split(')";', 1)[0]
    fragment = RML_RENDERER[fragment_start:].split(')";', 1)[0]
    assert 'R"(#version 300 es\n' in vertex
    assert 'R"(#version 300 es\n' in fragment
    assert 'R"(\n#version 300 es' not in vertex
    assert 'R"(\n#version 300 es' not in fragment


def test_emulator_world_entry_smoke_uses_fresh_native_ready_events():
    assert "def world_entry_ready_count()" in SMOKE
    assert "ready_count > previous_ready_count" in SMOKE
    assert "World ready:" in SMOKE
    assert "Initial mesh upload complete:" in SMOKE
    assert "first_ready_count = world_entry_ready_count()" in SMOKE
    assert "second_ready_count = world_entry_ready_count()" in SMOKE
