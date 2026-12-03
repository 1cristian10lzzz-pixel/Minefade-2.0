# MFMod v1 — formato único de mods de Minefade

**Estado en esta rama:** instalación transaccional Rust, migración Android, registro nativo de contenido y validación Rust conectados. La API de eventos v1 añade acciones declarativas acotadas; las capacidades sin runtime siguen sin activarse.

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
    │   ├── gameplay.mfmod (legacy migration payload only; not canonical v1 content)
    │   ├── blocks.json
    │   ├── items.json
    │   ├── recipes.json
    │   ├── entities.json
    │   ├── biomes.json
    │   ├── structures.json
    │   ├── events.json
    │   ├── loot.json (reservado; runtime pendiente)
    │   └── progression.json (reservado; runtime pendiente)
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
      "capabilities": ["blocks", "items", "recipes", "textures", "events"],
      "permissions": [],
      "files": {
        "data/gameplay.json": {
          "size": 15,
          "sha256": "HASH_SHA256_REAL_DEL_CONTENIDO"
        }
      }
    }

El hash es un marcador y debe reemplazarse por SHA-256 real. files debe indexar exactamente todos los archivos, excepto manifest.json. Los registros JSON canónicos del runtime actual son arrays en data/blocks.json, items.json, recipes.json, entities.json, biomes.json, structures.json y events.json. El formato por carpetas con un JSON por definición queda reservado y no se debe anunciar como cargable hasta añadir su agregador.


## API declarativa de eventos MFMod v1

El paquete puede incluir data/events.json y declarar la capability events. En esta implementación inicial solo existe el evento block.break y la acción drop_item; el motor los ejecuta después de confirmar que el bloque se rompió.

Ejemplo:

```json
[
  {
    "id": "cristales:ore_extra_drop",
    "event": "block.break",
    "block": "cristales:crystal_ore",
    "actions": [
      { "type": "drop_item", "item": "cristales:crystal", "count": 2, "chance": 0.35 }
    ]
  }
]
```

Límites: 128 reglas por paquete, 8 acciones por regla, cantidad 1–16, probabilidad 0–1, IDs namespaced y referencias locales/vanilla permitidas. No hay ejecución de scripts ni llamadas arbitrarias. loot, progression, fluids, scripting, eventos de entidad y eventos de UI siguen sin runtime y no deben considerarse habilitados solo por aparecer en un manifiesto.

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

Rust valida ZIP, manifiesto, SemVer, rutas, límites, symlinks, ejecutables, índice y SHA-256; resuelve dependencias, conflictos, ciclos y orden determinista; instala por staging y rename; y valida bloques, objetos, recetas, entidades, biomas, estructuras y eventos. Android importa mediante SAF y migra formatos históricos a MFMod v1. El runtime nativo consume bloques, objetos, recetas, biomas, estructuras, entidades, UI y eventos block.break/drop_item. Pendiente: verificar hashes de todo el árbol en cada arranque, soporte completo de archivos por carpetas, loot/progression y demás eventos, editor visual completo, scripting aislado si se decide añadirlo y pruebas físicas.
