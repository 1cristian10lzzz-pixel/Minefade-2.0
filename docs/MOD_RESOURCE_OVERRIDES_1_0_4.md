# MFMod v3 — reemplazo de recursos originales

Los mods activos pueden añadir contenido y, con la capacidad `resource_overrides`, sustituir recursos concretos del juego. El sistema no modifica los archivos base: vuelve a construir el atlas desde los píxeles originales al cargar/desactivar los paquetes, de modo que quitar el mod restaura las texturas vanilla.

## Texturas e iconos

Añade `data/overrides.json` al paquete y declara la capacidad `resource_overrides` en el manifiesto:

```json
[
  {
    "type": "block_texture",
    "target": "minecraft:stone",
    "face": "all",
    "path": "assets/textures/stone.rgba"
  },
  {
    "type": "item_icon",
    "target": "minecraft:diamond",
    "path": "assets/icons/diamond.rgba"
  }
]
```

- `block_texture`: admite `face=all|top|side|bottom`.
- `item_icon`: sustituye el tile del icono registrado.
- Cada textura debe ser RGBA 16×16 (1024 bytes).
- El objetivo debe existir; las rutas deben estar declaradas en los recursos del paquete y no pueden escapar de su carpeta.
- El orden de carga determinista define qué mod prevalece si dos paquetes reemplazan el mismo objetivo. Desactivar ambos devuelve los píxeles originales.

Rust valida tipos, targets, rutas declaradas y duplicados; Java exige la capacidad declarada; C++ aplica el cambio sobre el atlas activo.

## Sonidos

Se conserva el mecanismo existente `data/sounds.json`, que permite sustituir eventos soportados con WAV/OGG acotados bajo `assets/`. Ahora también admite el evento `thunder`, para que los mods puedan aportar el sonido de tormenta. Los eventos desconocidos y archivos fuera de los límites se ignoran.

## Interfaz

Un paquete activo puede aportar `assets/ui/hud_override.rml` para reemplazar el HUD completo. El documento debe conservar los IDs funcionales esenciales `quickbar`, `inventory-panel` y `pause-panel`. Si el archivo no carga o carece de esos controles, Minefade conserva su HUD original. Los demás documentos RML siguen pudiéndose abrir como pantallas adicionales desde el menú de pausa.

## Límites

Los mods siguen siendo paquetes de datos. No se permite ejecutar Java, DEX, JAR, scripts, bibliotecas nativas ni código arbitrario. El reemplazo de sonido e interfaz está confinado a los recursos del paquete.
