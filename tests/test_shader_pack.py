#!/usr/bin/env python3
from pathlib import Path
import tempfile
import unittest
import sys

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools.validate_mfshader import parse_shader


class ShaderPackTests(unittest.TestCase):
    def test_valid_shader_profile(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "vibrant.mfshader"
            path.write_text(
                "format=1\nid=minefade_vibrant\nname=Minefade Vibrante\nversion=1.0\n"
                "water.waves=true\nlava.animation=true\nleaves.wind=true\nleaves.strength=0.05\n",
                encoding="utf-8")
            self.assertEqual(parse_shader(path)["id"], "minefade_vibrant")

    def test_shader_code_and_unknown_keys_are_rejected(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "unsafe.mfshader"
            path.write_text(
                "format=1\nid=unsafe\nname=Unsafe\nversion=1\nfragment=while(true){}\n",
                encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "no soportada"):
                parse_shader(path)

    def test_leaf_strength_is_bounded(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "bad.mfshader"
            path.write_text(
                "format=1\nid=bad_profile\nname=Bad\nversion=1\nleaves.strength=0.5\n",
                encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "fuera de rango"):
                parse_shader(path)

    def test_colour_pipeline_profile_settings_are_validated(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "linear.mfshader"
            path.write_text(
                "format=1\nid=linear_profile\nname=Linear\nversion=1\n"
                "lighting.exposure=1.25\nlighting.tone_mapping=reinhard\n",
                encoding="utf-8")
            values = parse_shader(path)
            self.assertEqual(values["lighting.tone_mapping"], "reinhard")
            self.assertEqual(float(values["lighting.exposure"]), 1.25)

    def test_colour_pipeline_rejects_unsafe_values(self):
        with tempfile.TemporaryDirectory() as directory:
            path = Path(directory) / "bad_exposure.mfshader"
            path.write_text(
                "format=1\nid=bad_exposure\nname=Bad\nversion=1\n"
                "lighting.exposure=3.0\n",
                encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "lighting.exposure fuera de rango"):
                parse_shader(path)
            path.write_text(
                "format=1\nid=bad_tone\nname=Bad\nversion=1\n"
                "lighting.tone_mapping=shader\n",
                encoding="utf-8")
            with self.assertRaisesRegex(ValueError, "lighting.tone_mapping"):
                parse_shader(path)

    def test_engine_primary_and_fallback_use_the_same_linear_output_pipeline(self):
        engine = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
        header = (ROOT / "app/src/main/cpp/engine/Engine.h").read_text(encoding="utf-8")
        jni = (ROOT / "app/src/main/cpp/NativeEngine.cpp").read_text(encoding="utf-8")
        bridge = (ROOT / "app/src/main/java/com/minefade/nativeengine/NativeBridge.java").read_text(encoding="utf-8")
        surface = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeSurfaceView.java").read_text(encoding="utf-8")
        self.assertGreaterEqual(engine.count("vec3 LinearToSrgb("), 1)
        self.assertGreaterEqual(engine.count("vec3 ToneMap("), 2)
        self.assertGreaterEqual(engine.count("SrgbToLinear(texel.rgb)"), 2)
        self.assertIn("uniform highp float uExposure", engine)
        self.assertIn("uniform int uToneMapping", engine)
        self.assertIn("exposureLocation_ >= 0 && toneMappingLocation_ >= 0", engine)
        self.assertIn("lightingExposure_", header)
        self.assertIn("lightingToneMapping_", header)
        self.assertIn("nativeSetLightingOptions", jni)
        self.assertIn("nativeSetLightingOptions", bridge)
        self.assertIn("NativeBridge.nativeSetLightingOptions", surface)
        self.assertIn("std::clamp(lightingExposure_, 0.65f, 1.50f)", engine)

    def test_old_v1_profiles_keep_safe_default_lighting_values(self):
        manager = (ROOT / "app/src/main/java/com/minefade/nativeengine/ShaderPackManager.java").read_text(encoding="utf-8")
        self.assertIn('getOrDefault("lighting.exposure", "1.0")', manager)
        self.assertIn('getOrDefault("lighting.tone_mapping", "aces")', manager)
        self.assertIn('putInt("lighting_exposure", 100)', manager)
        self.assertIn('putInt("lighting_tone_mapping", 2)', manager)


if __name__ == "__main__":
    unittest.main()
