#!/usr/bin/env python3
"""Authoring tools for the canonical data-only Minefade .mfmod v1 package."""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import sys
import tempfile
import zipfile
from pathlib import Path
from typing import Any

MAX_ARCHIVE = 128 * 1024 * 1024
MAX_ENTRIES = 4096
MAX_EXPANDED = 256 * 1024 * 1024
MAX_FILE = 32 * 1024 * 1024
MAX_MANIFEST = 256 * 1024
MAX_RATIO = 200
ID_RE = re.compile(r"[a-z][a-z0-9_.-]{0,63}")
SEMVER_RE = re.compile(
    r"(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)"
    r"(?:-([0-9A-Za-z.-]+))?(?:\+([0-9A-Za-z.-]+))?"
)
ALLOWED_CAPABILITIES = {
    "blocks", "items", "recipes", "entities", "biomes", "structures",
    "textures", "models", "animations", "sounds", "ui", "loot",
    "progression", "fluids", "particles", "events", "resource_overrides", "gameplay",
}
ALLOWED_MANIFEST_KEYS = {
    "format", "format_version", "id", "name", "version", "engine", "api",
    "scope", "author", "description", "license", "modules", "dependencies",
    "conflicts", "load_after", "capabilities", "permissions", "files",
}
REQUIRED_MANIFEST_KEYS = {
    "format", "format_version", "id", "name", "version", "engine", "api",
    "scope", "files",
}
REQUIRED_PATH_CAPABILITY = {
    "data/blocks.json": "blocks",
    "data/items.json": "items",
    "data/recipes.json": "recipes",
    "data/entities.json": "entities",
    "data/biomes.json": "biomes",
    "data/structures.json": "structures",
    "data/loot.json": "loot",
    "data/progression.json": "progression",
    "data/events.json": "events",
    "data/gameplay.json": "gameplay",
}
FORBIDDEN_SUFFIXES = (
    ".so", ".dll", ".dylib", ".exe", ".dex", ".jar", ".class", ".apk", ".wasm",
)


def current_engine_version() -> str:
    gradle = Path(__file__).resolve().parents[1] / "app" / "build.gradle.kts"
    source = gradle.read_text(encoding="utf-8")
    match = re.search(r'(?m)^\s*val\s+minefadeVersionName\s*=\s*"([^"]+)"', source)
    if match is None:
        raise ValueError("minefadeVersionName no existe en app/build.gradle.kts")
    version = match.group(1)
    _parse_version(version)
    return version


def _parse_version(value: Any) -> tuple[int, int, int, str]:
    if not isinstance(value, str):
        raise ValueError(f"versión SemVer no válida: {value!r}")
    match = SEMVER_RE.fullmatch(value)
    if match is None:
        raise ValueError(f"versión SemVer no válida: {value!r}")
    return int(match.group(1)), int(match.group(2)), int(match.group(3)), match.group(4) or ""


def _version_key(value: str) -> tuple[int, int, int, int, str]:
    major, minor, patch, prerelease = _parse_version(value)
    return major, minor, patch, 0 if prerelease else 1, prerelease


def _parse_version_requirement(value: Any) -> None:
    """Validate the SemVer requirements accepted by Rust's semver crate."""
    if not isinstance(value, str) or not value or len(value) > 128:
        raise ValueError("rango de dependencia inválido")
    if value == "*":
        return
    for raw_part in value.split(","):
        part = raw_part.strip()
        if not part:
            raise ValueError("rango de dependencia inválido")
        comparator = ""
        for prefix in (">=", "<=", ">", "<", "=", "^", "~"):
            if part.startswith(prefix):
                comparator = prefix
                part = part[len(prefix):].strip()
                break
        if not part or part == "*" or "*" in part or "x" in part.lower():
            raise ValueError("comodines de dependencia no admitidos; usa SemVer explícito")
        _parse_version(part)


def _safe_path(value: str) -> bool:
    if not isinstance(value, str) or not value or len(value) > 240:
        return False
    if not value.isascii() or value.startswith("/") or "\\" in value or ":" in value:
        return False
    if "//" in value or "\x00" in value:
        return False
    return all(part not in ("", ".", "..") for part in value.split("/"))


def _safe_module_path(value: str) -> bool:
    return (
        isinstance(value, str)
        and value.endswith("/")
        and _safe_path(value[:-1])
        and value.startswith(("data/", "assets/", "locales/"))
    )


def _required_capability(path: str, api_max: int) -> str | None:
    if path == "data/overrides.json" and api_max >= 2:
        return "resource_overrides"
    if path in REQUIRED_PATH_CAPABILITY:
        return REQUIRED_PATH_CAPABILITY[path]
    for root, capability in (
        ("assets/textures/", "textures"),
        ("assets/models/", "models"),
        ("assets/animations/", "animations"),
        ("assets/sounds/", "sounds"),
        ("assets/ui/", "ui"),
        ("assets/particles/", "particles"),
    ):
        if path.startswith(root):
            return capability
    return None


def _reject_duplicate_json_keys(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    output: dict[str, Any] = {}
    for key, value in pairs:
        if key in output:
            raise ValueError(f"clave JSON duplicada: {key}")
        output[key] = value
    return output


def _read_json(data: bytes, source: str) -> dict[str, Any]:
    try:
        value = json.loads(data.decode("utf-8"), object_pairs_hook=_reject_duplicate_json_keys)
    except (UnicodeDecodeError, json.JSONDecodeError) as error:
        raise ValueError(f"{source}: JSON UTF-8 inválido: {error}") from error
    if not isinstance(value, dict):
        raise ValueError(f"{source}: se esperaba un objeto JSON")
    return value


def _validate_manifest(manifest: dict[str, Any], payloads: dict[str, bytes]) -> None:
    missing = REQUIRED_MANIFEST_KEYS - manifest.keys()
    unknown = manifest.keys() - ALLOWED_MANIFEST_KEYS
    if missing or unknown:
        raise ValueError(f"manifest.json: faltan {sorted(missing)}; sobran {sorted(unknown)}")
    if (
        manifest["format"] != "MFMod"
        or isinstance(manifest["format_version"], bool)
        or not isinstance(manifest["format_version"], int)
        or manifest["format_version"] != 1
    ):
        raise ValueError("solo se admite el paquete canónico MFMod format_version 1")
    mod_id = manifest["id"]
    if not isinstance(mod_id, str) or not ID_RE.fullmatch(mod_id):
        raise ValueError("id del mod no válido")
    name = manifest["name"]
    if not isinstance(name, str) or not name.strip() or len(name) > 128:
        raise ValueError("name no válido")
    _parse_version(manifest["version"])
    engine = manifest["engine"]
    api = manifest["api"]
    if not isinstance(engine, dict) or set(engine) != {"min", "max"}:
        raise ValueError("engine debe contener min y max")
    if not isinstance(api, dict) or set(api) != {"min", "max"}:
        raise ValueError("api debe contener min y max")
    if _version_key(engine["min"]) > _version_key(engine["max"]):
        raise ValueError("engine.min supera engine.max")
    if (
        isinstance(api["min"], bool) or isinstance(api["max"], bool)
        or not isinstance(api["min"], int) or not isinstance(api["max"], int)
        or api["min"] <= 0 or api["min"] > api["max"]
    ):
        raise ValueError("rango api inválido")
    if manifest["scope"] not in ("world", "global"):
        raise ValueError("scope debe ser world o global")
    for key in ("author", "description", "license"):
        value = manifest.get(key)
        if value is not None and (not isinstance(value, str) or len(value) > 512):
            raise ValueError(f"{key} debe ser texto de hasta 512 caracteres")

    dependencies = manifest.get("dependencies", [])
    if not isinstance(dependencies, list) or len(dependencies) > 256:
        raise ValueError("dependencies debe ser una lista válida")
    seen_dependencies: set[str] = set()
    for dependency in dependencies:
        if not isinstance(dependency, dict) or set(dependency) - {"id", "version", "optional"}:
            raise ValueError("registro de dependencia inválido")
        dep_id = dependency.get("id")
        if (
            not isinstance(dep_id, str) or not ID_RE.fullmatch(dep_id)
            or dep_id == mod_id or dep_id in seen_dependencies
        ):
            raise ValueError("ID de dependencia duplicado, inválido o autorreferente")
        seen_dependencies.add(dep_id)
        _parse_version_requirement(dependency.get("version"))
        if "optional" in dependency and not isinstance(dependency["optional"], bool):
            raise ValueError(f"dependencies[{dep_id}].optional debe ser booleano")

    for key in ("conflicts", "load_after"):
        values = manifest.get(key, [])
        if not isinstance(values, list) or len(values) > 256:
            raise ValueError(f"{key} debe ser una lista válida")
        if any(not isinstance(item, str) or not ID_RE.fullmatch(item) or item == mod_id for item in values):
            raise ValueError(f"{key} contiene un ID no válido")
        if len(set(values)) != len(values):
            raise ValueError(f"{key} contiene IDs duplicados")

    modules = manifest.get("modules", [])
    if not isinstance(modules, list) or len(modules) > 32:
        raise ValueError("modules debe ser una lista válida")
    seen_modules: set[str] = set()
    for module in modules:
        if not isinstance(module, dict) or set(module) != {"type", "path"}:
            raise ValueError("módulo debe contener type y path")
        if module["type"] not in ("data", "assets", "localization") or not _safe_module_path(module["path"]):
            raise ValueError("tipo o ruta de módulo no permitidos")
        if module["path"] in seen_modules:
            raise ValueError("ruta de módulo duplicada")
        seen_modules.add(module["path"])

    capabilities = manifest.get("capabilities", [])
    if (
        not isinstance(capabilities, list)
        or any(not isinstance(item, str) or item not in ALLOWED_CAPABILITIES for item in capabilities)
        or len(capabilities) != len(set(capabilities))
    ):
        raise ValueError("capabilities desconocidas o duplicadas")
    if manifest.get("permissions", []) != []:
        raise ValueError("MFMod v1 no admite permisos de sistema ni código ejecutable")

    files = manifest["files"]
    if not isinstance(files, dict) or set(files) != set(payloads):
        raise ValueError("manifest.files no coincide exactamente con los recursos del ZIP")
    for path, payload in payloads.items():
        if (
            not _safe_path(path)
            or not path.startswith(("data/", "assets/", "locales/"))
            or path.lower().endswith(FORBIDDEN_SUFFIXES)
        ):
            raise ValueError(f"ruta de recurso no permitida: {path}")
        record = files[path]
        if not isinstance(record, dict) or set(record) != {"size", "sha256"}:
            raise ValueError(f"registro size/SHA-256 inválido: {path}")
        digest = hashlib.sha256(payload).hexdigest()
        if (
            isinstance(record["size"], bool) or not isinstance(record["size"], int)
            or record["size"] != len(payload) or record["sha256"] != digest
        ):
            raise ValueError(f"hash o tamaño no coincide: {path}")
        capability = _required_capability(path, api["max"])
        if capability and capability not in capabilities:
            raise ValueError(f"{path} requiere la capability {capability}")


def validate_package(path: Path, engine_version: str | None = None) -> tuple[dict[str, Any], dict[str, bytes]]:
    current = engine_version or current_engine_version()
    _parse_version(current)
    if not path.is_file() or path.stat().st_size <= 0 or path.stat().st_size > MAX_ARCHIVE:
        raise ValueError("archivo .mfmod vacío, inexistente o mayor de 128 MiB")
    payloads: dict[str, bytes] = {}
    manifest_bytes: bytes | None = None
    names: set[str] = set()
    expanded = 0
    try:
        with zipfile.ZipFile(path, "r") as archive:
            if not 1 <= len(archive.infolist()) <= MAX_ENTRIES:
                raise ValueError("cantidad de entradas ZIP fuera del límite")
            for info in archive.infolist():
                name = info.filename
                checked_name = name[:-1] if info.is_dir() and name.endswith("/") else name
                if not _safe_path(checked_name) or name in names:
                    raise ValueError(f"ruta insegura o duplicada: {name}")
                names.add(name)
                unix_mode = (info.external_attr >> 16) & 0xF000
                if unix_mode == 0xA000:
                    raise ValueError(f"no se permiten enlaces simbólicos: {name}")
                if info.is_dir():
                    continue
                size_limit = MAX_MANIFEST if name == "manifest.json" else MAX_FILE
                if info.file_size <= 0 or info.file_size > size_limit:
                    raise ValueError(f"tamaño de entrada fuera del límite: {name}")
                expanded += info.file_size
                if expanded > MAX_EXPANDED:
                    raise ValueError("el ZIP expandido supera 256 MiB")
                if info.file_size and (
                    info.compress_size == 0 or info.file_size > info.compress_size * MAX_RATIO
                ):
                    raise ValueError(f"ratio de compresión sospechoso: {name}")
                with archive.open(info, "r") as stream:
                    data = stream.read(size_limit + 1)
                if len(data) != info.file_size or len(data) > size_limit:
                    raise ValueError(f"tamaño real inconsistente: {name}")
                if name == "manifest.json":
                    if manifest_bytes is not None:
                        raise ValueError("manifest.json duplicado")
                    manifest_bytes = data
                else:
                    payloads[name] = data
    except zipfile.BadZipFile as error:
        raise ValueError("el archivo no es un ZIP válido") from error
    if manifest_bytes is None:
        raise ValueError("falta manifest.json")
    manifest = _read_json(manifest_bytes, "manifest.json")
    _validate_manifest(manifest, payloads)
    min_version = _version_key(manifest["engine"]["min"])
    max_version = _version_key(manifest["engine"]["max"])
    actual_version = _version_key(current)
    if not min_version <= actual_version <= max_version:
        raise ValueError(f"el paquete no admite Minefade {current}")
    return manifest, payloads


def build_package(root: Path, output: Path) -> dict[str, Any]:
    root = root.resolve()
    if not root.is_dir() or root.is_symlink():
        raise ValueError("la carpeta fuente no es un directorio seguro")
    manifest_path = root / "manifest.json"
    if not manifest_path.is_file() or manifest_path.is_symlink():
        raise ValueError("falta manifest.json regular en la carpeta fuente")
    manifest = _read_json(manifest_path.read_bytes(), str(manifest_path))
    output_resolved = output.expanduser().resolve()
    payloads: dict[str, bytes] = {}
    for source in sorted(root.rglob("*")):
        if source.is_symlink():
            raise ValueError(f"no se permiten enlaces simbólicos: {source}")
        if not source.is_file() or source == manifest_path or source.resolve() == output_resolved:
            continue
        # README.md documents the source project and is not a runtime resource.
        if source.parent == root and source.name.lower() == "readme.md":
            continue
        relative = source.relative_to(root).as_posix()
        if not _safe_path(relative):
            raise ValueError(f"ruta no permitida: {relative}")
        payload = source.read_bytes()
        if len(payload) > MAX_FILE:
            raise ValueError(f"archivo supera 32 MiB: {relative}")
        payloads[relative] = payload
    if not payloads:
        raise ValueError("el mod no contiene archivos de recursos")

    capabilities = set(manifest.get("capabilities", []))
    api = manifest.get("api", {})
    api_max = api.get("max", 1) if isinstance(api, dict) else 1
    for path in payloads:
        required = _required_capability(path, api_max)
        if required:
            capabilities.add(required)
    manifest["capabilities"] = sorted(capabilities)
    modules = []
    for kind, directory in (("data", "data/"), ("assets", "assets/"), ("localization", "locales/")):
        if any(path.startswith(directory) for path in payloads):
            modules.append({"type": kind, "path": directory})
    manifest["modules"] = modules
    manifest["files"] = {
        path: {"size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
        for path, data in sorted(payloads.items())
    }
    _validate_manifest(manifest, payloads)

    output = output_resolved
    output.parent.mkdir(parents=True, exist_ok=True)
    temporary: Path | None = None
    try:
        with tempfile.NamedTemporaryFile(prefix=output.name + ".", suffix=".part",
                                         dir=output.parent, delete=False) as handle:
            temporary = Path(handle.name)
        with zipfile.ZipFile(temporary, "w", compression=zipfile.ZIP_DEFLATED, compresslevel=6) as archive:
            archive.writestr("manifest.json", json.dumps(
                manifest, ensure_ascii=False, sort_keys=True, separators=(",", ":")
            ).encode("utf-8"))
            for path, data in sorted(payloads.items()):
                archive.writestr(path, data)
        os.replace(temporary, output)
        temporary = None
    finally:
        if temporary is not None:
            temporary.unlink(missing_ok=True)
    validated_manifest, validated_payloads = validate_package(output)
    return _summary(validated_manifest, validated_payloads, output)


def _summary(manifest: dict[str, Any], payloads: dict[str, bytes], path: Path) -> dict[str, Any]:
    return {
        "package": str(path),
        "id": manifest["id"],
        "name": manifest["name"],
        "version": manifest["version"],
        "format": "MFMod v1",
        "engine": manifest["engine"],
        "api": manifest["api"],
        "scope": manifest["scope"],
        "capabilities": sorted(manifest.get("capabilities", [])),
        "files": len(payloads),
        "expanded_bytes": sum(map(len, payloads.values())),
    }


def init_project(root: Path, mod_id: str, name: str, scope: str, author: str) -> Path:
    if not ID_RE.fullmatch(mod_id):
        raise ValueError("id inválido; usa minúsculas, números, punto, guion o guion bajo")
    if not name.strip() or len(name) > 128:
        raise ValueError("name debe tener entre 1 y 128 caracteres")
    if scope not in ("world", "global"):
        raise ValueError("scope debe ser world o global")
    root = root.expanduser().resolve()
    if root.exists() and any(root.iterdir()):
        raise ValueError("la carpeta de destino ya existe y no está vacía")
    root.mkdir(parents=True, exist_ok=True)
    (root / "data").mkdir(exist_ok=True)
    (root / "data" / "gameplay.json").write_text('{\n  "schema_version": 1\n}\n', encoding="utf-8")
    manifest = {
        "format": "MFMod",
        "format_version": 1,
        "id": mod_id,
        "name": name,
        "version": "1.0.0",
        "engine": {"min": current_engine_version(), "max": current_engine_version()},
        "api": {"min": 1, "max": 1},
        "scope": scope,
        "author": author[:512],
        "description": "",
        "modules": [{"type": "data", "path": "data/"}],
        "dependencies": [],
        "conflicts": [],
        "load_after": [],
        "capabilities": [],
        "permissions": [],
        "files": {},
    }
    (root / "manifest.json").write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    return root


def inspect_package(path: Path) -> dict[str, Any]:
    manifest, payloads = validate_package(path)
    summary = _summary(manifest, payloads, path)
    summary["resources"] = [
        {"path": name, "size": len(data), "sha256": hashlib.sha256(data).hexdigest()}
        for name, data in sorted(payloads.items())
    ]
    return summary


def diff_packages(old_path: Path, new_path: Path) -> dict[str, Any]:
    old_manifest, old_files = validate_package(old_path)
    new_manifest, new_files = validate_package(new_path)
    changed = sorted(
        path for path in old_files.keys() & new_files.keys()
        if hashlib.sha256(old_files[path]).digest() != hashlib.sha256(new_files[path]).digest()
    )
    return {
        "id": new_manifest["id"],
        "old_version": old_manifest["version"],
        "new_version": new_manifest["version"],
        "added": sorted(new_files.keys() - old_files.keys()),
        "removed": sorted(old_files.keys() - new_files.keys()),
        "changed": changed,
        "manifest_changes": sorted(
            key for key in (old_manifest.keys() | new_manifest.keys())
            if old_manifest.get(key) != new_manifest.get(key) and key != "files"
        ),
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    commands = parser.add_subparsers(dest="command", required=True)
    init = commands.add_parser("init", help="create a canonical .mfmod project")
    init.add_argument("directory", type=Path)
    init.add_argument("--id", required=True)
    init.add_argument("--name", required=True)
    init.add_argument("--scope", choices=("world", "global"), default="world")
    init.add_argument("--author", default="")
    build = commands.add_parser("build", help="build a canonical .mfmod v1 ZIP")
    build.add_argument("directory", type=Path)
    build.add_argument("--output", type=Path)
    validate = commands.add_parser("validate", help="validate a .mfmod package")
    validate.add_argument("package", type=Path)
    validate.add_argument("--engine-version")
    inspect = commands.add_parser("inspect", help="inspect a validated package")
    inspect.add_argument("package", type=Path)
    diff = commands.add_parser("diff", help="compare the resources and manifests of two packages")
    diff.add_argument("old", type=Path)
    diff.add_argument("new", type=Path)
    args = parser.parse_args(argv)
    try:
        if args.command == "init":
            root = init_project(args.directory, args.id, args.name, args.scope, args.author)
            result: Any = {"project": str(root), "manifest": str(root / "manifest.json")}
        elif args.command == "build":
            output = args.output or args.directory.with_suffix(".mfmod")
            result = build_package(args.directory, output)
        elif args.command == "validate":
            manifest, payloads = validate_package(args.package, args.engine_version)
            result = _summary(manifest, payloads, args.package)
        elif args.command == "inspect":
            result = inspect_package(args.package)
        else:
            result = diff_packages(args.old, args.new)
        print(json.dumps(result, ensure_ascii=False, sort_keys=True))
        return 0
    except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile) as error:
        print(f"mfmod: error: {error}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
