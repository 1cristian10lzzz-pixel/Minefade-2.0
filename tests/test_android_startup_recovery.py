#!/usr/bin/env python3
"""Source-level regression checks for Android startup recovery and phase-2 navigation."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
MAIN = (ROOT / "app/src/main/java/com/minefade/nativeengine/MainActivity.java").read_text(encoding="utf-8")
SURFACE = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeSurfaceView.java").read_text(encoding="utf-8")
BRIDGE = (ROOT / "app/src/main/java/com/minefade/nativeengine/NativeBridge.java").read_text(encoding="utf-8")
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
VOXEL = (ROOT / "app/src/main/cpp/world/VoxelWorld.cpp").read_text(encoding="utf-8")
VOXEL_HEADER = (ROOT / "app/src/main/cpp/world/VoxelWorld.h").read_text(encoding="utf-8")
CMAKE = (ROOT / "app/src/main/cpp/CMakeLists.txt").read_text(encoding="utf-8")
RML = (ROOT / "app/src/main/cpp/ui/RmlUiRuntime.cpp").read_text(encoding="utf-8")
HOME = (ROOT / "app/src/main/java/com/minefade/nativeengine/MinefadeHomeScreen.java").read_text(encoding="utf-8")



def test_home_menu_actions_have_accessible_android_targets():
    assert "outer.setContentDescription(title);" in HOME
    assert "IMPORTANT_FOR_ACCESSIBILITY_YES" in HOME


def test_native_crash_diagnostic_includes_copyable_os_trace():
    assert "getTraceInputStream()" in MAIN
    assert "4 * 1024 * 1024" in MAIN
    assert "parseTombstoneRegister" in MAIN
    assert "HILO QUE RECIBIÓ LA SEÑAL" in MAIN
    assert "void skipField(int tag)" in MAIN
    assert "Unterminated protobuf group" in MAIN
    assert "parseTombstoneMapping" in MAIN
    assert "frames.isEmpty() && registers.isEmpty() && !signalThread" in MAIN
    assert "no incluyó registros ni marcos de pila" in MAIN
    assert "Mapeos relevantes para símbolos:" in MAIN
    assert "Cabecera hexadecimal:" in MAIN
    assert "bytes[0] != 0x08 && bytes[0] != 0x0a" in MAIN
    assert "ByteArrayOutputStream" in MAIN
    assert "TRAza NATIVA / ANR" in MAIN or "TRAZA NATIVA / ANR" in MAIN
    assert "previousExitDiagnostic = diagnostic.toString();" in MAIN


def test_native_worker_memory_and_stack_are_hardened_for_android():
    assert "thread_local std::unique_ptr<std::array<MfTerrainNoiseColumn" in VOXEL
    assert "thread_local std::unique_ptr<std::array<std::uint16_t, kChunkVolume>>" in VOXEL
    assert "std::vector<BlockId> blocks = std::vector<BlockId>(kChunkVolume, BlockId::Air);" in VOXEL_HEADER
    assert "std::vector<std::uint8_t> oldBlocks(kChunkVolume" in VOXEL
    assert "std::array<BlockId, kChunkVolume> blocks" not in VOXEL_HEADER
    assert "std::array<std::uint8_t,kChunkVolume> oldBlocks" not in VOXEL
    assert "-Wframe-larger-than=32768" in CMAKE
    assert "kChunkWorkerCount = 1" in VOXEL_HEADER
    assert "kMeshWorkerCount = 1" in VOXEL_HEADER
    assert "thread_local std::vector<std::uint16_t> rustHaloScratch" in VOXEL
    assert "std::array<std::uint16_t, 18u * kWorldHeight * 18u> rustHalo" not in VOXEL
    assert "-fstack-protector-strong" in CMAKE
    assert "-fno-omit-frame-pointer" in CMAKE
    assert "-Wl,--build-id=sha1" in CMAKE


def test_menu_background_animation_is_opt_in_on_mobile():
    assert 'prefs.getBoolean("menu_background_animations", false)' in HOME
    assert "postInvalidateDelayed(140L)" in HOME

def test_rmlui_failure_does_not_abort_a_valid_world():
    start = ENGINE.index("if (!ui_.Initialise(")
    ready = ENGINE.index("ready_ = true;", start)
    recovery = ENGINE[start:ready]
    assert "El HUD RmlUi no está disponible" in recovery
    assert "return failInitialisation" not in recovery
    assert "ready_ = true;" in ENGINE[ready:ready + 40]


def test_android_emergency_controls_and_selected_world_retry_are_connected():
    assert "private WorldManager.WorldInfo requestedWorld;" in MAIN
    assert "requestedWorld = world;" in MAIN
    assert "startGame(requestedMultiplayer, requestedPlayerSlot, requestedWorld)" in MAIN
    assert "showFallbackTouchControls();" in MAIN
    assert "dispatchFallbackWorldTouch" in MAIN
    assert "overlay.setOnTouchListener" in MAIN
    assert "nativeFallbackAction" in SURFACE
    assert "nativeIsUiReady" in SURFACE
    assert "nativeFallbackAction" in BRIDGE


def test_joystick_hit_box_is_shared_when_rmlui_is_unavailable():
    helper = RML.index("bool RmlUiRuntime::IsInMovementPad")
    touch = ENGINE.index("void Engine::Touch(int action")
    update = ENGINE.index("void Engine::HandleUiAction", touch)
    method = ENGINE[touch:update]
    movement = method.index("if (ui_.MovementVectorAt(x, y, moveX, moveY))")
    # Death-screen touches are handled first so movement cannot resume while
    # dead; in the normal gameplay path movement still precedes the UI fallback.
    ui_touch = method.index("ui_.Touch(action, pointerId, x, y)", movement)
    assert helper >= 0
    assert movement < ui_touch
    assert "state.movementPad = true;" in method
    assert "UpdateTouchMovement();" in method
    # RmlUi owns only the virtual mouse pointer; the engine keeps the shared
    # movement hit-test even when the RmlUi context cannot be initialized.
    rml_touch = RML.index("bool RmlUiRuntime::Touch(int action, int pointerId")
    rml_update = RML.index("void RmlUiRuntime::UpdateAndRender()", rml_touch)
    assert "mousePointerId_ >= 0 && mousePointerId_ != pointerId" in RML[rml_touch:rml_update]


def test_phase_two_navigation_and_layout_regressions():
    assert "LinearLayout moduleRail = column();" in HOME
    assert "moduleScroll.addView(moduleRail" in HOME
    assert "pageHeader.addView(search" in HOME
    assert "pageHeader.addView(importButton" in HOME
    assert "for (int col = 0; col < 2; col++)" in HOME
    assert "SERVIDORES PÚBLICOS" not in HOME


if __name__ == "__main__":
    test_rmlui_failure_does_not_abort_a_valid_world()
    test_native_worker_memory_and_stack_are_hardened_for_android()
    test_android_emergency_controls_and_selected_world_retry_are_connected()
    test_joystick_hit_box_is_shared_when_rmlui_is_unavailable()
    test_phase_two_navigation_and_layout_regressions()
    print("Minefade Android startup recovery and phase-2 UI checks passed.")


def test_emulator_smoke_captures_diagnostics_and_allows_slow_startup():
    workflow = (ROOT / ".github/workflows/android-apk.yml").read_text(encoding="utf-8")
    assert "sleep 60" in workflow
    assert "emulator-boot-timeout: 900" in workflow
    assert "api-level: 31" in workflow
    assert "Enable KVM acceleration for Android emulator" in workflow
    assert "sudo chmod 666 /dev/kvm" in workflow
    assert "disable-linux-hw-accel: false" in workflow
    assert "sys.boot_completed" in workflow
    assert "adb start-server" in workflow
    assert "adb wait-for-device" in workflow
    assert "-gpu swiftshader_indirect" in workflow
    assert "sleep 15" in workflow
    assert "for attempt in $(seq 1 20)" not in workflow
    assert "adb logcat -d -t 12000 > dist/emulator-logcat.txt" in workflow
    assert "adb shell dumpsys activity activities > dist/emulator-activities.txt" in workflow
    assert "adb shell dumpsys meminfo com.minefade.nativeengine > dist/emulator-meminfo.txt" in workflow
    smoke = (ROOT / "tests/emulator_startup_smoke.py").read_text(encoding="utf-8")
    assert '"ResumedActivity: ActivityRecord" in activities' in smoke
    assert '"topResumedActivity=ActivityRecord" in activities' in smoke
    assert "com.minefade.nativeengine/.MainActivity" in smoke
    assert "pidof -s com.minefade.nativeengine" not in smoke
    assert "Upload emulator diagnostics" in workflow
    assert "package_verifier_enable 0" in workflow
    assert "verifier_verify_adb_installs 0" in workflow
    assert "ENGINE_TIMEOUT_MS = 45000L" in MAIN
    assert "Not enough Java heap to prepare the Minefade world" in SURFACE
    assert "Initial mesh upload complete" in ENGINE
    assert "getHistoricalProcessExitReasons" in MAIN
    assert "MinefadeCrashReport" in MAIN
    assert "getTraceInputStream" in MAIN
    assert "Diagnóstico del cierre anterior" in MAIN
    assert "Minefade crash diagnostic" in MAIN
    assert "MODO SEGURO" in MAIN
    assert '.putInt("graphics_quality", 0)' in MAIN
    assert '.putInt("render_distance", 0)' in MAIN
    assert "if: always()" in workflow


def test_emulator_smoke_uses_standalone_scripts_and_enters_a_world():
    workflow = (ROOT / ".github/workflows/android-apk.yml").read_text(encoding="utf-8")
    assert "python3 tests/emulator_startup_smoke.py startup" in workflow
    assert "python3 tests/emulator_world_entry_smoke.py" in workflow
    assert "python3 tests/emulator_startup_smoke.py stability" in workflow
    emulator_step = workflow.split("- name: Install and launch Minefade in Android emulator", 1)[1].split("- name: Upload validated installable APK", 1)[0]
    assert "python3 - <<'PY'" not in emulator_step
    world_smoke = (ROOT / "tests/emulator_world_entry_smoke.py").read_text(encoding="utf-8")
    assert 'tap_text("CREAR Y JUGAR")' in world_smoke
    assert "pidof" in world_smoke
    assert 'DEVICE_TREE = "/sdcard/minefade-window.xml"' in world_smoke
    assert "uiautomator did not create its hierarchy XML" in world_smoke
    assert "/data/local/tmp/minefade-window.xml" not in world_smoke
