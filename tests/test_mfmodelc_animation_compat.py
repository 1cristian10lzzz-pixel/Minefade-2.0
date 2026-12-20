import importlib.util
import math
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location("mfmodelc", ROOT / "tools/mfmodelc.py")
assert SPEC is not None and SPEC.loader is not None
MF = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(MF)


def test_bedrock_animation_math_is_baked_without_runtime_expression_execution():
    value = MF.evaluate_animation_value("Math.sin(q.anim_time*120)*3", math.pi / 240.0)
    assert abs(value - 3.0) < 1e-6
    vector = MF.sample_channel([0, "Math.cos(query.anim_time*2)", 0], math.pi / 2.0, (0, 0, 0))
    assert abs(vector[1] + 1.0) < 1e-6


def test_animation_expression_evaluator_rejects_arbitrary_code_and_unknown_queries():
    for expression in ("__import__('os').system('id')", "q.player_name", "Math.random()"):
        try:
            MF.evaluate_animation_value(expression, 0.5)
        except ValueError:
            pass
        else:
            raise AssertionError(f"unsafe or unsupported expression was accepted: {expression}")


def test_bedrock_catmullrom_pre_post_and_step_keyframes_are_supported():
    channel = {
        "0.0": [0, 0, 0],
        "1.0": {"pre": [8, 0, 0], "post": [2, 0, 0], "lerp_mode": "catmullrom"},
        "2.0": {"pre": [10, 0, 0], "post": [10, 0, 0], "lerp_mode": "step"},
        "3.0": [20, 0, 0],
    }
    assert MF.sample_channel(channel, 1.0, (0, 0, 0)) == (2.0, 0.0, 0.0)
    assert abs(MF.sample_channel(channel, 1.5, (0, 0, 0))[0] - 5.5) < 1e-6
    assert MF.sample_channel(channel, 2.5, (0, 0, 0)) == (10.0, 0.0, 0.0)


def test_bedrock_two_value_cuboid_uv_maps_all_six_faces():
    cube = {"origin": [0, 0, 0], "size": [8, 16, 6], "uv": [28, 8]}
    rects = MF.bedrock_box_uv_rects(cube)
    assert rects["east"] == [28, 14, 6, 16]
    assert rects["west"] == [42, 14, 6, 16]
    assert rects["up"] == [34, 8, 8, 6]
    assert rects["down"] == [42, 8, 8, 6]
    assert rects["south"] == [34, 14, 8, 16]
    assert rects["north"] == [48, 14, 8, 16]


def test_mfmodel_v2_emits_validated_layers_masks_markers_and_transitions():
    import struct
    import json
    import sys
    import zlib
    sys.path.insert(0, str(ROOT / "tools"))
    import mfmodelc

    assets = ROOT / "app/src/main/assets/entities/sheep"
    geometry = json.loads((assets / "sheep.geo.json").read_text(encoding="utf-8"))
    animations = json.loads((assets / "sheep.animations.json").read_text(encoding="utf-8"))
    controller = json.loads((assets / "sheep.controller.json").read_text(encoding="utf-8"))
    entity = json.loads((assets / "sheep.mfentity.json").read_text(encoding="utf-8"))
    texture = json.loads((assets / "sheep.texture.json").read_text(encoding="utf-8"))
    width, height, rgba, _ = mfmodelc.make_texture(texture)

    bone = geometry["minecraft:geometry"][0]["bones"][0]["name"]
    clip = next(iter(animations["animations"]))
    other_clip = next(name for name in animations["animations"] if name != clip)
    animations["minefade"] = {
        "bone_masks": {"upper_body": [bone]},
        "transitions": [{"from": clip, "to": other_clip, "duration": 0.18}]
    }
    animations["animations"][clip]["minefade"] = {
        "mode": "hold", "layer": "upper_body", "priority": 5,
        "mask": "upper_body", "blend_in": 0.2, "blend_out": 0.25,
        "events": [{"time": 0.0, "name": "animation.start"}]
    }
    encoded = mfmodelc.build_model(
        geometry, animations, controller, entity, rgba, width, height, format_version=2
    )
    header = mfmodelc.HEADER.unpack_from(encoded)
    assert header[1:3] == (2, 0)
    assert encoded.find(b"MF2X") > 0
    assert b"upper_body" in encoded and b"animation.start" in encoded
    extension = encoded.find(b"MF2X")
    assert struct.unpack_from("<4sIIIII", encoded, extension)[5] == 1
    assert len(encoded) == header[4]
    assert (zlib.crc32(encoded[header[3]:]) & 0xFFFFFFFF) == header[5]
