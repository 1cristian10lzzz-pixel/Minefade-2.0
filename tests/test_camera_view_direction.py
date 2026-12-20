from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
ENGINE = (ROOT / "app/src/main/cpp/engine/Engine.cpp").read_text(encoding="utf-8")
PLAYER = (ROOT / "app/src/main/cpp/game/Player.cpp").read_text(encoding="utf-8")


def strip_cpp_comments(source: str) -> str:
    return "\\n".join(line.split("//", 1)[0] for line in source.splitlines())


def function_body(source: str, signature: str) -> str:
    source = strip_cpp_comments(source)
    start = source.index(signature)
    opening = source.index("{", start)
    depth = 0
    for index in range(opening, len(source)):
        if source[index] == "{":
            depth += 1
        elif source[index] == "}":
            depth -= 1
            if depth == 0:
                return source[opening + 1:index]
    raise AssertionError(f"Unterminated C++ function: {signature}")


def test_first_person_view_target_does_not_reenter_view_direction():
    target = function_body(ENGINE, "Vec3 Engine::ViewTarget() const")
    assert "player_.Forward()" in target
    assert "ViewDirection()" not in target
    assert "ViewPosition()" not in target


def test_view_direction_uses_position_and_target_without_recursive_call_graph():
    direction = function_body(ENGINE, "Vec3 Engine::ViewDirection() const")
    target = function_body(ENGINE, "Vec3 Engine::ViewTarget() const")
    position = function_body(ENGINE, "Vec3 Engine::ViewPosition() const")
    assert "ViewPosition()" in direction
    assert "ViewTarget()" in direction
    assert "ViewDirection()" not in target
    assert "ViewDirection()" not in position


def test_player_forward_is_the_authoritative_first_person_direction():
    forward = function_body(PLAYER, "Vec3 Player::Forward() const")
    assert "std::cos(yaw)" in forward
    assert "std::sin(pitch)" in forward
    assert "std::sin(yaw)" in forward
