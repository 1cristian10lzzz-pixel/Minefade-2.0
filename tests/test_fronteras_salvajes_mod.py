#!/usr/bin/env python3
"""Regression checks for the reproducible Fronteras Salvajes MFMod3 package."""
from __future__ import annotations
import hashlib, json, struct, sys, zipfile, zlib
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT))
from tools.mfmod3 import validate_package

package = Path(sys.argv[1] if len(sys.argv) > 1 else "dist/Fronteras_Salvajes_1.0.0.mfmod3")
result = validate_package(package, "2.4.6")
assert result["id"] == "fronteras_salvajes"
assert result["version"] == "1.0.0"
assert result["engine_min"] == "2.4.6"
with zipfile.ZipFile(package) as archive:
    names = set(archive.namelist())
    manifest = json.loads(archive.read("manifest.json"))
    files = names - {"manifest.json"}
    assert files == set(manifest["files"])
    for name in files:
        data = archive.read(name)
        record = manifest["files"][name]
        assert record["size"] == len(data)
        assert record["sha256"] == hashlib.sha256(data).hexdigest()
        assert not name.lower().endswith((".py", ".js", ".jar", ".dex", ".so", ".dll"))
    blocks = json.loads(archive.read("data/blocks.json"))
    items = json.loads(archive.read("data/items.json"))
    recipes = json.loads(archive.read("data/recipes.json"))
    biomes = json.loads(archive.read("data/biomes.json"))
    structures = json.loads(archive.read("data/structures.json"))
    entities = json.loads(archive.read("data/entities.json"))
    assert len(blocks) == 14 and len(items) == 14 and len(recipes) == 18
    assert len(biomes) == 2 and len(structures) == 2 and len(entities) == 1
    ids = {entry["id"] for entry in blocks + items}
    for block in blocks:
        for path in block["textures"].values():
            assert path in files and len(archive.read(path)) == 1024
    for item in items:
        assert item["icon"] in files and len(archive.read(item["icon"])) == 1024
    for recipe in recipes:
        refs = [recipe["output"]["id"]] + [x["id"] for x in recipe["ingredients"]]
        for ref in refs:
            assert ref in ids or ref == "minefade:minefade_stick"
    for structure in structures:
        for block in structure["blocks"]:
            x, y, z = block["pos"]
            assert -7 <= x <= 7 and 0 <= y <= 64 and -7 <= z <= 7
            assert block["block"] in ids
    entity = entities[0]
    model = archive.read(entity["model"])
    header = struct.unpack_from("<8sHH12I", model)
    assert header[0] == b"MFMODEL\0" and header[1:3] == (1, 0)
    hb, total, crc, bones, cubes, materials, locators, clips, tracks, keys, states, strings = header[3:]
    assert hb == 84 and total == len(model)
    assert zlib.crc32(model[hb:]) & 0xffffffff == crc
    assert (bones, cubes, materials, locators, clips, tracks, keys, states) == (6, 7, 1, 0, 3, 5, 15, 3)
    assert len(archive.read(entity["texture"])) == 1024
    gameplay = archive.read("data/gameplay.mfmod").decode("utf-8")
    assert "enabled=false" in gameplay
print("Fronteras Salvajes: MFMod3, references, assets, recipes and MAES model OK")
