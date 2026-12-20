#!/usr/bin/env python3
"""Compile validated Bedrock geometry and clips into Minefade .mfmodel v1 or v2.

The converter intentionally supports a small, explicit subset of Bedrock geometry:
bones, parent hierarchy, pivots, rotations, cuboids, per-face UV rectangles,
locators, animation rotation/translation/scale channels, and controller states.
It emits a little-endian binary with range checks and CRC32; malformed source
resources fail the build instead of producing a partially usable model.
"""
from __future__ import annotations

import argparse
import ast
import json
import math
import struct
import sys
import zlib
from pathlib import Path
from typing import Any

ROOT = Path(__file__).resolve().parents[1]
SHEEP = ROOT / "app/src/main/assets/entities/sheep"
DEFAULT_OUTPUT = SHEEP / "sheep.mfmodel"

HEADER = struct.Struct("<8sHH12I6f")
BONE = struct.Struct("<II6f")
CUBE = struct.Struct("<II12f24f24s")
MATERIAL = struct.Struct("<III4f")
LOCATOR = struct.Struct("<II3f")
CLIP = struct.Struct("<IIfII")
TRACK = struct.Struct("<IIII")
KEY = struct.Struct("<11f")
STATE = struct.Struct("<IIIf")
CLIP_EXTRA = struct.Struct("<BBhIff")
EXTENSION_HEADER = struct.Struct("<4sIIIII")
BONE_MASK = struct.Struct("<III")
MASK_BONE = struct.Struct("<I")
ANIMATION_EVENT = struct.Struct("<IfI")
ANIMATION_TRANSITION = struct.Struct("<IIf")

MAGIC = b"MFMODEL\0"
MAJOR = 1
MINOR = 0
PARENT_NONE = 0xFFFFFFFF
MAX_BONES = 128
MAX_CUBES = 4096
MAX_MATERIALS = 64
MAX_LOCATORS = 128
MAX_CLIPS = 64
MAX_TRACKS = 512
MAX_KEYS = 16384
MAX_STATES = 32
MAX_STRINGS = 65536
MAX_FILE_BYTES = 8 * 1024 * 1024

FACE_ORDER = ("east", "west", "up", "down", "south", "north")
CONDITION = {
    "idle": 0, "moving": 1, "eating": 2, "running": 3, "sprinting": 4,
    "jumping": 5, "falling": 6, "landing": 7, "attacking": 8,
    "blocking": 9, "dodging": 10, "damage": 11, "stunned": 12, "dead": 13,
}


def fail(message: str) -> None:
    raise ValueError(message)


def finite_number(value: Any, label: str) -> float:
    result = float(value)
    if not math.isfinite(result):
        fail(f"{label} must be finite")
    return result


def vec3(value: Any, label: str) -> tuple[float, float, float]:
    if not isinstance(value, list) or len(value) != 3:
        fail(f"{label} must be a 3-element array")
    return tuple(finite_number(v, label) for v in value)  # type: ignore[return-value]


def euler_quaternion(degrees: tuple[float, float, float]) -> tuple[float, float, float, float]:
    """XYZ Euler degrees, applied X then Y then Z; runtime uses the same order."""
    x, y, z = (math.radians(v) * 0.5 for v in degrees)
    sx, cx = math.sin(x), math.cos(x)
    sy, cy = math.sin(y), math.cos(y)
    sz, cz = math.sin(z), math.cos(z)
    # q = qz * qy * qx
    qx = sx * cy * cz - cx * sy * sz
    qy = cx * sy * cz + sx * cy * sz
    qz = cx * cy * sz - sx * sy * cz
    qw = cx * cy * cz + sx * sy * sz
    length = math.sqrt(qx*qx + qy*qy + qz*qz + qw*qw)
    if length <= 1e-9 or not math.isfinite(length):
        fail("invalid rotation quaternion")
    return qx/length, qy/length, qz/length, qw/length


def load_json(path: Path) -> dict[str, Any]:
    try:
        value = json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        fail(f"cannot read {path}: {exc}")
    if not isinstance(value, dict):
        fail(f"{path} root must be an object")
    return value


def write_png(path: Path, width: int, height: int, rgba: bytes) -> None:
    import binascii

    if len(rgba) != width * height * 4:
        fail("RGBA texture byte count does not match dimensions")

    def chunk(kind: bytes, data: bytes) -> bytes:
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", binascii.crc32(body) & 0xFFFFFFFF)

    scanlines = b"".join(b"\x00" + rgba[y*width*4:(y+1)*width*4] for y in range(height))
    png = (
        b"\x89PNG\r\n\x1a\n"
        + chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 6, 0, 0, 0))
        + chunk(b"IDAT", zlib.compress(scanlines, 9))
        + chunk(b"IEND", b"")
    )
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(png)


def make_texture(texture_spec: dict[str, Any]) -> tuple[int, int, bytes, dict[str, tuple[int,int,int,int]]]:
    width = int(texture_spec.get("width", 64))
    height = int(texture_spec.get("height", 32))
    if width <= 0 or height <= 0 or width > 1024 or height > 1024:
        fail("texture dimensions outside supported range")
    pixels = bytearray(width * height * 4)
    regions: dict[str, tuple[int,int,int,int]] = {}
    for region in texture_spec.get("regions", []):
        name = str(region.get("name", ""))
        rect = region.get("rect")
        base = region.get("base")
        if not name or not isinstance(rect, list) or len(rect) != 4:
            fail("texture region requires name and rect [x,y,w,h]")
        x, y, w, h = (int(v) for v in rect)
        if w <= 0 or h <= 0 or x < 0 or y < 0 or x+w > width or y+h > height:
            fail(f"texture region {name} outside {width}x{height}")
        if not isinstance(base, list) or len(base) != 3:
            fail(f"texture region {name} has invalid base colour")
        rgb = [max(0, min(255, int(v))) for v in base]
        variation = max(0, min(32, int(region.get("variation", 0))))
        for py in range(y, y+h):
            for px in range(x, x+w):
                # Deterministic small wool/fur pixels; no random seed or runtime work.
                n = ((px * 17 + py * 31 + (px ^ (py * 3))) % (variation*2+1)) - variation if variation else 0
                offset = (py*width + px)*4
                pixels[offset:offset+4] = bytes([max(0,min(255,c+n)) for c in rgb] + [255])
        regions[name] = (x,y,w,h)
    return width, height, bytes(pixels), regions


def bedrock_box_uv_rects(cube: dict[str, Any]) -> dict[str, list[float]]:
    """Expand Bedrock's two-number cuboid UV origin into its six-face net."""
    raw = cube.get("uv", [0, 0])
    if isinstance(raw, dict):
        result: dict[str, list[float]] = {}
        for face, value in raw.items():
            if isinstance(value, dict):
                uv = value.get("uv", [0, 0])
                size = value.get("uv_size", [1, 1])
                if not isinstance(uv, list) or not isinstance(size, list) or len(uv) != 2 or len(size) != 2:
                    fail(f"invalid {face} UV object")
                result[face] = [uv[0], uv[1], size[0], size[1]]
            elif isinstance(value, list) and len(value) == 4:
                result[face] = value
        return result
    if not isinstance(raw, list) or len(raw) != 2:
        fail("Bedrock cuboid UV must be [u,v] or per-face object")
    u, v = (finite_number(value, "cuboid UV origin") for value in raw)
    size = vec3(cube.get("size"), "cuboid size")
    dx, dy, dz = size
    return {
        "east":  [u, v + dz, dz, dy],
        "west":  [u + dz + dx, v + dz, dz, dy],
        "up":    [u + dz, v, dx, dz],
        "down":  [u + dz + dx, v, dx, dz],
        "south": [u + dz, v + dz, dx, dy],
        "north": [u + dz + dz + dx, v + dz, dx, dy],
    }


def load_texture_image(path: Path) -> tuple[int, int, bytes]:
    """Decode a user-supplied PNG/TGA into the RGBA byte layout used by MFModel."""
    try:
        from PIL import Image
    except ImportError:
        fail("PNG/TGA input requires Pillow (python -m pip install Pillow)")
    try:
        with Image.open(path) as image:
            rgba_image = image.convert("RGBA")
            width, height = rgba_image.size
            if width <= 0 or height <= 0 or width > 1024 or height > 1024:
                fail("texture image dimensions outside supported range")
            rgba = rgba_image.tobytes()
    except OSError as exc:
        fail(f"cannot decode texture image {path}: {exc}")
    if len(rgba) != width * height * 4:
        fail("decoded texture byte count does not match dimensions")
    return width, height, rgba


def face_uvs(cube: dict[str, Any], width: int, height: int) -> tuple[tuple[float,float,float,float], ...]:
    rectangles = bedrock_box_uv_rects(cube)
    values=[]
    for face in FACE_ORDER:
        rect = rectangles.get(face)
        if not isinstance(rect, list) or len(rect) != 4:
            fail(f"cube UV is missing {face} rectangle")
        x,y,w,h=(finite_number(v, f"{face} UV") for v in rect)
        if w <= 0 or h <= 0 or x < 0 or y < 0 or x+w > width or y+h > height:
            fail(f"{face} UV rectangle exceeds texture")
        values.append(((x+0.5)/width,(y+0.5)/height,(x+w-0.5)/width,(y+h-0.5)/height))
    return tuple(values)


def sample_face_colors(cube: dict[str, Any], rgba: bytes, width: int, height: int) -> bytes:
    rects = bedrock_box_uv_rects(cube)
    colors = []
    for face in FACE_ORDER:
        rect = rects.get(face)
        if not isinstance(rect, list) or len(rect) != 4:
            fail(f"cube UV missing face '{face}'")
        x,y,w,h=(int(v) for v in rect)
        if x<0 or y<0 or w<=0 or h<=0 or x+w>width or y+h>height:
            fail(f"cube UV for face '{face}' outside texture")
        sx=min(width-1,x+w//2); sy=min(height-1,y+h//2)
        offset=(sy*width+sx)*4
        colors.extend(rgba[offset:offset+4])
    return bytes(colors)


def add_string(table: bytearray, offsets: dict[str,int], value: str) -> int:
    if value in offsets:
        return offsets[value]
    encoded=value.encode("utf-8")
    if not encoded or b"\0" in encoded:
        fail("model strings must be non-empty UTF-8 without NUL")
    offset=len(table)
    table.extend(encoded+b"\0")
    offsets[value]=offset
    if len(table)>MAX_STRINGS:
        fail("model string table exceeds 64 KiB")
    return offset


def evaluate_animation_value(value: Any, time: float) -> float:
    """Evaluate numeric Bedrock animation components with a tiny safe math grammar."""
    if isinstance(value, (int, float)) and not isinstance(value, bool):
        return finite_number(value, "animation component")
    if not isinstance(value, str):
        fail("animation component must be numeric or a supported expression")
    expression = value.replace("Math.", "math.").replace("query.anim_time", "anim_time").replace("q.anim_time", "anim_time")
    try:
        tree = ast.parse(expression, mode="eval")
    except SyntaxError as exc:
        fail(f"invalid animation expression: {exc}")

    binary = {
        ast.Add: lambda a, b: a + b,
        ast.Sub: lambda a, b: a - b,
        ast.Mult: lambda a, b: a * b,
        ast.Div: lambda a, b: a / b,
        ast.Pow: lambda a, b: a ** b,
        ast.Mod: lambda a, b: a % b,
    }
    unary = {ast.UAdd: lambda a: a, ast.USub: lambda a: -a}
    functions = {
        "sin": math.sin, "cos": math.cos, "tan": math.tan,
        "abs": abs, "sqrt": math.sqrt,
    }

    def visit(node: ast.AST) -> float:
        if isinstance(node, ast.Expression):
            return visit(node.body)
        if isinstance(node, ast.Constant) and isinstance(node.value, (int, float)) and not isinstance(node.value, bool):
            return float(node.value)
        if isinstance(node, ast.Name) and node.id == "anim_time":
            return time
        if isinstance(node, ast.BinOp) and type(node.op) in binary:
            left, right = visit(node.left), visit(node.right)
            try:
                return float(binary[type(node.op)](left, right))
            except (ArithmeticError, OverflowError, ValueError) as exc:
                fail(f"invalid animation math: {exc}")
        if isinstance(node, ast.UnaryOp) and type(node.op) in unary:
            return float(unary[type(node.op)](visit(node.operand)))
        if isinstance(node, ast.Call) and isinstance(node.func, ast.Attribute) and isinstance(node.func.value, ast.Name):
            if node.func.value.id != "math" or node.func.attr not in functions or node.keywords:
                fail("unsupported animation math function")
            return float(functions[node.func.attr](*(visit(arg) for arg in node.args)))
        fail("unsupported animation expression; only anim_time and basic Math functions are allowed")

    result = visit(tree)
    if not math.isfinite(result):
        fail("animation expression produced a non-finite value")
    return result


def has_animation_expression(channel: Any) -> bool:
    return isinstance(channel, list) and any(isinstance(value, str) for value in channel)


def _animation_keyframe(raw: Any) -> tuple[tuple[float,...], tuple[float,...], str]:
    if isinstance(raw, list):
        value = vec3(raw, "animation key")
        return value, value, "linear"
    if isinstance(raw, dict):
        pre_raw = raw.get("pre", raw.get("post"))
        post_raw = raw.get("post", raw.get("pre"))
        if pre_raw is None or post_raw is None:
            fail("animation keyframe object requires pre or post vector")
        mode = str(raw.get("lerp_mode", "linear")).lower()
        if mode not in ("linear", "catmullrom", "step"):
            fail(f"unsupported animation interpolation mode: {mode}")
        return vec3(pre_raw, "animation pre-key"), vec3(post_raw, "animation post-key"), mode
    fail("animation keyframe must be a vector or pre/post object")


def _catmull_rom(p0: float, p1: float, p2: float, p3: float, t: float) -> float:
    t2, t3 = t * t, t * t * t
    return 0.5 * ((2.0 * p1) + (-p0 + p2) * t +
                  (2.0*p0 - 5.0*p1 + 4.0*p2 - p3) * t2 +
                  (-p0 + 3.0*p1 - 3.0*p2 + p3) * t3)


def sample_channel(channel: Any, time: float, default: tuple[float,...]) -> tuple[float,...]:
    if isinstance(channel, list) and len(channel) == 3:
        return tuple(evaluate_animation_value(value, time) for value in channel)
    if not isinstance(channel, dict) or not channel:
        return default
    keys = sorted((float(key), *_animation_keyframe(value)) for key, value in channel.items())
    for key_time, _pre, post, _mode in keys:
        if abs(time - key_time) <= 1e-7:
            return post
    if time <= keys[0][0]:
        return keys[0][2]
    if time >= keys[-1][0]:
        return keys[-1][2]
    for index in range(len(keys) - 1):
        t0, _pre0, post0, mode = keys[index]
        t1, pre1, _post1, _next_mode = keys[index + 1]
        if t0 < time < t1:
            amount = (time - t0) / max(t1 - t0, 1e-6)
            if mode == "step":
                return post0
            if mode == "catmullrom":
                previous = keys[index - 1][2] if index > 0 else post0
                following = keys[index + 2][1] if index + 2 < len(keys) else pre1
                return tuple(_catmull_rom(previous[axis], post0[axis], pre1[axis],
                                          following[axis], amount) for axis in range(3))
            return tuple(a + (b - a) * amount for a, b in zip(post0, pre1))
    return default


def build_model(geometry: dict[str,Any], animations: dict[str,Any], controller: dict[str,Any],
                entity: dict[str,Any], rgba: bytes, tex_w: int, tex_h: int,
                format_version: int = 1) -> bytes:
    if format_version not in (1, 2):
        fail("format_version must be 1 or 2")
    geometries=geometry.get("minecraft:geometry")
    if not isinstance(geometries,list) or len(geometries)!=1:
        fail("geometry source must contain exactly one minecraft:geometry entry")
    geo=geometries[0]
    description=geo.get("description",{})
    texture_w=int(description.get("texture_width",tex_w))
    texture_h=int(description.get("texture_height",tex_h))
    if texture_w!=tex_w or texture_h!=tex_h:
        fail("geometry texture dimensions differ from sheep texture")
    bones_raw=geo.get("bones")
    if not isinstance(bones_raw,list) or not bones_raw:
        fail("geometry has no bones")
    if len(bones_raw)>MAX_BONES:
        fail("too many bones")

    bone_index: dict[str,int]={}
    bones=[]
    strings=bytearray()
    string_offsets: dict[str,int]={}
    for index,bone in enumerate(bones_raw):
        name=str(bone.get("name",""))
        if not name or name in bone_index: fail(f"empty or duplicate bone name: {name}")
        parent=bone.get("parent")
        parent_index=PARENT_NONE if parent is None else bone_index.get(str(parent),-1)
        if parent is not None and parent_index<0:
            fail(f"bone {name} parent must occur earlier in topological order")
        pivot=tuple(v/16.0 for v in vec3(bone.get("pivot",[0,0,0]),f"{name}.pivot"))
        rotation=vec3(bone.get("rotation",[0,0,0]),f"{name}.rotation")
        bone_index[name]=index
        bones.append((add_string(strings,string_offsets,name),parent_index,pivot,rotation))

    materials=[("sheep","entities/sheep/sheep.png",0,(1.0,1.0,1.0,1.0))]
    material_records=[(add_string(strings,string_offsets,m[0]),add_string(strings,string_offsets,m[1]),m[2],m[3]) for m in materials]
    cubes=[]
    locators=[]
    bounds_min=[float("inf")]*3
    bounds_max=[float("-inf")]*3
    for bone in bones_raw:
        bname=str(bone["name"])
        bi=bone_index[bname]
        for cube in bone.get("cubes",[]):
            origin=vec3(cube.get("origin"),f"{bname}.cube.origin")
            size=vec3(cube.get("size"),f"{bname}.cube.size")
            pivot=vec3(cube.get("pivot",bone.get("pivot",[0,0,0])),f"{bname}.cube.pivot")
            rotation=vec3(cube.get("rotation",[0,0,0]),f"{bname}.cube.rotation")
            if any(v<=0 for v in size):
                fail(f"{bname} cube size must be positive")
            if min(size)>128:
                fail(f"{bname} cube size exceeds model bounds")
            uv=face_uvs(cube,tex_w,tex_h)
            colors=sample_face_colors(cube,rgba,tex_w,tex_h)
            origin_s=tuple(v/16.0 for v in origin)
            size_s=tuple(v/16.0 for v in size)
            pivot_s=tuple(v/16.0 for v in pivot)
            rotation_s=rotation
            cubes.append((bi,0,origin_s,size_s,pivot_s,rotation_s,uv,colors))
            for axis in range(3):
                bounds_min[axis]=min(bounds_min[axis],origin_s[axis])
                bounds_max[axis]=max(bounds_max[axis],origin_s[axis]+size_s[axis])
            if len(cubes)>MAX_CUBES: fail("too many model cubes")
        raw_locators=bone.get("locators",{})
        if isinstance(raw_locators,dict):
            for locator_name, position in raw_locators.items():
                locators.append((add_string(strings,string_offsets,str(locator_name)),bi,
                                 tuple(v/16.0 for v in vec3(position,f"{bname}.{locator_name}"))))
                if len(locators)>MAX_LOCATORS: fail("too many model locators")

    animation_list=animations.get("animations",{})
    if not isinstance(animation_list,dict) or not animation_list:
        fail("animations file has no clips")
    if len(animation_list)>MAX_CLIPS: fail("too many animation clips")
    clips=[]; tracks=[]; keys=[]
    clip_extensions=[]
    pending_events=[]
    clip_indices={}
    advanced_metadata=animations.get("minefade",{})
    if not isinstance(advanced_metadata,dict):
        fail("animations.minefade metadata must be an object")
    if format_version == 1 and advanced_metadata:
        fail("advanced animation metadata requires --format-version 2")
    for clip_name,clip in animation_list.items():
        raw_duration = clip.get("animation_length")
        if raw_duration is None:
            key_times = []
            expression_only = False
            for channels in clip.get("bones", {}).values():
                for channel in channels.values():
                    if isinstance(channel, dict):
                        key_times.extend(float(key) for key in channel.keys())
                        if any(isinstance(value, dict) and
                               str(value.get("lerp_mode", "")).lower() == "catmullrom"
                               for value in channel.values()):
                            expression_only = True
                    elif has_animation_expression(channel):
                        expression_only = True
            inferred = max(key_times, default=2.0 if expression_only else 0.0)
            raw_duration = inferred
        duration=finite_number(raw_duration,f"{clip_name}.animation_length")
        if duration<=0 or duration>120: fail(f"{clip_name} duration outside 0..120 seconds")
        raw_loop=clip.get("loop",False)
        legacy_loop=raw_loop in (True,"true","hold_on_last_frame")
        default_mode = "hold" if raw_loop == "hold_on_last_frame" else ("loop" if legacy_loop else "once")
        options=clip.get("minefade",{})
        if not isinstance(options,dict):
            fail(f"{clip_name}.minefade must be an object")
        if format_version == 1 and options:
            fail(f"{clip_name} has v2 metadata; compile with --format-version 2")
        mode_name=str(options.get("mode",default_mode)).lower()
        layer_name=str(options.get("layer","base")).lower()
        playback_modes={"loop":0,"once":1,"hold":2}
        layers={"base":0,"lower_body":1,"upper_body":2,"additive":3}
        if mode_name not in playback_modes:
            fail(f"{clip_name} has unsupported playback mode: {mode_name}")
        if layer_name not in layers:
            fail(f"{clip_name} has unsupported animation layer: {layer_name}")
        if mode_name == "loop":
            legacy_loop=True
        elif mode_name in ("once","hold"):
            legacy_loop=False
        priority_value=options.get("priority",0)
        if isinstance(priority_value,bool) or not isinstance(priority_value,int) or not -32768 <= priority_value <= 32767:
            fail(f"{clip_name}.priority must be an integer in -32768..32767")
        blend_in=finite_number(options.get("blend_in",0.15),f"{clip_name}.blend_in")
        blend_out=finite_number(options.get("blend_out",0.15),f"{clip_name}.blend_out")
        if not 0 <= blend_in <= 2 or not 0 <= blend_out <= 2:
            fail(f"{clip_name} blend times must be in 0..2 seconds")
        mask_name=options.get("mask")
        if mask_name is not None and not isinstance(mask_name,str):
            fail(f"{clip_name}.mask must name a bone mask")
        clip_index=len(clips); clip_indices[str(clip_name)]=clip_index
        track_first=len(tracks)
        bone_channels=clip.get("bones",{})
        for bone_name,channels in bone_channels.items():
            if bone_name not in bone_index: fail(f"{clip_name} targets unknown bone {bone_name}")
            channel_times=set()
            expression_channel = False
            has_channel = False
            for channel_name in ("position","rotation","scale"):
                source=channels.get(channel_name,{})
                if isinstance(source,dict):
                    channel_times.update(float(t) for t in source.keys())
                    has_channel = has_channel or bool(source)
                    expression_channel = expression_channel or any(
                        isinstance(value, dict) and str(value.get("lerp_mode", "")).lower() == "catmullrom"
                        for value in source.values()
                    )
                elif isinstance(source,list) and len(source) == 3:
                    has_channel = True
                    expression_channel = expression_channel or has_animation_expression(source)
            if not has_channel: continue
            if expression_channel:
                # Bedrock query.anim_time expressions are baked at a bounded
                # 30 Hz sample rate into ordinary MFModel keyframes. Runtime
                # never evaluates pack expressions or executes arbitrary code.
                sample_count = min(255, max(1, int(math.ceil(duration * 30.0))))
                channel_times.update(duration * index / sample_count for index in range(sample_count + 1))
            elif not channel_times:
                channel_times.add(0.0)
            times=sorted(channel_times)
            if len(times)>256 or any(t<0 or t>duration+1e-4 for t in times):
                fail(f"{clip_name}.{bone_name} invalid keyframe times")
            key_first=len(keys)
            for t in times:
                position=sample_channel(channels.get("position",{}),t,(0.0,0.0,0.0))
                rotation=sample_channel(channels.get("rotation",{}),t,(0.0,0.0,0.0))
                scale=sample_channel(channels.get("scale",{}),t,(1.0,1.0,1.0))
                q=euler_quaternion(rotation)
                keys.append((t,*[v/16.0 for v in position],*q,*scale))
                if len(keys)>MAX_KEYS: fail("too many animation keyframes")
            tracks.append((clip_index,bone_index[bone_name],key_first,len(times)))
            if len(tracks)>MAX_TRACKS: fail("too many animation tracks")
        clips.append((add_string(strings,string_offsets,str(clip_name)),1 if legacy_loop else 0,
                      duration,track_first,len(tracks)-track_first))
        clip_extensions.append((playback_modes[mode_name],layers[layer_name],priority_value,
                                mask_name,blend_in,blend_out))
        if format_version == 2:
            raw_events=options.get("events",[])
            if not isinstance(raw_events,list):
                fail(f"{clip_name}.events must be an array")
            for event in raw_events:
                if not isinstance(event,dict):
                    fail(f"{clip_name} event must be an object")
                event_time=finite_number(event.get("time"),f"{clip_name} event time")
                event_name=str(event.get("name",""))
                if not event_name or len(event_name.encode("utf-8"))>96 or event_time<0 or event_time>duration:
                    fail(f"{clip_name} event has an invalid name or time")
                pending_events.append((clip_index,event_time,event_name))

    mask_records=[]
    mask_bone_indices=[]
    mask_indices={}
    if format_version == 2:
        raw_masks=advanced_metadata.get("bone_masks",{})
        if not isinstance(raw_masks,dict) or len(raw_masks)>128:
            fail("animations.minefade.bone_masks must be an object with at most 128 masks")
        for mask_name,raw_bones in raw_masks.items():
            mask_name=str(mask_name)
            if not mask_name or not isinstance(raw_bones,list) or not raw_bones:
                fail(f"bone mask {mask_name} must contain at least one bone name")
            indices=[]
            for bone_name in raw_bones:
                if str(bone_name) not in bone_index:
                    fail(f"bone mask {mask_name} references unknown bone {bone_name}")
                index=bone_index[str(bone_name)]
                if index in indices:
                    fail(f"bone mask {mask_name} repeats bone {bone_name}")
                indices.append(index)
            mask_indices[mask_name]=len(mask_records)
            first=len(mask_bone_indices)
            mask_bone_indices.extend(indices)
            mask_records.append((add_string(strings,string_offsets,mask_name),first,len(indices)))
        if len(mask_bone_indices)>16384:
            fail("too many bone mask entries")

    resolved_clip_extensions=[]
    for mode,layer,priority,mask_name,blend_in,blend_out in clip_extensions:
        if mask_name is not None and mask_name not in mask_indices:
            fail(f"clip references unknown bone mask: {mask_name}")
        mask_index=0xFFFFFFFF if mask_name is None else mask_indices[mask_name]
        resolved_clip_extensions.append((mode,layer,priority,mask_index,blend_in,blend_out))

    events=[]
    for clip_index,event_time,event_name in pending_events:
        events.append((clip_index,event_time,add_string(strings,string_offsets,event_name)))
    if len(events)>4096:
        fail("too many animation events")
    transitions=[]
    if format_version == 2:
        raw_transitions=advanced_metadata.get("transitions",[])
        if not isinstance(raw_transitions,list) or len(raw_transitions)>1024:
            fail("animations.minefade.transitions must be an array with at most 1024 items")
        for item in raw_transitions:
            if not isinstance(item,dict):
                fail("animation transition must be an object")
            source=str(item.get("from",""))
            target=str(item.get("to",""))
            if source not in clip_indices or target not in clip_indices or source==target:
                fail("animation transition references a missing or identical clip")
            duration_value=finite_number(item.get("duration",0.15),"transition duration")
            if duration_value<0 or duration_value>2:
                fail("transition duration must be in 0..2 seconds")
            transitions.append((clip_indices[source],clip_indices[target],duration_value))

    controller_states=controller.get("states",{})
    if not isinstance(controller_states,dict) or not controller_states:
        fail("controller contains no states")
    states=[]
    for state_name,state in controller_states.items():
        clip_name=str(state.get("clip",""))
        if clip_name not in clip_indices: fail(f"controller state {state_name} references missing clip {clip_name}")
        condition=str(state.get("condition","idle"))
        if condition not in CONDITION: fail(f"controller state {state_name} has unknown condition {condition}")
        blend=finite_number(state.get("blend_duration",0.15),f"{state_name}.blend_duration")
        if blend<0 or blend>2: fail("controller blend duration outside 0..2 seconds")
        states.append((add_string(strings,string_offsets,str(state_name)),
                       clip_indices[clip_name],CONDITION[condition],blend))
        if len(states)>MAX_STATES: fail("too many controller states")

    if not strings or len(strings)>MAX_STRINGS: fail("empty or oversized string table")
    payload=bytearray(strings)
    for name_off,parent,pivot,rotation in bones:
        payload.extend(BONE.pack(name_off,parent,*pivot,*rotation))
    for bi,mi,origin,size,pivot,rotation,uv,colors in cubes:
        flat_uv=[component for rect in uv for component in rect]
        payload.extend(CUBE.pack(bi,mi,*origin,*size,*pivot,*rotation,*flat_uv,colors))
    for name_off,texture_off,flags,color in material_records:
        payload.extend(MATERIAL.pack(name_off,texture_off,flags,*color))
    for name_off,bi,position in locators:
        payload.extend(LOCATOR.pack(name_off,bi,*position))
    for name_off,flags,duration,track_first,track_count in clips:
        payload.extend(CLIP.pack(name_off,flags,duration,track_first,track_count))
    for clip_index,bi,key_first,key_count in tracks:
        payload.extend(TRACK.pack(clip_index,bi,key_first,key_count))
    for key in keys:
        payload.extend(KEY.pack(*key))
    for name_off,clip_index,condition,blend in states:
        payload.extend(STATE.pack(name_off,clip_index,condition,blend))
    if format_version == 2:
        payload.extend(EXTENSION_HEADER.pack(
            b"MF2X",len(resolved_clip_extensions),len(mask_records),
            len(mask_bone_indices),len(events),len(transitions)
        ))
        for mode,layer,priority,mask_index,blend_in,blend_out in resolved_clip_extensions:
            payload.extend(CLIP_EXTRA.pack(mode,layer,priority,mask_index,blend_in,blend_out))
        for name_off,first_bone,bone_count in mask_records:
            payload.extend(BONE_MASK.pack(name_off,first_bone,bone_count))
        for bone_index_value in mask_bone_indices:
            payload.extend(MASK_BONE.pack(bone_index_value))
        for clip_index,event_time,name_off in events:
            payload.extend(ANIMATION_EVENT.pack(clip_index,event_time,name_off))
        for from_clip,to_clip,transition_time in transitions:
            payload.extend(ANIMATION_TRANSITION.pack(from_clip,to_clip,transition_time))

    header_bytes=HEADER.size
    total_bytes=header_bytes+len(payload)
    if total_bytes>MAX_FILE_BYTES: fail("compiled .mfmodel exceeds 8 MiB")
    crc=zlib.crc32(payload)&0xFFFFFFFF
    if not math.isfinite(bounds_min[0]):
        fail("model contains no geometry")
    bounds=tuple(bounds_min+bounds_max)
    header=HEADER.pack(
        MAGIC,format_version,MINOR,header_bytes,total_bytes,crc,
        len(bones),len(cubes),len(material_records),len(locators),
        len(clips),len(tracks),len(keys),len(states),len(strings),*bounds
    )
    return header+payload


def main() -> int:
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--geometry",type=Path,default=SHEEP/"sheep.geo.json")
    parser.add_argument("--texture",type=Path,default=SHEEP/"sheep.texture.json",
                        help="deterministic palette texture specification")
    parser.add_argument("--texture-image",type=Path,
                        help="optional PNG/TGA texture image to convert directly to RGBA")
    parser.add_argument("--animations",type=Path,default=SHEEP/"sheep.animations.json")
    parser.add_argument("--controller",type=Path,default=SHEEP/"sheep.controller.json")
    parser.add_argument("--entity",type=Path,default=SHEEP/"sheep.mfentity.json")
    parser.add_argument("--output",type=Path,default=DEFAULT_OUTPUT)
    parser.add_argument("--format-version",type=int,choices=(1,2),default=1,
                        help="emit legacy-compatible v1 or layered animation v2")
    parser.add_argument("--check",action="store_true",help="compile to memory and validate without writing")
    args=parser.parse_args()
    try:
        entity=load_json(args.entity)
        if entity.get("identifier")!="minefade:sheep" or entity.get("legacy_kind")!=0:
            fail("sheep definition must preserve minefade:sheep / legacy_kind 0")
        if args.texture_image is not None:
            width,height,rgba=load_texture_image(args.texture_image)
        else:
            tex_spec=load_json(args.texture)
            width,height,rgba,_=make_texture(tex_spec)
        geo=load_json(args.geometry)
        anim=load_json(args.animations)
        ctrl=load_json(args.controller)
        model=build_model(geo,anim,ctrl,entity,rgba,width,height,args.format_version)
        if not args.check:
            args.output.parent.mkdir(parents=True,exist_ok=True)
            args.output.write_bytes(model)
            raw_path=args.output.with_name("sheep.texture.rgba")
            raw_path.write_bytes(rgba)
            write_png(args.output.with_name("sheep.png"),width,height,rgba)
        header=HEADER.unpack_from(model)
        print(
            f"MAES sheep v{args.format_version} compiled: {len(model)} bytes, "
            f"{header[6]} bones, {header[7]} cubes, {header[10]} clips, "
            f"{header[11]} tracks, {header[12]} keyframes, CRC32={header[5]:08x}"
        )
        return 0
    except (ValueError, OSError, struct.error, KeyError, TypeError) as exc:
        print(f"mfmodelc: error: {exc}",file=sys.stderr)
        return 2


if __name__=="__main__":
    raise SystemExit(main())
