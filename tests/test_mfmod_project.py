#!/usr/bin/env python3
"""Tests for the beginner-friendly MFMod project assistant."""
from __future__ import annotations

import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))

from tools.mfmod_project import build_project, init_project
from tools.mfmod3 import validate_package


class ModProjectAssistantTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.root = Path(self.temp.name)

    def tearDown(self):
        self.temp.cleanup()

    def test_init_build_validate_roundtrip(self):
        project = init_project(self.root / "my_mod", "my_mod", "Mi primer mod",
                               "Bloque de prueba")
        self.assertTrue((project / "README.md").is_file())
        self.assertEqual((project / "assets/textures/basalto.rgba").stat().st_size, 1024)
        self.assertIn("enabled=false", (project / "data/gameplay.mfmod").read_text())
        output = self.root / "my_mod.mfmod3"
        built = build_project(project, output, "2.4.0", "2.4.99", "1.0.0", "Bloque de prueba")
        self.assertEqual(built["id"], "my_mod")
        self.assertIn("blocks", built["capabilities"])
        checked = validate_package(output)
        self.assertEqual(checked["id"], "my_mod")

    def test_init_refuses_nonempty_directory_without_overwriting(self):
        project = self.root / "existing"
        project.mkdir()
        marker = project / "keep.txt"
        marker.write_text("keep", encoding="utf-8")
        with self.assertRaisesRegex(ValueError, "carpeta no está vacía"):
            init_project(project, "my_mod", "Mi mod")
        self.assertEqual(marker.read_text(encoding="utf-8"), "keep")

    def test_init_rejects_invalid_namespace(self):
        with self.assertRaisesRegex(ValueError, "ID inválido"):
            init_project(self.root / "bad", "Bad Namespace", "Mi mod")

    def test_init_rejects_multiline_or_injected_name(self):
        with self.assertRaisesRegex(ValueError, "nombre inválido"):
            init_project(self.root / "bad_name", "safe_mod", "Nombre\\n enabled=true")
        with self.assertRaisesRegex(ValueError, "nombre inválido"):
            init_project(self.root / "bad_equals", "safe_mod", "Nombre=enabled=true")

    def test_build_rejects_missing_gameplay_entry(self):
        project = self.root / "empty"
        project.mkdir()
        with self.assertRaisesRegex(ValueError, "falta data/gameplay.mfmod"):
            build_project(project, self.root / "bad.mfmod3",
                          "2.4.0", "2.4.99", "1.0.0", "")

    def test_build_rejects_symlinked_asset_tree(self):
        project = self.root / "project"
        project.mkdir()
        outside = self.root / "outside"
        outside.mkdir()
        (outside / "payload.rgba").write_bytes(b"x" * 1024)
        (project / "data").mkdir()
        (project / "data" / "gameplay.mfmod").write_text(
            "id=my_mod\nname=My Mod\nversion=1.0\nenabled=false\n", encoding="utf-8")
        (project / "assets").symlink_to(outside, target_is_directory=True)
        with self.assertRaisesRegex(ValueError, "enlaces simbólicos"):
            build_project(project, self.root / "bad.mfmod3",
                          "2.4.0", "2.4.99", "1.0.0", "")


if __name__ == "__main__":
    unittest.main()
