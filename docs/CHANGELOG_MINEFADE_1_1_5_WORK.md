# Registro de cambios de Minefade 1.1.5 — sustitución de recursos

## 2026-12-12 — Revisión del enfoque y corrección de pruebas

Rama: release/1.1.5-repository-refresh

### Cambios exactos
- tests/emulator_world_entry_smoke.py: corregido el patrón regex que extrae las cuatro coordenadas de los límites de ventana Android. El patrón doblemente escapado impedía leer los bounds y provocaba el fallo del test de pausa.
- tools/mfbrarchive.py y tests/test_mfbrarchive.py: eliminados. Eran utilidades de análisis de contenedores y no forman parte del producto solicitado; Minefade no debe ofrecer un importador de Action Stuff.
- docs/ESTUDIO_MINEFADE_1_1_5_ACTION_STUFF_1_13.md: añadido estudio del inventario de ambos proyectos, brechas de compatibilidad, mapa de sustitución y diagnóstico del flujo de entrada a mundo.
- docs/ACTION_STUFF_1_13_COMPATIBILITY.md: sustituido el documento anterior por una nota que deja claro que el objetivo es sustituir recursos internos del juego, no importar packs.

### Evidencia de pruebas
- Workflow #621: 319 pruebas Python aprobadas, 1 fallida por el regex de bounds; las fases Rust/C++ y APK quedaron omitidas porque el paso Python falló.
- El error del regex está corregido en el código, pero queda pendiente que un nuevo workflow lo valide.
- No hay APK nuevo verificado en esta actualización.

### Próxima verificación
- Confirmar que la suite Python completa pasa.
- Ejecutar tests Rust/C++.
- Construir e instalar el APK de smoke test.
- Probar creación de mundo, entrada, pausa/reanudación, salida y reentrada en el mundo guardado.


## 2026-12-12 — Prevención de regresión del arranque nativo

### Cambios exactos
- tests/test_native_startup_regressions.py: añadido test que verifica que el log de inicialización de RmlUi no contiene un marcador de formato sin argumento.
- docs/ESTUDIO_MINEFADE_1_1_5_ACTION_STUFF_1_13.md: añadida evidencia de los workflows históricos #615: el motor alcanzó WORLD_ENTRY_READY; el fallo ocurrió después en la interacción del botón de pausa.

### Evidencia
El defecto de formato de log se corrigió en el commit 004ca5685899eb9b4b0b94eff56b45f4820c755e. El workflow #615 registró subida de malla inicial, World ready y WORLD_ENTRY_READY. No se considera todavía validada la reentrada a mundos guardados.


## 2026-12-12 — Selección de fuente de recursos

- docs/ESTUDIO_MINEFADE_1_1_5_ACTION_STUFF_1_13.md: fijado SP2 Full Experience como fuente principal de sustitución; SP1 queda como referencia comparativa y SP0 como variante auxiliar. Se documentó que se integrarán todas las categorías compatibles, resolviendo referencias y evitando recursos huérfanos/duplicados.


## 2026-12-12 — Ajuste de la prueba preventiva de RmlUi

- tests/test_native_startup_regressions.py: corregida la comprobación para aceptar que la llamada C++ esté partida en varias líneas. La versión anterior del test exigía una sola línea y generó un falso negativo; no era un fallo del código RmlUi.
- Se usa una expresión regular con espacios/saltos de línea permitidos y se mantiene la comprobación contra el marcador extra.


## 2026-12-12 — Fase 2: integración con el gestor de mods existente

### Cambios exactos
- app/src/main/java/com/minefade/nativeengine/SoundEffects.java: corregida la detección de mods activos para que lea el marcador `.enabled` en la raíz del paquete, que es el estado autoritativo que ya utilizan ModManager y el registro nativo. Se mantiene la lectura de `data/gameplay.mfmod` únicamente como compatibilidad con paquetes planos antiguos.
- Se añade comprobación de ruta canónica y tamaño acotado del marcador; un marcador inválido o manipulado desactiva el override de sonido en lugar de cargarlo.
- tests/test_mod_audio_enablement.py: añadida prueba preventiva para impedir que los sonidos de mods vuelvan a depender del antiguo campo `enabled` en gameplay.mfmod.

### Alcance y compatibilidad
- No se crea otro gestor ni un formato nuevo. Se conserva MFMod v1 como formato actual y se mantiene la compatibilidad de importación con los paquetes heredados.
- Esta corrección hace que los overrides WAV/OGG ya admitidos por el gestor se activen y desactiven siguiendo el mismo estado que el motor y la interfaz.

### Verificación pendiente
- Ejecutar la suite Python/Rust/C++ y compilar el APK.
- Probar en Android la activación, desactivación y recarga de sonidos de un paquete MFMod instalado.
- La corrección no se declara terminada hasta que el workflow confirme los pasos anteriores.


## 2026-12-12 — Fase 2: compatibilidad de modelos MFMod sin textura externa

### Cambios exactos
- app/src/main/cpp/engine/Engine.cpp: el cargador de entidades de mods ya no descarta modelos solo porque `texturePath` esté vacío. Se sigue exigiendo un modelo `.mfmodel` y se mantienen las comprobaciones de ruta canónica, tamaño y validación del modelo.
- Se aprovecha el fallback que ya existe en EntityVisualSystem: cuando no hay textura externa, el renderer utiliza los colores por cara almacenados en MFModel v1. No se introduce un formato nuevo.
- tests/test_mod_entity_texture_fallback.py: prueba preventiva de la carga sin textura y del fallback por colores de cara.

### Compatibilidad
- Los paquetes MFMod existentes que incluyen textura conservan su ruta de carga actual.
- Los paquetes que declaran una entidad con modelo y sin textura dejan de ser ignorados; sus colores por cara se muestran mediante el renderer existente.

### Verificación pendiente
- Ejecutar las pruebas Python/Rust/C++ y la compilación Android.
- Validar visualmente una entidad MFMod sin textura en Android; no se considera validación visual completada por una prueba estática.


## 2026-12-12 — Fase 2: adaptación de animaciones y geometría Bedrock al MFModel existente

### Cambios exactos
- tools/mfmodelc.py:
  - convierte canales Bedrock con expresiones numéricas limitadas (`q.anim_time`, `Math.sin/cos/tan/abs/sqrt` y operaciones aritméticas) en keyframes deterministas a un máximo de 30 muestras por segundo;
  - no evalúa Python, JavaScript, consultas de entidad ni código arbitrario; las expresiones no compatibles se rechazan;
  - admite keyframes `pre/post`, interpolación `linear`, `step` y muestreo de `catmullrom`;
  - convierte la UV de cubo Bedrock `[u,v]` en su red correcta de seis caras, en lugar de reutilizar un cuadrado para todas las caras.
- tests/test_mfmodelc_animation_compat.py: añadidas pruebas para expresiones, rechazo de código, pre/post, Catmull-Rom, step y UV de seis caras.

### Relación con Action Stuff 1.13
- Estas mejoras cubren estructuras observadas en sus geometrías y animaciones (UV de cubo, expresiones trigonométricas y keyframes Catmull-Rom) y generan el formato binario MFModel v1 que el renderer actual ya entiende.
- El conversor sigue siendo una herramienta de compilación de recursos; no crea un importador de mods ni modifica el formato MFMod.
- No se copian texturas, modelos ni sonidos protegidos del pack al repositorio público. La sustitución final de recursos integrados requiere una base de redistribución autorizada y una compilación privada con los archivos fuente permitidos.

### Verificación pendiente
- La compilación del APK y las pruebas completas deben validar estos cambios antes de distribuirlos.
- No se considera completada la conversión del modelo/animaciones de oveja del pack hasta resolver las referencias de huesos/controladores y comprobar el resultado visual en Android.


## 2026-12-12 — Fase 2: texturas reales para el compilador MFModel

- `tools/mfmodelc.py` incorpora `--texture-image` para decodificar texturas PNG/TGA proporcionadas por el usuario directamente a RGBA, conservando dimensiones y transparencia. El modo de paleta determinista existente sigue siendo el predeterminado.
- La lectura de imagen está limitada a 1024×1024 y falla de forma explícita si falta Pillow, si el archivo no se puede decodificar o si las dimensiones no son válidas.
- Esto permite compilar una geometría Bedrock con su textura real hacia el recurso binario MFModel v1 ya utilizado por Minefade, sin añadir un importador al juego ni cambiar MFMod.
- Pendiente: validar una conversión completa del modelo Action Stuff seleccionado, incluidos sus huesos, clips compatibles y resultado visual. Los recursos del tercero no se incorporan al repositorio público.


## 2026-12-12 — Fase 2: renderizado de texturas de entidades MFMod

- Corregido un segundo fallo en EntityVisualSystem: el renderer cargaba el tile de textura de la entidad, pero siempre enviaba `modelTextureAvailable=false`, por lo que ignoraba la textura y usaba únicamente los colores por cara.
- EntityVisualSystem ahora conserva si cada entidad declara textura, y selecciona el muestreo del atlas cuando existe; si no existe, mantiene el fallback de colores por cara MFModel v1.
- Se limpia el estado adicional al descargar los modelos y se añade una prueba preventiva para ambos caminos.
- Esto hace que las texturas RGBA/PNG/TGA convertidas a atlas puedan verse en modelos de mods; no cambia MFMod ni el formato binario.
