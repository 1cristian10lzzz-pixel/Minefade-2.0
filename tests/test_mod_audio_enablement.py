#!/usr/bin/env python3
"""Prevent regressions in MFMod sound override activation."""
from __future__ import annotations

import pathlib

ROOT = pathlib.Path(__file__).resolve().parents[1]
SOURCE = ROOT / "app/src/main/java/com/minefade/nativeengine/SoundEffects.java"
text = SOURCE.read_text(encoding="utf-8")
start = text.index("private static boolean isPackageEnabled")
end = text.index("private static boolean isSupportedSoundEvent", start)
method = text[start:end]

# The current native/Java mod manager stores enabled state in the package-root
# marker. Legacy gameplay.mfmod parsing remains only as a compatibility path.
assert 'new File(packageRoot, ".enabled")' in method
assert 'if (marker.exists())' in method
assert 'return "true".equals(state);' in method
assert 'File gameplay = new File(new File(packageRoot, "data"), "gameplay.mfmod");' in method
assert 'canonicalMarker.equals(expectedMarker.getCanonicalFile())' in method
assert 'return false;' in method

print("MFMod sound activation marker checks passed.")
