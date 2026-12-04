#!/usr/bin/env python3
"""Asistente de proyectos MFMod3: crea, empaqueta y valida mods sin editar ZIPs a mano."""
from __future__ import annotations

import argparse
import json
import re
import shutil
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
if str(ROOT) not in sys.path:
    sys.path.insert(0, str(ROOT))

from tools.mfmod3 import ENGINE_VERSION, create_package, validate_package

ID_RE = re.compile(r"[a-z0-9][a-z0-9_.-]{1,63}")


def _write_json(path: Path, value: object) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_text(json.dumps(value, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")


def _sample_rgba() -> bytes:
    """Generate a deterministic 16x16 basalt-like tile without external tools."""
    pixels = bytearray()
    for y in range(16):
        for x in range(16):
            shade = 75 + ((x * 17 + y * 29 + (x * y) % 31) % 42)
            pixels.extend((shade, shade + 2, min(255, shade + 5), 255))
    return bytes(pixels)


def init_project(project: Path, mod_id: str, name: str, description: str = "",
                 force: bool = False) -> Path:
    if not ID_RE.fullmatch(mod_id):
        raise ValueError("ID inválido: usa minúsculas, números, punto, guion o guion bajo (2–64 caracteres)")
    if not name.strip() or len(name) > 96:
        raise ValueError("el nombre debe tener entre 1 y 96 caracteres")
    if len(description) > 512:
        raise ValueError("la descripción no puede superar 512 caracteres")
    project = project.resolve()
    if project.exists():
        if not project.is_dir():
            raise ValueError("la ruta de proyecto ya existe y no es una carpeta")
        if any(project.iterdir()) and not force:
            raise ValueError("la carpeta no está vacía; usa otra ruta o --force para añadir la plantilla sin sobrescribir archivos existentes")
    project.mkdir(parents=True, exist_ok=True)

    gameplay = (
        f"id={mod_id}\n"
        f"name={name}\n"
        "version=1.0\n"
        "enabled=false\n"
        "# Ajustes opcionales: player.speed=1.1, world.day_speed=1.0\n"
    )
    data = project / "data"
    textures = project / "assets" / "textures"
    data.mkdir(parents=True, exist_ok=True)
    textures.mkdir(parents=True, exist_ok=True)
    (data / "gameplay.mfmod").write_text(gameplay, encoding="utf-8")
    _write_json(data / "blocks.json", [{
        "id": f"{mod_id}:basalto",
        "name": "Basalto de ejemplo",
        "shape": "cube",
        "hardness": 2.0,
        "tool": "pickaxe",
        "stack_limit": 64,
        "drop": f"{mod_id}:basalto",
        "textures": {
            "top": "assets/textures/basalto.rgba",
            "side": "assets/textures/basalto.rgba",
            "bottom": "assets/textures/basalto.rgba"
        }
    }])
    (textures / "basalto.rgba").write_bytes(_sample_rgba())
    (project / "README.md").write_text(
        f"# {name}\n\n"
        f"ID: `{mod_id}`\n\n"
        f"{description or 'Mod de Minefade creado con el asistente oficial.'}\n\n"
        "## Crear el paquete\n\n"
        "```bash\n"
        f"python3 tools/mfmod_project.py build \"{project}\" \"{mod_id}.mfmod3\"\n"
        "python3 tools/mfmod_project.py validate \"{mod_id}.mfmod3\"\n"
        "```\n\n"
        "## Contenido incluido\n\n"
        "- Un bloque de ejemplo con textura RGBA 16×16.\n"
        "- Ajustes de jugabilidad opcionales en `data/gameplay.mfmod`.\n"
        "- Paquete instalado desactivado por seguridad.\n\n"
        "## Añadir contenido\n\n"
        "Edita los JSON de `data/` y guarda los recursos dentro de `assets/`. "
        "Los IDs nuevos deben comenzar por tu namespace. Las referencias pueden usar "
        "`minecraft:`, `minefade:` o tu propio namespace. Ejecuta siempre validate antes de importar.\n\n"
        "**Nota:** que el validador acepte una capacidad no significa que todas sus funciones estén activadas en el runtime de esta versión. "
        "Consulta `docs/MF_MOD_FORMAT_V3.md` y las capacidades soportadas por la versión de Minefade.\n",
        encoding="utf-8"
    )
    return project


def build_project(project: Path, output: Path, engine_min: str, engine_max: str,
                  version: str, description: str) -> dict:
    project = project.resolve()
    if not project.is_dir():
        raise ValueError(f"no existe la carpeta del proyecto: {project}")
    # Only copy package-owned roots. README/editor files stay outside the archive.
    with tempfile.TemporaryDirectory(prefix="mfmod-project-") as temp:
        staging = Path(temp) / "source"
        for folder in ("data", "assets"):
            source = project / folder
            if source.exists():
                if source.is_symlink():
                    raise ValueError(f"{folder}: no se permiten enlaces simbólicos")
                shutil.copytree(source, staging / folder, symlinks=True)
        if not (staging / "data" / "gameplay.mfmod").is_file():
            raise ValueError("falta data/gameplay.mfmod; crea el proyecto con el comando init")
        result = create_package(staging, output, engine_min, engine_max, version, description)
    return result


def main() -> int:
    parser = argparse.ArgumentParser(
        description="Crea proyectos MFMod3, genera paquetes e identifica errores antes de importarlos."
    )
    sub = parser.add_subparsers(dest="command", required=True)

    init = sub.add_parser("init", help="crear una plantilla de mod lista para editar")
    init.add_argument("project", type=Path)
    init.add_argument("--id", required=True, dest="mod_id")
    init.add_argument("--name", required=True)
    init.add_argument("--description", default="")
    init.add_argument("--force", action="store_true")

    build = sub.add_parser("build", help="validar y generar el archivo .mfmod3")
    build.add_argument("project", type=Path)
    build.add_argument("output", type=Path)
    build.add_argument("--engine-min", default=ENGINE_VERSION)
    build.add_argument("--engine-max", default="2.4.99")
    build.add_argument("--version", default="1.0.0")
    build.add_argument("--description", default="")

    validate = sub.add_parser("validate", help="comprobar estructura, recursos, referencias y hashes")
    validate.add_argument("package", type=Path)
    validate.add_argument("--engine-version", default=ENGINE_VERSION)

    args = parser.parse_args()
    try:
        if args.command == "init":
            project = init_project(args.project, args.mod_id, args.name, args.description, args.force)
            print(f"Proyecto creado: {project}")
            print("Siguiente paso: python3 tools/mfmod_project.py build <carpeta> <mod.mfmod3>")
            return 0
        if args.command == "build":
            result = build_project(args.project, args.output, args.engine_min,
                                   args.engine_max, args.version, args.description)
        else:
            result = validate_package(args.package, args.engine_version)
        print(json.dumps(result, ensure_ascii=False, indent=2, sort_keys=True))
        return 0
    except (OSError, ValueError, KeyError, TypeError, shutil.Error) as error:
        print(f"MFMod: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
