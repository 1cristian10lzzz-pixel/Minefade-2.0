# Crear mods de Minefade sin errores de importación

Esta guía usa el formato MFMod v3 de Minefade 2.4.x. El asistente genera una plantilla, crea el paquete y valida sus recursos antes de importarlo.

## Requisitos

- Python 3.10 o superior.
- Ejecutar los comandos desde la raíz del repositorio.
- No necesitas instalar Pillow ni herramientas externas para la plantilla inicial: la textura RGBA de ejemplo se genera con Python estándar.

## Flujo rápido

### 1. Crear un proyecto

```bash
python3 tools/mfmod_project.py init mods/mi_primer_mod --id mi_primer_mod --name "Mi primer mod" --description "Mi primer contenido para Minefade"
```

El asistente crea:
- `data/gameplay.mfmod`: metadatos y ajustes opcionales, desactivados por defecto.
- `data/blocks.json`: un bloque de ejemplo namespaced.
- `assets/textures/basalto.rgba`: textura RGBA 16×16 válida.
- `README.md`: instrucciones del proyecto.

El asistente no sobrescribe carpetas que ya contienen archivos. Usa una carpeta nueva para cada proyecto.

### 2. Editar el contenido

Los identificadores nuevos deben tener el namespace del mod:

```json
{
  "id": "mi_primer_mod:basalto",
  "name": "Basalto",
  "shape": "cube",
  "hardness": 2.0,
  "tool": "pickaxe",
  "stack_limit": 64,
  "drop": "mi_primer_mod:basalto",
  "textures": {
    "top": "assets/textures/basalto.rgba",
    "side": "assets/textures/basalto.rgba",
    "bottom": "assets/textures/basalto.rgba"
  }
}
```

Las rutas de recursos son relativas a la raíz del paquete. No uses rutas absolutas, `..`, enlaces simbólicos ni archivos ejecutables. Las texturas RGBA de bloque/icono admitidas por esta versión son 16×16 píxeles y 1024 bytes.

### 3. Construir el paquete

```bash
python3 tools/mfmod_project.py build mods/mi_primer_mod salida/mi_primer_mod.mfmod3
```

El comando valida el proyecto antes de crear el ZIP. Si hay un error, muestra el archivo/campo que debe corregirse. Los README y archivos auxiliares del editor no se introducen en el paquete.

### 4. Validar antes de importar

```bash
python3 tools/mfmod_project.py validate salida/mi_primer_mod.mfmod3
```

La validación comprueba:
- Estructura ZIP y límites de tamaño/cantidad de archivos.
- Rutas seguras y tipos de archivo permitidos.
- Manifiesto y compatibilidad de versión del motor.
- Hash SHA-256 y tamaño de cada recurso.
- IDs namespaced, duplicados y referencias a recursos.
- Rangos numéricos, formas de bloque, drops, recetas, estaciones y acciones UI permitidas.
- Que los mods nuevos se instalen desactivados.

También puedes ejecutar la suite de regresión:

```bash
python3 -m pytest -q tests/test_mfmod3.py tests/test_mfmod_project.py
```

## Archivos de contenido admitidos

| Archivo | Uso |
|---|---|
| `data/gameplay.mfmod` | Ajustes de jugabilidad compatibles con el formato heredado |
| `data/blocks.json` | Definiciones de bloques |
| `data/items.json` | Definiciones declarativas de objetos |
| `data/recipes.json` | Recetas y estaciones |
| `data/entities.json` | Entidades y referencias a modelos/texturas |
| `data/biomes.json` | Parámetros declarativos de biomas |
| `data/structures.json` | Estructuras basadas en posiciones de bloques |
| `data/ui.json` | Documentos RML/RCSS y acciones permitidas |
| `data/sounds.json` | Eventos de sonido y recursos |

Los módulos son opcionales: no crees archivos vacíos innecesarios. Si un módulo está presente, debe contener JSON válido y respetar su esquema. No copies ejemplos de una versión diferente del formato.

## Errores frecuentes y solución

- **ID sin namespace:** usa `tu_mod:identificador` para contenido nuevo.
- **Namespace incorrecto:** todos los IDs creados por el mod deben usar el mismo ID declarado en `gameplay.mfmod`.
- **Recurso inexistente:** comprueba que la ruta escrita en JSON coincide exactamente con la ubicación del archivo.
- **Textura RGBA incorrecta:** debe tener 1024 bytes (16×16×4 canales).
- **Drop no definido:** registra el bloque/objeto de destino antes de referenciarlo y usa un ID compatible.
- **Receta sin ingredientes:** incluye entre 1 y 9 ingredientes y una estación admitida.
- **Versión incompatible:** ajusta `--engine-min` y `--engine-max` solo si sabes qué versiones soporta realmente el paquete.
- **Hash distinto:** vuelve a construir el paquete después de editar cualquier recurso; no modifiques el ZIP manualmente.
- **Paquete no importable:** comprueba que la app y el generador usan la misma versión de formato. No cambies la extensión para convertir v1/v2 en v3.

## Seguridad y límites reales

MFMod v3 es declarativo: no carga bibliotecas nativas, DEX, JAR ni scripts externos. Los mods se instalan desactivados y el motor valida el paquete antes de habilitarlo.

La aceptación del validador no garantiza por sí sola que todas las capacidades estén implementadas en el runtime. En esta rama, el registro nativo procesa determinadas definiciones de bloques, recetas, entidades, biomas, estructuras y recursos; las capacidades de items, UI, animaciones y sonidos requieren comprobar su integración concreta en el motor antes de prometer que alteran el juego. Consulta `docs/MF_MOD_FORMAT_V3.md` y las pruebas de runtime de la misma versión.

Si el paquete valida pero una función no aparece en el juego, eso es una brecha del runtime, no un error que deba ocultarse cambiando el JSON. Guarda el informe de validación y el registro de Minefade para diagnosticarla.
