#!/usr/bin/env python3
"""Static regressions for actionable Android MFMod import errors."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MANAGER = (ROOT / "app/src/main/java/com/minefade/nativeengine/ModManager.java").read_text(encoding="utf-8")
ACTIVITY = (ROOT / "app/src/main/java/com/minefade/nativeengine/MainActivity.java").read_text(encoding="utf-8")


def test_manager_exposes_last_import_error():
    assert "getLastImportError()" in MANAGER
    assert "lastImportError = \"\"" in MANAGER
    assert "recordDiagnostic(\"Error de importación: \" + lastImportError)" in MANAGER


def test_mfmod3_failures_keep_exception_reason():
    assert 'lastImportError = "MFMod3: "' in MANAGER
    assert "error.getMessage()" in MANAGER
    assert "MFMod3 rechazado:" in MANAGER


def test_android_import_toast_displays_actionable_reason():
    assert "manager.getLastImportError()" in ACTIVITY
    assert '"No se pudo importar: " + reason' in ACTIVITY
