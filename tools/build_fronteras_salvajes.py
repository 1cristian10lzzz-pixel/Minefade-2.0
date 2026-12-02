#!/usr/bin/env python3
"""Build the data-only Fronteras Salvajes MFMod3 pack for Minefade 2.4.6."""
from __future__ import annotations
import argparse, hashlib, json, math, random, shutil, struct, zlib, zipfile
from pathlib import Path
import sys
sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

MOD = "fronteras_salvajes"
NAME = "Fronteras Salvajes"

def write_json(root, rel, value):
    path = root / rel
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")

def rgba_texture(name, base, accent, mode="stone", transparent=False):
    rng = random.Random(sum((i + 1) * ord(c) for i, c in enumerate(name)))
    out = bytearray()
    for y in range(16):
        for x in range(16):
            n = rng.randint(-8, 8)
            rgb = [max(0, min(255, c + n)) for c in base]
            mark = (
                (mode == "ore" and (x * 7 + y * 11 + len(name)) % 17 < 3) or
                (mode == "brick" and (y % 4 == 0 or (x + y // 4 * 3) % 8 == 0)) or
                (mode == "metal" and (x in (0, 15) or y in (0, 15) or (x + y) % 11 == 0)) or
                (mode == "crystal" and (x in (7, 8) or y in (4, 11) or (x + y) % 9 == 0)) or
                (mode == "grass" and y < 4) or
                (mode == "lantern" and (x in (2, 13) or y in (2, 13) or 5 <= x <= 10 and 5 <= y <= 10)) or
                (mode == "plant" and (x in (7, 8) or y < 7 and abs(x - 7) <= y // 3 + 1))
            )
            if mark:
                rgb = list(accent)
            alpha = 0 if transparent and (x < 3 or x > 12 or y < 3 or y > 12) else 255
            out.extend((*rgb, alpha))
    return bytes(out)

def icon_texture(shape, color):
    out = bytearray()
    for y in range(16):
        for x in range(16):
            on = False
            if shape == "raw": on = 3 <= x <= 12 and 3 <= y <= 12 and (x * 3 + y * 5) % 7 < 4
            elif shape == "ingot": on = 3 <= x <= 12 and 5 <= y <= 11 and (x + y) % 5 != 0
            elif shape == "shard": on = 3 <= y <= 13 and abs(x - 8) <= max(0, 5 - abs(y - 8))
            elif shape == "sword": on = x == 8 and 2 <= y <= 12 or y == 4 and 5 <= x <= 11 or y in (12, 13) and 6 <= x <= 10
            elif shape == "pick": on = y == 4 and 3 <= x <= 12 or x == 8 and 4 <= y <= 13
            elif shape == "axe": on = x == 8 and 4 <= y <= 13 or 3 <= x <= 8 and 2 <= y <= 7 and x + y < 12
            elif shape == "armor": on = 4 <= x <= 11 and 4 <= y <= 12 or 3 <= x <= 12 and y in (5, 8)
            out.extend((*color, 255) if on else (0, 0, 0, 0))
    return bytes(out)

def write_png(path, rgba):
    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xffffffff)
    rows = b"".join(b"\0" + rgba[y * 64:(y + 1) * 64] for y in range(16))
    data = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", 16, 16, 8, 6, 0, 0, 0))
    data += chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)

def build_moth_model(texture):
    rects = [(0,0,4,4),(4,0,4,4),(8,0,4,4),(12,0,4,4),(0,4,4,4),(4,4,4,4)]
    uv, colors = [], []
    for x,y,w,h in rects:
        uv.extend(((x+.5)/16,(y+.5)/16,(x+w-.5)/16,(y+h-.5)/16))
        off = ((y+h//2)*16 + x+w//2)*4
        colors.append(texture[off:off+4])
    face_colors = b"".join(colors)
    bones = [
        ("root",0xffffffff,(0,0,0)), ("body",0,(0,0,0)),
        ("head",1,(0,2,0)), ("wing_left",1,(-2,1,0)),
        ("wing_right",1,(2,1,0)), ("tail",1,(0,-2,0))
    ]
    cubes = [
        (1,(-3,-3,-2),(6,6,4),(0,0,0)), (2,(-2,1,-2),(4,4,4),(0,2,0)),
        (3,(-8,-1,-1),(6,1,3),(-2,1,0)), (4,(2,-1,-1),(6,1,3),(2,1,0)),
        (5,(-1,-6,0),(2,4,2),(0,-2,0)), (2,(-2,4,0),(1,2,1),(0,2,0)),
        (2,(1,4,0),(1,2,1),(0,2,0))
    ]
    strings, offsets = bytearray(), {}
    def string(value):
        if value not in offsets:
            offsets[value] = len(strings)
            strings.extend(value.encode("utf-8") + b"\0")
        return offsets[value]
    for name, _, _ in bones: string(name)
    string("prism_moth"); string("assets/textures/prism_moth.rgba")
    for name in ("idle","moving","eating"): string(name)
    body = bytearray()
    for name,parent,pivot in bones:
        body.extend(struct.pack("<II6f", string(name), parent, *(v/16 for v in pivot), 0,0,0))
    for bone,origin,size,pivot in cubes:
        body.extend(struct.pack("<II12f24f24s", bone, 0, *(v/16 for v in origin),
            *(v/16 for v in size), *(v/16 for v in pivot), 0,0,0, *uv, face_colors))
    body.extend(struct.pack("<III4f", string("prism_moth"),
        string("assets/textures/prism_moth.rgba"), 0, 1,1,1,1))
    clips = [("idle",1,2.0,0,2),("moving",1,.8,2,2),("eating",0,1.2,4,1)]
    for name,loop,duration,first,count in clips:
        body.extend(struct.pack("<IIfII", string(name), loop, duration, first, count))
    tracks, keys = [], []
    def add_track(clip,bone,angles):
        first = len(keys)
        for time,degrees in angles:
            half = math.radians(degrees)/2
            keys.append((time,0,0,0,0,0,math.sin(half),math.cos(half),1,1,1))
        tracks.append((clip,bone,first,len(angles)))
    add_track(0,3,[(0,-12),(1,28),(2,-12)])
    add_track(0,4,[(0,12),(1,-28),(2,12)])
    add_track(1,3,[(0,-42),(.4,36),(.8,-42)])
    add_track(1,4,[(0,42),(.4,-36),(.8,42)])
    add_track(2,2,[(0,0),(.6,-12),(1.2,0)])
    for track in tracks: body.extend(struct.pack("<IIII", *track))
    for key in keys: body.extend(struct.pack("<11f", *key))
    for name,clip,condition,blend in [("idle",0,0,.16),("moving",1,1,.12),("eating",2,2,.10)]:
        body.extend(struct.pack("<IIIf", string(name), clip, condition, blend))
    bounds = (-.5,-.375,-.125,.5,.375,.25)
    header_bytes = 84
    post = struct.pack("<6f", *bounds) + bytes(strings) + bytes(body)
    total = header_bytes + len(strings) + len(body)
    crc = zlib.crc32(bytes(strings) + bytes(body)) & 0xffffffff
    header = struct.pack("<8sHH12I", b"MFMODEL\0", 1, 0, header_bytes, total, crc,
        len(bones), len(cubes), 1, 0, len(clips), len(tracks), len(keys), 3, len(strings))
    return header + post

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--output-dir", type=Path, default=Path("dist"))
    args = parser.parse_args()
    output_dir = args.output_dir.resolve()
    root = output_dir / "fronteras_salvajes_source"
    if root.exists(): shutil.rmtree(root)
    (root / "data").mkdir(parents=True)
    (root / "assets" / "textures").mkdir(parents=True)
    (root / "assets" / "models").mkdir(parents=True)
    (root / "assets" / "ui").mkdir(parents=True)

    textures = {
        "ashen_basalt": ((65,66,72),(108,99,91),"stone",False),
        "ashen_grass": ((82,91,75),(132,124,90),"grass",False),
        "cobalt_ore": ((57,62,70),(42,173,205),"ore",False),
        "cobalt_block": ((36,105,133),(82,207,222),"metal",False),
        "prism_ore": ((54,55,72),(179,104,221),"ore",False),
        "prism_block": ((72,128,151),(147,232,224),"crystal",False),
        "ancient_brick": ((105,91,79),(160,132,100),"brick",False),
        "rune_pillar": ((79,85,92),(59,197,207),"metal",False),
        "frost_stone": ((130,150,164),(197,222,233),"stone",False),
        "frost_grass": ((139,166,158),(219,235,228),"grass",False),
        "frost_ore": ((99,119,136),(170,227,245),"ore",False),
        "frost_block": ((104,153,178),(203,241,249),"metal",False),
        "glow_lantern": ((62,92,99),(255,205,106),"lantern",False),
        "glow_mushroom": ((70,104,96),(113,239,191),"plant",True),
        "prism_moth": ((29,72,89),(110,238,224),"crystal",False)
    }
    for name,(base,accent,mode,transparent) in textures.items():
        (root/"assets"/"textures"/(name+".rgba")).write_bytes(
            rgba_texture(name,base,accent,mode,transparent))
    icons = {
        "cobalt_raw": ("raw",(43,144,171)), "cobalt_ingot": ("ingot",(63,193,214)),
        "prism_shard": ("shard",(185,112,233)), "ancient_fragment": ("raw",(198,163,111)),
        "frost_raw": ("shard",(177,223,240)), "frost_ingot": ("ingot",(139,202,228)),
        "cobalt_sword": ("sword",(80,210,222)), "cobalt_pickaxe": ("pick",(80,210,222)),
        "cobalt_axe": ("axe",(80,210,222)), "cobalt_armor": ("armor",(80,210,222)),
        "relic_core": ("shard",(250,204,113))
    }
    for name,(shape,color) in icons.items():
        (root/"assets"/"textures"/(name+".rgba")).write_bytes(icon_texture(shape,color))
    moth_texture = (root/"assets"/"textures"/"prism_moth.rgba").read_bytes()
    (root/"assets"/"models"/"prism_moth.mfmodel").write_bytes(build_moth_model(moth_texture))
    write_png(root/"assets"/"ui"/"icono.png", icons and icon_texture("shard",(185,112,233)))

    blocks = []
    def block(key,name,tex,hardness,tool="pickaxe",sound="stone",drop=None,**extra):
        value = {"id":f"{MOD}:{key}","name":name,"shape":"cube","hardness":hardness,
            "tool":tool,"stack_limit":64,"sound":sound,
            "textures":{face:f"assets/textures/{tex}.rgba" for face in ("top","side","bottom")}}
        if drop is not None: value["drop"] = drop
        value.update(extra); blocks.append(value)
    block("ashen_basalt","Basalto ceniciento","ashen_basalt",3.2,drop=f"{MOD}:ashen_basalt")
    block("ashen_grass","Césped ceniciento","ashen_grass",.6,"shovel","grass",drop=f"{MOD}:ashen_grass")
    block("cobalt_ore","Mena de cobalto","cobalt_ore",4.0,drop=f"{MOD}:cobalt_raw")
    block("cobalt_block","Bloque de cobalto","cobalt_block",5.0,drop=f"{MOD}:cobalt_block")
    block("prism_ore","Mena prismática","prism_ore",4.4,drop=f"{MOD}:prism_shard")
    block("prism_block","Cristal prismático","prism_block",2.0,sound="glass",
        drop={"id":f"{MOD}:prism_shard","min":2,"max":4,"chance":1.0},transparent=True)
    block("ancient_brick","Ladrillo antiguo","ancient_brick",3.0,drop=f"{MOD}:ancient_brick")
    block("rune_pillar","Pilar rúnico","rune_pillar",4.0,drop=f"{MOD}:ancient_fragment")
    block("frost_stone","Piedra glacial","frost_stone",2.6,drop=f"{MOD}:frost_stone")
    block("frost_grass","Césped glacial","frost_grass",.6,"shovel","grass",drop=f"{MOD}:frost_grass")
    block("frost_ore","Mena de escarcha","frost_ore",3.8,drop=f"{MOD}:frost_raw")
    block("frost_block","Bloque de escarcha","frost_block",4.8,drop=f"{MOD}:frost_block")
    block("glow_lantern","Farol prismático","glow_lantern",.4,"none","glass",
        drop=f"{MOD}:glow_lantern",light_level=14,emissive=True,transparent=True,collidable=False)
    blocks.append({"id":f"{MOD}:glow_mushroom","name":"Hongo luminiscente","shape":"cross_plant",
        "hardness":0,"tool":"none","stack_limit":64,"sound":"grass",
        "textures":{f:"assets/textures/glow_mushroom.rgba" for f in ("top","side","bottom")},
        "drop":f"{MOD}:glow_mushroom","transparent":True,"collidable":False})
    write_json(root,"data/blocks.json",blocks)

    items = []
    def item(key,name,icon,kind="item",**extra):
        value={"id":f"{MOD}:{key}","name":name,"type":kind,
            "icon":f"assets/textures/{icon}.rgba","stack_limit":64}
        value.update(extra); items.append(value)
    item("cobalt_raw","Cobalto en bruto","cobalt_raw")
    item("cobalt_ingot","Lingote de cobalto","cobalt_ingot")
    item("prism_shard","Fragmento prismático","prism_shard")
    item("ancient_fragment","Fragmento antiguo","ancient_fragment")
    item("frost_raw","Escarcha en bruto","frost_raw")
    item("frost_ingot","Lingote glacial","frost_ingot")
    item("cobalt_sword","Espada de cobalto","cobalt_sword","weapon",damage=8,durability=920,tool="none",stack_limit=1)
    item("cobalt_pickaxe","Pico de cobalto","cobalt_pickaxe","tool",damage=4.5,durability=1150,tool="pickaxe",stack_limit=1)
    item("cobalt_axe","Hacha de cobalto","cobalt_axe","tool",damage=7,durability=1050,tool="axe",stack_limit=1)
    for slot,name,protection,durability in [
        ("helmet","Casco de cobalto",3,480),("chestplate","Pechera de cobalto",7,720),
        ("leggings","Grebas de cobalto",5,660),("boots","Botas de cobalto",2,420)]:
        item("cobalt_"+slot,name,"cobalt_armor","armor",armor_slot=slot,
             protection=protection,durability=durability,stack_limit=1)
    item("relic_core","Núcleo de reliquia","relic_core")
    write_json(root,"data/items.json",items)

    recipes=[]
    def recipe(key,name,out,count,ingredients,station="crafting_table"):
        recipes.append({"id":f"{MOD}:recipe_{key}","name":name,
            "output":{"id":f"{MOD}:{out}","count":count},
            "ingredients":[{"id":i,"count":n} for i,n in ingredients],"station":station})
    recipe("smelt_cobalt","Fundir cobalto","cobalt_ingot",1,[(f"{MOD}:cobalt_raw",1)],"furnace")
    recipe("smelt_frost","Fundir escarcha","frost_ingot",1,[(f"{MOD}:frost_raw",1)],"furnace")
    recipe("cobalt_block","Bloque de cobalto","cobalt_block",1,[(f"{MOD}:cobalt_ingot",9)])
    recipe("cobalt_ingots","Lingotes de cobalto","cobalt_ingot",9,[(f"{MOD}:cobalt_block",1)])
    recipe("prism_block","Bloque prismático","prism_block",1,[(f"{MOD}:prism_shard",4)])
    recipe("ancient_bricks","Ladrillos antiguos","ancient_brick",4,[(f"{MOD}:ancient_fragment",4),(f"{MOD}:ashen_basalt",4)])
    recipe("rune_pillar","Pilar rúnico","rune_pillar",2,[(f"{MOD}:ancient_brick",4),(f"{MOD}:prism_shard",1)])
    recipe("relic_core","Núcleo de reliquia","relic_core",1,[(f"{MOD}:prism_shard",2),(f"{MOD}:ancient_fragment",1)])
    recipe("glow_lantern","Farol prismático","glow_lantern",1,[(f"{MOD}:relic_core",1),(f"{MOD}:ancient_fragment",2)])
    recipe("cobalt_sword","Espada de cobalto","cobalt_sword",1,[(f"{MOD}:cobalt_ingot",2),("minefade:minefade_stick",1)])
    recipe("cobalt_pickaxe","Pico de cobalto","cobalt_pickaxe",1,[(f"{MOD}:cobalt_ingot",3),("minefade:minefade_stick",2)])
    recipe("cobalt_axe","Hacha de cobalto","cobalt_axe",1,[(f"{MOD}:cobalt_ingot",3),("minefade:minefade_stick",2)])
    for slot,name,count in [("helmet","Casco de cobalto",5),("chestplate","Pechera de cobalto",8),
                            ("leggings","Grebas de cobalto",7),("boots","Botas de cobalto",4)]:
        recipe("cobalt_"+slot,name,"cobalt_"+slot,1,[(f"{MOD}:cobalt_ingot",count)])
    recipe("frost_block","Bloque glacial","frost_block",1,[(f"{MOD}:frost_ingot",9)])
    recipe("frost_ingots","Lingotes glaciales","frost_ingot",9,[(f"{MOD}:frost_block",1)])
    write_json(root,"data/recipes.json",recipes)

    write_json(root,"data/biomes.json",[
        {"id":f"{MOD}:ashen_highlands","name":"Altiplanos cenicientos",
         "temperature":[-.85,-.28],"humidity":[-.82,-.12],
         "surface":f"{MOD}:ashen_grass","filler":f"{MOD}:ashen_basalt"},
        {"id":f"{MOD}:frost_moor","name":"Páramos glaciares",
         "temperature":[-1,-.55],"humidity":[.16,.86],
         "surface":f"{MOD}:frost_grass","filler":f"{MOD}:frost_stone"}
    ])
    ruin=[]
    def put(x,y,z,block_id): ruin.append({"pos":[x,y,z],"block":f"{MOD}:{block_id}"})
    for x in range(-3,4):
        for z in range(-3,4):
            if abs(x)==3 or abs(z)==3 or x%2==0 and z%2==0: put(x,0,z,"ancient_brick")
    for x,z in [(-3,-3),(-3,3),(3,-3),(3,3)]:
        for y in range(1,5): put(x,y,z,"rune_pillar" if y in (2,4) else "ancient_brick")
    for x in range(-2,3):
        for z in range(-2,3):
            if abs(x)==2 or abs(z)==2: put(x,4,z,"ancient_brick")
    put(0,1,0,"glow_lantern"); put(0,2,0,"prism_block"); put(0,3,0,"rune_pillar")
    obelisk=[{"pos":[0,y,0],"block":f"{MOD}:{'rune_pillar' if y in (0,2,4) else 'ancient_brick'}"} for y in range(5)]
    obelisk += [{"pos":[1,1,0],"block":f"{MOD}:glow_lantern"},
                {"pos":[-1,1,0],"block":f"{MOD}:glow_lantern"},
                {"pos":[0,0,1],"block":f"{MOD}:frost_block"},
                {"pos":[0,0,-1],"block":f"{MOD}:frost_block"}]
    write_json(root,"data/structures.json",[
        {"id":f"{MOD}:ruined_waystone","chance":.018,"replace_existing":True,"blocks":ruin},
        {"id":f"{MOD}:frost_obelisk","chance":.012,"replace_existing":True,"blocks":obelisk}
    ])
    write_json(root,"data/entities.json",[
        {"id":f"{MOD}:prism_moth","name":"Polilla prismática",
         "model":"assets/models/prism_moth.mfmodel","texture":"assets/textures/prism_moth.rgba",
         "width":.95,"height":.75,"eye_height":.42,"health":8,"damage":0,
         "hostile":False,"spawn_count":2}
    ])
    write_json(root,"data/ui.json",{"screens":[{"document":"assets/ui/fronteras.rml",
        "style":"assets/ui/fronteras.rcss","actions":["close_screen"]}]})
    (root/"assets"/"ui"/"fronteras.rml").write_text(
        '<rml><head><title>Fronteras Salvajes</title><link type="text/rcss" href="fronteras.rcss"/></head>'
        '<body><div class="panel"><h1>FRONTERAS SALVAJES</h1><img src="icono.png"/>'
        '<p class="subtitle">Expansión de exploración y supervivencia · 1.0.0</p>'
        '<h2>Dos regiones nuevas</h2><p><strong>Altiplanos cenicientos:</strong> basalto, cobalto y ruinas.</p>'
        '<p><strong>Páramos glaciares:</strong> piedra helada, mena glacial y cristales.</p>'
        '<h2>Progresión</h2><p>Funde cobalto y escarcha, fabrica equipo de cobalto y busca pilares rúnicos.</p>'
        '<p>Las polillas prismáticas son pasivas. Los faroles prismáticos iluminan las ruinas.</p>'
        '<button id="minefade-close">Cerrar</button></div></body></rml>', encoding="utf-8")
    (root/"assets"/"ui"/"fronteras.rcss").write_text(
        "body { background: transparent; color: #eaf5f6; font-family: sans-serif; } "
        ".panel { width: 88%; max-width: 620px; margin: 5% auto; padding: 22px; background: #17252e; border: 2px solid #56b9c5; border-radius: 10px; } "
        "h1 { color: #8ce5df; font-size: 24px; text-align: center; } "
        "h2 { color: #f0c77b; font-size: 17px; margin-top: 16px; } "
        "p { font-size: 14px; margin: 7px 0; } .subtitle { color: #9dbac0; text-align: center; } "
        "button { width: 100%; margin-top: 18px; padding: 10px; background: #267c86; color: #fff; border: 1px solid #9be6df; }",
        encoding="utf-8")
    write_png(root/"assets"/"ui"/"icono.png", icon_texture("shard",(185,112,233)))
    (root/"data"/"gameplay.mfmod").write_text(
        "# Instalado desactivado; activa el paquete desde Mods.\n"
        "id=fronteras_salvajes\nname=Fronteras Salvajes\nversion=1.0\nenabled=false\n"
        "description=Biomas, minerales, equipo, ruinas y fauna prismática.\n", encoding="utf-8")

    files={p.relative_to(root).as_posix():p.read_bytes() for p in root.rglob("*") if p.is_file()}
    capabilities=["animations","biomes","blocks","entities","items","models","recipes","structures","textures","ui"]
    manifest={"format":3,"id":MOD,"name":NAME,"version":"1.0.0","engine_min":"2.4.6",
        "engine_max":"2.4.99","entry":"data/gameplay.mfmod",
        "description":"Expansión móvil de supervivencia con dos biomas, minerales, equipo de cobalto, fauna prismática y ruinas.",
        "capabilities":capabilities,"dependencies":{},
        "files":{k:{"size":len(v),"sha256":hashlib.sha256(v).hexdigest()} for k,v in sorted(files.items())}}
    output_dir.mkdir(parents=True,exist_ok=True)
    package=output_dir/"Fronteras_Salvajes_1.0.0.mfmod3"
    with zipfile.ZipFile(package,"w",zipfile.ZIP_DEFLATED,compresslevel=6) as archive:
        archive.writestr("manifest.json",json.dumps(manifest,ensure_ascii=False,sort_keys=True,separators=(",",":")))
        for name,data in sorted(files.items()): archive.writestr(name,data)
    from tools.mfmod3 import validate_package
    result=validate_package(package,"2.4.6")
    print(json.dumps({"package":str(package),"size":package.stat().st_size,**result},ensure_ascii=False))
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
