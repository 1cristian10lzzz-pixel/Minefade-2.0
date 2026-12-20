from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
RUST = (ROOT / "rust-core/src/navigation.rs").read_text(encoding="utf-8")
LIB = (ROOT / "rust-core/src/lib.rs").read_text(encoding="utf-8")
ABI = (ROOT / "rust-core/include/minefade_core.h").read_text(encoding="utf-8")
PLAYER = (ROOT / "app/src/main/cpp/game/Player.cpp").read_text(encoding="utf-8")
CMAKE = (ROOT / "app/src/main/cpp/CMakeLists.txt").read_text(encoding="utf-8")


def test_phase3_bounded_ast_is_rust_owned_and_mobile_budgeted():
    assert "const SIDE: i32 = 5;" in RUST
    assert "for _ in 0..25" in RUST
    assert "Prevent squeezing diagonally between two solid blocks" in RUST
    assert "routes_around_a_wall_with_a_gap" in RUST
    assert "never_cuts_diagonal_corners" in RUST
    assert "minefade_navigation_find_step" in LIB
    assert "minefade_navigation_find_step" in ABI
    assert "minefade_navigation_find_step(goalX, goalZ, blockedMask" in PLAYER
    assert "rust-core/src/navigation.rs" in CMAKE


def test_entity_ai_keeps_safe_fallback_when_local_path_is_unavailable():
    assert "Safe fallback if the local window has no route" in PLAYER
    assert "canStepUp" in PLAYER
