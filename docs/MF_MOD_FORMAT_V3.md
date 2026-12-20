# MFMod v3 — Minefade 1.1.5

## Compatibilidad

El generador `tools/mfmod3.py` usa Minefade **1.1.5** como versión de motor predeterminada. Un paquete creado para esta versión declara, por defecto, `engine_min: 1.1.5` y `engine_max: 1.1.99`. El importador Android y el verificador nativo comparan ese rango con la versión real de la aplicación.

El paquete es un ZIP con extensión `.mfmod3`. No ejecuta código nativo, Java, DEX, JAR, Lua ni scripts externos.

## Estructura

```text
manifest.json
data/
  gameplay.mfmod
  blocks.json       # opcional
  items.json        # opcional
  recipes.json      # opcional
  entities.json     # opcional
  biomes.json       # opcional
  structures.json   # opcional
  ui.json           # opcional
  sounds.json       # opcional
assets/
  textures/
  models/
  sounds/
  ui/
    menu_principal.rml
    menu_principal.rcss
```

### Interfaces RML/RCSS de mods

- Las interfaces se descubren en `assets/ui/` de cada paquete MFMod v3 habilitado.
- Se admiten documentos `.rml` y hojas de estilo `.rcss`; las referencias relativas se resuelven dentro de la carpeta de interfaz del mismo paquete.
- El documento debe incluir un botón con `id="minefade-close"` para cerrar la pantalla y regresar al HUD.
- Las interfaces se abren desde **Pausa → Interfaces de mods**. Los paquetes desactivados no se muestran.
- La primera integración no ejecuta JavaScript, Lua ni scripts del mod. Los iconos propios deben ser archivos RGBA sin comprimir de 16×16 píxeles (1024 bytes), referenciados con `<img src="minefade://mod/assets/ui/icono.rgba">` o una ruta relativa. También se admiten iconos de bloques con `minefade://block/ID`. PNG/WebP todavía no se decodifican dentro de RML.
- Cada documento está limitado a 512 KiB y solo puede leer recursos RML/RCSS, fuentes y texturas RGBA dentro de la raíz de su propio paquete activo. Las fuentes están limitadas a 8 MiB y cada textura RGBA a 1024 bytes.

Ejemplo mínimo de `assets/ui/menu.rml`:

```xml
<rml>
  <head>
    <link type="text/rcss" href="menu.rcss"/>
  </head>
  <body>
    <div class="menu">
      <h1>Mi interfaz de mod</h1>
      <img src="minefade://mod/assets/ui/icono.rgba"/>
      <button id="minefade-close">Cerrar</button>
    </div>
  </body>
</rml>
```

Los recursos referenciados deben existir dentro del mismo paquete. El manifiesto registra el tamaño y SHA-256 de cada archivo. La importación limita el número de entradas, el tamaño comprimido/expandido, las rutas y los tipos de recurso; el paquete se instala desactivado.

## Reglas importantes

- Los IDs de contenido nuevo deben usar el namespace del mod, por ejemplo `aventura:block_basalt`.
- Las referencias a contenido pueden apuntar al propio mod, `minecraft:` o `minefade:`.
- Las texturas RGBA usadas por el atlas de bloques, iconos y texturas de entidades deben ser 16×16 píxeles (1024 bytes).
- Las tablas de drops admiten de uno a cuatro resultados, con cantidad mínima/máxima y probabilidad entre 0 y 1.
- Las recetas admiten hasta nueve ingredientes y estaciones declaradas por el formato.
- Los módulos opcionales pueden omitirse. Si un archivo JSON opcional existe, debe ser JSON válido y tener la estructura esperada; un archivo corrupto no se ignora.
- Las partidas antiguas y los archivos MFMod v1/v2 siguen usando sus rutas de compatibilidad; esta actualización no los convierte automáticamente.

## Crear y validar

Desde la raíz del repositorio:

```bash
python3 tools/mfmod3.py create RUTA_DEL_MOD salida.mfmod3 --engine-min 1.1.5 --engine-max 1.1.99
python3 tools/mfmod3.py validate salida.mfmod3
python3 -m pytest -q tests/test_mfmod3.py
```

El formato v3 permite describir contenido y recursos, pero una capacidad declarada en el manifiesto no debe considerarse activa en el juego hasta que exista integración runtime y pruebas para esa función. En particular, el paquete no habilita scripts arbitrarios ni reemplaza automáticamente las pantallas base.
