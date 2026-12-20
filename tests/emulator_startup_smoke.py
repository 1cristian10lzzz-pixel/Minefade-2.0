#!/usr/bin/env python3
"""Android emulator startup smoke checks for Minefade.

The emulator runner executes each script line independently, so keep these
checks in a checked-in Python file instead of shell heredocs.
"""
from pathlib import Path
import re
import sys

MODE = sys.argv[1] if len(sys.argv) > 1 else "startup"
ROOT = Path("dist")
ACTIVITIES = ROOT / "emulator-activities.txt"
PID_FILE = ROOT / "emulator-pid.txt"
LOGCAT = ROOT / "emulator-logcat.txt"


def fail(message: str) -> None:
    print(message, file=sys.stderr)
    raise SystemExit(1)


if MODE not in {"startup", "stability"}:
    fail("Usage: emulator_startup_smoke.py [startup|stability]")

if not ACTIVITIES.is_file():
    fail("Android activity diagnostics were not captured.")
activities = ACTIVITIES.read_text(encoding="utf-8", errors="replace")
resumed = (
    "ResumedActivity: ActivityRecord" in activities
    or "topResumedActivity=ActivityRecord" in activities
) and "com.minefade.nativeengine/.MainActivity" in activities
if not resumed:
    fail("Minefade MainActivity is not resumed after startup.")

if not PID_FILE.is_file() or not PID_FILE.read_text(encoding="utf-8").strip():
    fail("Minefade native Android process is not alive.")

if MODE == "stability":
    if not LOGCAT.is_file():
        fail("Android logcat diagnostics were not captured.")
    logcat = LOGCAT.read_text(encoding="utf-8", errors="replace")
    fatal_markers = (
        "ANR in com.minefade.nativeengine",
        "Process: com.minefade.nativeengine",
    )
    fatal = [marker for marker in fatal_markers if marker in logcat]
    app_pid = PID_FILE.read_text(encoding="utf-8", errors="replace").strip().split()[0]
    if re.search(rf"Fatal signal.*?pid[= ]{re.escape(app_pid)}\b", logcat):
        fatal.append("Fatal signal in Minefade process")
    if "FATAL EXCEPTION" in logcat:
        lines = logcat.splitlines()
        for index, line in enumerate(lines):
            if "FATAL EXCEPTION" in line and any(
                "Process: com.minefade.nativeengine" in following
                for following in lines[index:index + 20]
            ):
                fatal.append("FATAL EXCEPTION in Minefade process")
                break
    if fatal:
        fail("Minefade startup/stability failure: " + ", ".join(sorted(set(fatal))))

print(f"Minefade emulator {MODE} check passed.")
