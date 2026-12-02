#!/usr/bin/env python3
"""Generate deterministic 16x16 RGBA pixel textures for the Minefade MFMod pack."""
from pathlib import Path
import hashlib

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "assets" / "textures"
OUT.mkdir(parents=True, exist_ok=True)

PALETTES = {
    "granite": ((105, 79, 72), (157, 120, 103), (76, 59, 56)),
    "diorite": ((175, 174, 164), (218, 214, 201), (128, 130, 126)),
    "andesite": ((111, 116, 116), (151, 154, 149), (75, 81, 84)),
    "deepslate": ((42, 49, 57), (70, 81, 91), (27, 33, 40)),
    "copper_ore": ((91, 91, 88), (193, 111, 64), (58, 64, 65)),
    "tin_ore": ((90, 96, 99), (189, 199, 198), (58, 66, 70)),
    "marble": ((192, 190, 177), (237, 231, 211), (145, 147, 142)),
    "mossy_brick": ((75, 92, 70), (119, 133, 93), (48, 59, 52)),
    "oak_planks": ((112, 76, 43), (168, 121, 69), (76, 49, 31)),
    "stone": ((105, 108, 108), (143, 146, 140), (69, 73, 75)),
    "glass": ((154, 201, 207), (224, 244, 239), (89, 143, 158)),
    "iron": ((107, 113, 118), (185, 190, 191), (67, 74, 79)),
    "lantern": ((115, 74, 29), (255, 205, 92), (69, 43, 25)),
    "glowstone": ((178, 118, 42), (255, 215, 119), (119, 72, 28)),
    "blue_orchid": ((47, 111, 133), (124, 190, 204), (28, 73, 91)),
    "copper_ingot": ((176, 102, 61), (226, 159, 101), (102, 58, 43)),
    "tin_ingot": ((155, 170, 172), (220, 227, 220), (94, 111, 117)),
    "steel_ingot": ((112, 127, 139), (204, 213, 214), (64, 76, 88)),
    "steel_sword": ((101, 118, 136), (216, 224, 221), (61, 72, 86)),
    "steel_pickaxe": ((110, 125, 138), (205, 215, 214), (66, 78, 91)),
    "steel_armor": ((92, 108, 122), (187, 201, 205), (52, 65, 80)),
}

def texture(name, palette):
    seed = hashlib.sha256(name.encode("utf-8")).digest()
    dark, mid, light = palette
    pixels = bytearray()
    for y in range(16):
        for x in range(16):
            # Structured block grain: deterministic, crisp pixel-art, no filtering.
            n = seed[(x * 7 + y * 11) % len(seed)]
            if name.endswith("_ore") and (n % 13 in (0, 1, 2)):
                color = mid
            elif name in {"glass", "lantern", "glowstone", "blue_orchid"} and ((x + y) % 5 == 0):
                color = light
            elif (n + x * 3 + y * 5) % 9 < 2:
                color = dark
            elif (n + x + y) % 7 < 2:
                color = light
            else:
                color = mid
            pixels.extend((*color, 255))
    (OUT / f"{name}.rgba").write_bytes(pixels)

for name, palette in PALETTES.items():
    texture(name, palette)
