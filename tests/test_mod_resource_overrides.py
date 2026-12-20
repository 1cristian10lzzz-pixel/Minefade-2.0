from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MODS = (ROOT / "app/src/main/cpp/mods/ModContentRegistry.cpp").read_text(encoding="utf-8")
MODS_H = (ROOT / "app/src/main/cpp/mods/ModContentRegistry.h").read_text(encoding="utf-8")
RUST = (ROOT / "rust-core/src/mod_content.rs").read_text(encoding="utf-8")
MANAGER = (ROOT / "app/src/main/java/com/minefade/nativeengine/ModManager.java").read_text(encoding="utf-8")
SOUND = (ROOT / "app/src/main/java/com/minefade/nativeengine/SoundEffects.java").read_text(encoding="utf-8")
RML = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")


def test_mods_can_replace_vanilla_block_textures_and_item_icons():
    assert 'data/overrides.json' in MODS
    assert 'kind != "block_texture" && kind != "item_icon"' in MODS
    assert "ReplaceAtlasTile(packageRoot, path, definition->tileTop" in MODS
    assert "ResourceOverrides()" in MODS_H
    assert "resource_overrides" in MANAGER
    assert "validate_resource_overrides" in RUST


def test_texture_overrides_restore_vanilla_by_rebuilding_atlas_from_base_pixels():
    assert "expandedAtlas.assign(baseAtlasPixels, baseAtlasPixels + baseAtlasBytes)" in MODS
    assert "resourceOverrides_.clear()" in MODS
    assert "ReplaceAtlasTile" in MODS


def test_mods_can_override_supported_game_sounds():
    assert 'new File(new File(packageRoot, "data"), "sounds.json")' in SOUND
    assert 'case "thunder"' in SOUND
    assert 'playEvent("thunder", 0' in SOUND



def test_startup_audio_loading_is_deferred_and_staggered():
    assert 'uiClick = load(context, "audio/ui_click.wav")' in SOUND
    assert "preloadRemainingAudio();" in SOUND
    assert "backgroundAudioLoader.execute" in SOUND
    assert "Thread.sleep(1200L)" in SOUND
    assert "Thread.sleep(450L)" in SOUND
    assert "public void reloadModSoundOverrides()" in SOUND
    assert "backgroundAudioLoader.execute(() ->" in SOUND

def test_mod_can_replace_full_hud_with_required_controls_and_vanilla_fallback():
    assert 'root / "assets" / "ui" / "hud_override.rml"' in RML
    assert 'GetElementById("quickbar")' in RML
    assert 'GetElementById("inventory-panel")' in RML
    assert 'GetElementById("pause-panel")' in RML
    assert "LoadDocumentFromMemory(hudMarkup" in RML
    assert "hudOverrideActiveRoot_" in RML
