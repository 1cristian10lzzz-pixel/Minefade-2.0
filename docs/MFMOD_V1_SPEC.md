# MFMod v1 — formato único de mods de Minefade

**Estado:** especificación y validador Rust inicial; importador Android, runtime de contenido y migración todavía pendientes.

## Decisión

- Un único archivo .mfmod.
- ZIP con manifest.json canónico.
- format: "MFMod" y format_version: 1.
- Un único validador Rust.
- Solo contenido declarativo y recursos en v1. No DEX, JAR, SO, APK, WASM ni scripts ejecutables.
- Los formatos históricos solo se aceptan en importador de migración. Nunca se cargan directamente en el runtime nuevo.

La extensión .mfmod queda reservada al paquete canónico ZIP. El importador heredado debe identificar los archivos antiguos por contenido/extensión y convertirlos antes de instalarlos. No borrar los originales durante la conversión.

## Estructura

    Example.mfmod
    ├── manifest.json
    ├── data/
    │   ├── gameplay.json
    │   ├── blocks/
    │   ├── items/
    │   ├── recipes/
    │   ├── entities/
    │   ├── biomes/
    │   ├── structures/
    │   ├── loot/
    │   └── progression/
    ├── assets/
    │   ├── textures/
    │   ├── models/
    │   ├── animations/
    │   ├── sounds/
    │   ├── particles/
    │   └── ui/
    └── locales/

Carpetas opcionales; cada archivo incluido debe estar indexado en files.

## Manifiesto de referencia

    {
      "format": "MFMod",
      "format_version": 1,
      "id": "cristales",
      "name": "Cristales",
      "version": "1.0.0",
      "engine": { "min": "1.0.0", "max": "1.9.99" },
      "api": { "min": 1, "max": 1 },
      "scope": "world",
      "author": "Creador",
      "description": "Minerales y herramientas",
      "license": "MIT",
      "modules": [
        { "type": "data", "path": "data/" },
        { "type": "assets", "path": "assets/" },
        { "type": "localization", "path": "locales/" }
      ],
      "dependencies": [
        { "id": "base_api", "version": ">=1.0.0,<2.0.0", "optional": false }
      ],
      "conflicts": [],
      "load_after": [],
      "capabilities": ["blocks", "items", "recipes", "textures"],
      "permissions": [],
      "files": {
        "data/gameplay.json": {
          "size": 15,
          "sha256": "HASH_SHA256_REAL_DEL_CONTENIDO"
        }
      }
    }

El hash es un marcador y debe reemplazarse por SHA-256 real. files debe indexar exactamente todos los archivos, excepto manifest.json.

## Presupuestos iniciales

Valores de diseño para validar y ajustar con mediciones Android; no son garantías universales.

| Recurso | Límite inicial |
|---|---:|
| ZIP comprimido | 128 MiB |
| Total expandido | 256 MiB |
| Entradas | 4.096 |
| Manifiesto | 256 KiB |
| Archivo individual | 32 MiB |
| Ratio de compresión | 200:1 |

El validador comprueba tamaño real al descomprimir, rutas, duplicados, symlinks, índice exacto, hashes y extensiones ejecutables prohibidas. El runtime debe añadir presupuestos de memoria decodificada para texturas, modelos y audio.

## Identidad y dependencias

IDs minúsculos estables, SemVer para cada mod, rangos separados de motor/API, grafo acíclico y orden topológico determinista. Los conflictos se notifican; no se permite sobrescritura silenciosa. El fingerprint de mods activos y su lockfile deben persistirse por mundo.

## Seguridad y límites de v1

- Rechazar rutas absolutas, traversal, backslash, colon, rutas ambiguas, duplicados y symlinks.
- No cargar código nativo, DEX/JAR, APK, scripts o WASM.
- No permitir acceso directo a filesystem, red, JNI ni GLES desde mods.
- Una capability declarada no activa una función si el runtime no la implementa.
- Instalación futura: staging, validación completa, fsync y rename atómico; rollback sin tocar el paquete anterior.
- La recarga de assets/configuración puede ser transaccional; cambios de IDs/worldgen requieren reinicio o migración.

## Implementación actual de esta rama

Rust valida ZIP, manifiesto, SemVer, rutas, límites, symlinks, ejecutables, índice y SHA-256; también resuelve dependencias, conflictos, ciclos y orden de carga determinista. JNI expone ambas funciones a Java. La integración del selector SAF y la instalación transaccional, la carga del orden resuelto en el registry nativo, lockfile por mundo, importador de formatos antiguos y eliminación de loaders v1/v2/v3 siguen pendientes.
