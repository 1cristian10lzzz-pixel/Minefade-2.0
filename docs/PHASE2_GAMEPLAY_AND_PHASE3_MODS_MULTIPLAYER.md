# Minefade 2.0 — fases 2 y 3: mundo, supervivencia, mods y multijugador

## Objetivo y regla de compatibilidad

Este documento registra la implementación de las fases 2 y 3 sobre la línea 2.2.0 y la base de estabilidad de la fase 1.

La prioridad es conservar los mundos, los identificadores históricos de bloques, las ABI del núcleo Rust y los paquetes MFMod v1. Los sistemas nuevos se añaden alrededor de esos contratos. No se migra automáticamente ni se sobrescribe un mundo cuando su conjunto de mods no coincide.

## Fase 2 — mundo y jugabilidad

### Ya implementado en esta revisión

- **Vida y hambre de supervivencia:** el motor mantiene vida y comida en un rango de 0 a 20. El modo creativo no agota comida ni recibe daño por el ciclo de supervivencia.
- **Gasto de comida:** el movimiento consume agotamiento; el agotamiento se convierte de forma limitada en puntos de hambre.
- **Regeneración:** con la barra de comida alta, la vida regenera por intervalos y consume comida.
- **Inanición:** con hambre a cero, se aplica daño periódico hasta que el jugador coma o muera.
- **Daño por caída:** se detecta una nueva toma de suelo y se calcula daño a partir de la velocidad vertical previa al aterrizaje. No se calcula daño cuando el jugador simplemente sigue en el suelo.
- **Daño de enemigos cercanos:** las entidades hostiles existentes (kinds 4 y 5) hacen daño por contacto con enfriamiento, evitando una pérdida de vida por cada frame.
- **Combate cuerpo a cuerpo:** botón de ataque, alcance limitado y cono frontal; solo se dañan las entidades hostiles. Puños, espada, hacha y pico usan daños distintos. Los enemigos llevan salud en tiempo de ejecución y desaparecen al llegar a cero.
- **Comer desde el inventario:** el botón COMER consume una unidad seleccionada de zanahorias o patatas y restaura comida. No consume el objeto si la acción no es válida o la barra ya está llena.
- **Durabilidad de herramientas y armas:** madera, piedra, cobre, hierro, oro, diamante y esmeralda tienen valores de durabilidad distintos. Minar y golpear con una herramienta la desgasta; al llegar a cero desaparece del slot. El intercambio de objetos entre casillas mueve también su desgaste.
- **HUD de durabilidad:** la barra del hotbar y las filas del inventario muestran el porcentaje restante; el objeto seleccionado muestra el valor numérico.
- **Guardado de durabilidad:** el array por slot se escribe en el sidecar .durability con magic y versión, y se valida al cargar. Los mundos anteriores sin ese sidecar consideran las herramientas intactas. El archivo MFVOX no se modifica.
- **HUD de supervivencia:** muestra vida y comida junto con las métricas de rendimiento.
- **Reaparición:** al llegar a cero de vida se intenta resolver una posición segura, se restaura una cantidad inicial de vida y comida y se conserva el inventario.
- **Guardado de supervivencia sin migrar el mundo:** los valores de vida y comida se escriben en el sidecar `.survival` con magic y versión, validación de tamaño/valores y sustitución temporal. Los archivos MFVOX001/002/003 mantienen su estructura histórica.

### Sistemas que ya existían y se conservan

- Modos supervivencia, creativo y aventura.
- Inventario de 36 espacios, barra rápida de 9 y 4 huecos de armadura.
- Recetas actuales, creación de herramientas y equipamiento, cofre inicial y objetos recogibles.
- Fauna inicial, entidades pasivas/hostiles básicas, comportamiento de huida y persecución.
- Biomas, ríos, cuevas, vegetación, agua de nivel estático y ruinas deterministas actuales.
- Minería, colocación de bloques, comandos, personalización del avatar, vista en primera/tercera persona y shaders de parámetros existentes.

### Pendiente para cerrar la fase 2 al nivel de un juego completo

1. **Alimentos completos:** cocinar, carne, pan, pescado, cultivos con estados de crecimiento completos, pociones y efectos temporales. En esta revisión solo se habilitan zanahorias y patatas que ya existen en el catálogo.
2. **Durabilidad de armaduras y reparación:** la durabilidad de herramientas ya está implementada y guardada; falta desgaste por daño recibido en cada pieza de armadura, reducción de protección basada en daño/material, reparación en mesa y recuperación de herramientas encantadas.
3. **Loot y economía de entidades:** tablas de drops por entidad, experiencia, objetos de cadáver, domesticación y reproducción. El ataque implementado retira el enemigo al derrotarlo, pero todavía no crea una tabla de botín.
4. **Combate completo:** ataques enemigos animados, proyectiles, retroceso, armaduras con absorción específica por material, invulnerabilidad temporal y estados alterados.
5. **IA ampliada:** navegación, búsqueda de ruta con obstáculos, memoria de objetivos, grupos, horarios, reproducción, monturas y animaciones completas para cada especie.
6. **Mundo:** nuevas estructuras y mazmorras conectadas a biomas, aldeas, minas, templos, dimensiones y puntos de interés más extensos. Las ruinas actuales no equivalen a un generador de estructuras completo.
7. **Clima y líquidos:** lluvia visible con partículas, acumulación/evaporación si procede, nieve, tormentas, ciclos de clima y simulación de flujo de fluidos. El agua actual es bloque fluido de nivel estático, no una simulación dinámica.
8. **Pruebas de jugabilidad:** equilibrio de daño/hambre, guardado/carga, muerte/reaparición, combate, inventario táctil, FPS y temperatura en móviles reales.

## Fase 3 — mods y multijugador

### Formato MFMod v2 incorporado

Se añade el contenedor ZIP de datos `.mfmod2`, manteniendo el formato de texto `.mfmod` v1.

Manifiesto v2 requerido:

- `format`: 2.
- `id`: identificador estable en minúsculas.
- `name`: nombre visible.
- `version`: versión semántica del paquete.
- `engine_min` y `engine_max`: rango semántico de compatibilidad.
- `entry`: actualmente debe ser `data/gameplay.mfmod`.
- `sha256`: SHA-256 del archivo de ajustes.

Entradas permitidas del ZIP:

- `manifest.json`
- `data/` (directorio opcional)
- `data/gameplay.mfmod`

No se admiten rutas absolutas, traversal, separadores de Windows, entradas repetidas, archivos desconocidos, scripts, DEX/JAR, bibliotecas nativas ni recursos arbitrarios. Se limitan entradas y tamaño expandido. La importación verifica UTF-8, JSON, versión del motor, SHA-256, ID/nombre y el parser MFMod v1. El paquete se escribe en una carpeta temporal y se mueve con rename; se instala desactivado.

El motor nativo conserva los archivos v1 planos y también descubre únicamente el payload `gameplay.mfmod` dentro de una carpeta de paquete que tenga `manifest.json`. El parser de ajustes continúa aplicando la whitelist y los rangos existentes.

### Herramientas y compatibilidad

- `tools/mfmod2.py pack`: empaqueta un archivo MFMod v1 desactivado en el nuevo contenedor.
- `tools/mfmod2.py validate`: verifica ZIP, rutas, campos, rango de motor y hash.
- El administrador de mods lista el payload instalado del paquete y permite activar/desactivar su archivo de ajustes.
- Al activar/desactivar un payload MFMod v2 se vuelve a calcular el SHA-256 del manifiesto.
- Al enumerar mods instalados se vuelve a validar el manifiesto, el rango de Minefade y el SHA-256 del payload antes de mostrar el paquete como válido.
- Cada mundo guarda un sidecar `.mods` con la huella SHA-256 del conjunto de mods activos. En una discrepancia se avisa y se conserva la huella anterior; no se reescribe silenciosamente.

### LAN — protocolo 3

- La publicación NSD anuncia el protocolo y la huella SHA-256 de los mods activos.
- El descubrimiento comprueba la versión del protocolo y lee la huella del anuncio.
- HELLO incluye protocolo, huella de contenido y nombre.
- El host rechaza clientes que no tengan exactamente la misma huella.
- WELCOME devuelve la huella del host y el cliente la vuelve a comprobar.
- La búsqueda filtra partidas cuyo contenido no coincide; el ingreso vuelve a validar.
- Si no puede calcularse una huella local válida, la conexión falla cerrada en lugar de fingir que el conjunto está vacío.
- La búsqueda, el ingreso y el hosting usan la misma huella calculada por ModManager.

Esto evita iniciar una sesión con distintas versiones de mods de configuración. No convierte todavía la LAN en un servidor autoritativo completo.

### Pendiente para cerrar la fase 3 al nivel de un sistema de mods/multijugador completo

1. **Registries dinámicos:** bloques, materiales, objetos, herramientas, armaduras, recetas, loot, entidades, modelos, atributos, biomas, estructuras, sonidos y partículas. El payload actual solo aplica los parámetros permitidos por MFMod v1.
2. **Recursos visuales/sonoros:** texturas, atlas, modelos MAES, animaciones, audio y UI por namespace, con manifiesto de recursos y carga diferida segura.
3. **Dependencias y conflictos:** resolución de dependencias, versiones, incompatibilidades, orden de carga, namespaces y permisos/capacidades por mod.
4. **Eventos y scripting:** bus de eventos versionado y acotado. Si se incorpora scripting, deberá aislar Lua con IO/OS/package/debug, red, JNI y acceso directo a archivos bloqueados; límite de instrucciones y memoria por mod. Nunca cargar código nativo o DEX/JAR desde mods.
5. **Creador dentro del juego:** editor de configuración y recursos, plantillas, previsualización, validador, información de permisos, dependencias y exportador .mfmod2. La revisión actual aporta el formato y las herramientas CLI; no un editor completo.
6. **Mundo autoritativo LAN:** sincronización inicial de bloques/chunks, seed y reglas del mundo, entidades, salud, inventario, equipo, drops, clima, hora y cambios incrementales; autoridad del host, límites de paquetes, validación y reconciliación.
7. **Persistencia LAN:** guardado del mundo del anfitrión, recuperación tras desconexión, reconexión, control de versiones y tratamiento de desconexiones durante escritura.
8. **Pruebas entre dispositivos:** al menos dos teléfonos en la misma Wi-Fi, mods iguales/distintos, rechazo de paquetes incompatibles, latencia, pérdida de señal y cierre/reinicio. Esta revisión no ha sido probada físicamente entre dos Android.

## Criterios de aceptación para la compilación de las fases 2 y 3

- Python: todas las pruebas antiguas y nuevas de supervivencia, v2, integridad del ZIP y protocolo.
- Rust y C++: regresiones de mundo, inventario, combate, serialización y compatibilidad histórica.
- Android: compilación ARM64 y ARMv7, verificación de la firma y SHA-256 del APK.
- Prueba manual real: abrir mundo antiguo, abrir mundo nuevo, comer, perder vida, morir/reaparecer, guardar/cargar, importar un v1 y un v2, activar/desactivar mods, comprobar huella y rechazar sesión LAN con mods distintos.
- La compilación CI no sustituye las pruebas de pantalla, controles, GPU ni dos teléfonos reales.

## Regla de alcance

La base de las fases 2 y 3 queda ampliada con supervivencia, combate inicial, paquetes de datos v2 y negociación LAN compatible por huella. No se debe marcar como terminado el juego completo, el editor de mods, los registries de contenido, el simulador de clima/fluidos ni el multijugador con sincronización integral hasta implementar y probar los apartados pendientes de este documento.


---

## Actual implementation update — branch minefade-phase1-mfmod-v1-complete (3 December 2026)

This section supersedes older format descriptions above where they conflict with the canonical MFMod v1 implementation.

### Fase 1 — integración y seguridad verificadas por código

- El ZIP canónico MFMod v1 se valida e instala mediante Rust con extracción a staging y rename atómico.
- El puente Android usa SAF/JNI para importar; el administrador conserva adaptadores de migración para formatos históricos.
- Rust resuelve dependencias SemVer, conflictos, ciclos y orden determinista.
- Rust valida namespaces, referencias y límites de bloques, objetos, recetas, entidades, biomas y estructuras.
- El runtime nativo carga registros de contenido, y el mundo conserva una huella de mods para evitar abrir silenciosamente una partida con otro conjunto.
- **Nueva corrección de integridad:** antes de activar un MFMod v1 instalado, Rust vuelve a recorrer el directorio, rechaza symlinks/archivos no declarados, verifica el índice exacto y recalcula tamaño y SHA-256 de cada recurso. Solo se excluyen del índice manifest.json y el marcador .enabled.
- El formato canónico de los registros runtime es JSON plano: data/blocks.json, items.json, recipes.json, entities.json, biomes.json, structures.json y events.json. El esquema por carpetas (un archivo por definición) aún no tiene agregador y no debe anunciarse como soportado.

**Pendiente Fase 1:** probar importación SAF en Android físico, probar abrir/guardar/reabrir mundos con mods y sin mods, completar el agregador de carpetas si se mantiene ese formato, validar el lockfile/fingerprint en escenarios de actualización y diagnosticar el cierre del proceso Android observado en el smoke test. La compilación debug se instaló en el emulador, pero el proceso no seguía vivo a los 20 segundos; el workflow ahora conserva logcat antes de fallar para obtener la causa real.

### Fase 2 — estado real del mundo y renderer

- El muestreador de terreno, generación de voxels, vegetación y colocación de estructuras ya usan funciones Rust con fallback C++.
- El mesher greedy Rust está conectado al camino de producción para cubos opacos completos; C++ mantiene la geometría parcial, transparente y el fallback.
- Las mallas se construyen a partir de snapshots y se validan con revisiones antes de publicarse. La subida GLES tiene presupuestos por bytes/tiempo y buffers dinámicos por chunk.
- Ya existen supervivencia básica, hambre, regeneración, inanición, daño por caída, combate cuerpo a cuerpo inicial, durabilidad de herramientas y guardado sidecar.
- **Nueva corrección del scheduler:** las solicitudes repetidas del mismo centro/radio no incrementan el epoch ni invalidan los workers en curso, evitando duplicar chunks en cola cada frame. Se añadió una prueba nativa para el mismo intervalo de streaming.

**Pendiente Fase 2:** sustituir std::async por un pool persistente real con prioridades por distancia/edición; seccionar mallas en 16×16×16; cancelar por revisión de mundo/chunk/vecinos; añadir persistencia y evicción segura de chunks sin perder ediciones; medir coste CPU/RAM/GPU y estabilidad térmica en Mali/Adreno; probar caras en seis direcciones, esquinas, bordes, transparencias y ediciones repetidas; completar durabilidad de armaduras, cocina/alimentos, loot/XP, proyectiles/retroceso, IA/pathfinding, clima y fluidos dinámicos. El renderer no se declara libre de caras fantasma hasta ejecutar las pruebas de geometría y dispositivo.

### Fase 3 — API de mods y multijugador

- El MFMod v1 ya instala y registra bloques, objetos, recetas, biomas, estructuras, entidades y recursos soportados por el runtime; RmlUi dispone de raíces de recursos limitadas y apertura de documentos de mods.
- Se añadió una primera API declarativa segura de eventos: data/events.json + capability events. El evento block.break puede ejecutar acciones drop_item con referencias namespaced, cantidades acotadas y probabilidad determinista. Rust valida el esquema y C++ vuelve a validar antes de registrarlo.
- No se permite que un paquete ejecute código nativo, DEX/JAR, WASM, scripts, JNI, filesystem, red o GLES.
- LAN mantiene descubrimiento/negociación TCP y comparación de huella de mods, además de validación/interpolación Rust de estados remotos y validación de cambios de bloques.

**Pendiente Fase 3:** ampliar el bus con eventos de colocación, uso, daño, muerte, tick, mundo, inventario y UI; añadir acciones declarativas seguras para recetas, loot, atributos, mensajes, sonidos, estados y progresión; integrar loot/progression y tablas de drops por entidad; completar modelos/rigs/animaciones y AI moddeables; activar sobrescritura UI por namespace con acciones de UI en allowlist y fallback; agregar editor visual de mods con preview/validación/exportación; completar API de contenido por carpetas; y sincronizar por LAN el estado inicial de chunks, bloques, entidades, salud, inventario, equipo, drops, hora/clima, cambios incrementales, autoridad del host, reconexión y persistencia. No se debe añadir Lua hasta que el bus y los límites de recursos estén estables; si se añade, debe ir aislado y con cuotas de instrucciones/memoria.

### Límite de validación de esta revisión

Las pruebas unitarias Python/Rust/C++ pueden verificar contratos y lógica, pero no sustituyen la instalación real en el teléfono del usuario ni una sesión LAN entre dos móviles. El último smoke test Android instaló el APK, inició MainActivity y detectó que el proceso había terminado antes del chequeo de vida; no se declara arranque correcto. El workflow se ha cambiado para adjuntar logcat incluso si falla el proceso.
