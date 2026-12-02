# YAMALS 1.0 — sistema unificado de mods de Minefade

**Estado:** fundación del validador Rust en desarrollo. Esta especificación define el contrato del nuevo sistema; ninguna capability se considera disponible hasta que su registro, loader, integración y pruebas estén conectados.

## Decisión

- Un único sistema activo: YAMALS 1.0.
- Un único archivo distribuible: .mfmod (ZIP).
- Un manifiesto canónico: manifest.json, con format = YAMALS y format_version = 1.0.
- Un validador central en Rust.
- Los runtimes v1/v2/v3 dejan de ser rutas activas. Los formatos anteriores solo podrán entrar por un conversor temporal que genere YAMALS; el motor nunca los ejecutará directamente.
- No se borran automáticamente mods existentes. La migración conserva originales, muestra vista previa y permite rollback.
- YAMALS 1.0 es declarativo: no carga DEX/JAR, bibliotecas nativas ni scripts WASM.

## Estructura

    Nombre.mfmod
    ├── manifest.json
    ├── data/
    │   ├── gameplay.json
    │   ├── blocks/*.json
    │   ├── items/*.json
    │   ├── recipes/*.json
    │   ├── entities/*.json
    │   ├── loot/*.json
    │   ├── biomes/*.json
    │   ├── structures/*.json
    │   ├── dimensions/*.json
    │   ├── fluids/*.json
    │   ├── particles/*.json
    │   └── progression/*.json
    ├── assets/
    │   ├── textures/
    │   ├── models/
    │   ├── animations/
    │   ├── sounds/
    │   └── ui/
    └── locales/
        ├── es-ES.json
        └── en-US.json

## Manifiesto canónico

    {
      "format": "YAMALS",
      "format_version": "1.0",
      "id": "crystals",
      "name": "Cristales",
      "version": "1.0.0",
      "author": "Nombre del creador",
      "description": "Contenido adicional para Minefade",
      "license": "MIT",
      "engine": { "min": "2.4.6", "max": "2.9.99" },
      "api": { "min": 1, "max": 1 },
      "scope": "world",
      "modules": [
        { "type": "data", "path": "data/" },
        { "type": "assets", "path": "assets/" },
        { "type": "localization", "path": "locales/" }
      ],
      "dependencies": [
        { "id": "base_api", "version": ">=1.0.0, <2.0.0", "optional": false }
      ],
      "conflicts": [],
      "load_after": [],
      "capabilities": ["blocks", "items", "recipes", "textures"],
      "permissions": [],
      "files": {
        "data/blocks/crystal_ore.json": {
          "size": 128,
          "sha256": "sha256-hexadecimal-en-minúsculas-de-64-caracteres"
        }
      }
    }

El hash de manifest.json no se incluye en files para evitar autorreferencia. Todos los demás archivos deben estar declarados exactamente una vez. Las rutas son relativas, ASCII y no pueden contener segmentos padre.

## Presupuestos iniciales

| Recurso | Límite |
|---|---:|
| ZIP comprimido | 32 MiB |
| Entradas ZIP | 4.096 |
| Total expandido | 64 MiB |
| Archivo individual | 16 MiB |
| Manifiesto | 128 KiB |
| Ratio de compresión | 200:1 |
| Ruta | 240 bytes, relativa, ASCII |
| Código nativo, DEX/JAR y WASM | Prohibidos en 1.0 |

La validación rechaza Zip Slip, rutas absolutas, segmentos .., separadores ambiguos, enlaces simbólicos, entradas duplicadas, tamaños inconsistentes, ZIP malformado, hashes incorrectos, archivos no indexados y payloads ejecutables. No extrae recursos a disco.

Los límites son presupuestos iniciales, no garantía de rendimiento. Se deben medir memoria pico, tiempo de importación y memoria de texturas en ARM64 y ARMv7; los perfiles modestos pueden reducirlos.

## Carga y seguridad

1. Validar el paquete entero antes de instalar.
2. Resolver dependencias y conflictos como grafo determinista; ciclos y rangos incompatibles impiden activar.
3. Mostrar identidad, versión, capabilities, dependencias y conflictos antes de activar.
4. Instalar en staging y publicar mediante rename atómico; mantener copia anterior para rollback.
5. Crear lockfile por mundo con ID, versión, API, SHA-256 y orden.
6. Si falta un mod, conservar IDs/datos desconocidos y abrir en modo seguro; nunca borrar inventario ni reemplazar bloques desconocidos por aire.
7. Recargar assets/UI/audio solo cuando sea seguro. Cambios de IDs, bloques o worldgen requieren reinicio o migración explícita.

## Plan de integración

A. Validador Rust y pruebas adversas (fundación actual).  
B. Puente Android mínimo: Java entrega URI/bytes; Rust valida y devuelve errores estructurados.  
C. Importación con staging, hashes, vista previa y rollback; exportación siempre YAMALS.  
D. Runtime único de datos; retirar parsers activos v1/v2/v3 de Java/C++/Python.  
E. Conectar bloques, objetos, recetas, entidades, IA declarativa, worldgen, modelos, animaciones, audio y UI con gates reales.  
F. Lockfile por mundo, dependencias y hash de conjunto LAN.  
G. Evaluar WASM solo tras seleccionar un runtime mantenido, auditar sandbox/fuel/memoria y probarlo en Android real.

## Aceptación

- Crear → validar → instalar → exportar conserva datos, IDs y hashes.
- Corpus real v1/v2/v3 migra sin ejecutar runtimes antiguos.
- Fuzzing cubre ZIP bomb, Zip Slip, symlinks, duplicados, Unicode ambiguo, truncados, tamaños y hashes.
- La importación no bloquea el hilo principal.
- Ninguna capability se anuncia sin loader, integración y tests.
- CI prueba Rust host y compila APK ARM64/ARMv7.
- Pruebas físicas verifican memoria, rendimiento, estabilidad y rollback.

**No se declara completo todavía:** falta conectar importador Android, migradores, runtime de contenido, lockfile, UI y pruebas en teléfonos reales.
