# Auditoría técnica integral de Minefade 1.1.5

**Repositorio:** 1cristian10lzzz-pixel/Minefade-1.0  
**Línea de versión:** Minefade 1.1.5, versionCode 54  
**Rama examinada:** work/1.1.5-phase1-2-renderer, reconciliada con release/1.1.5-repository-refresh  
**Alcance:** inspección de fuentes C++/Rust/Java, UI RmlUi y fallback Android, formato de mundo, pruebas automatizadas, documentación histórica y flujos CI.

> Esta auditoría distingue implementación en código de validación real. Un test de texto/contrato o una compilación no demuestra por sí solos que una función se vea o se comporte correctamente en un teléfono físico.

## 1. Arquitectura existente que se debe conservar

- Android usa Java/Kotlin como anfitrión de Activity, ciclo de vida, permisos, ventanas, entrada y JNI. El motor de juego es principalmente C++20/OpenGL ES 3 y un núcleo Rust conectado por ABI C. No es una conversión completa de todo Android a Rust; no conviene eliminar el puente Android que el sistema operativo necesita.
- El mundo es voxel y se divide en chunks. Ya existen generación determinista, trabajadores acotados, snapshots, revisiones, invalidación de mallas, greedy meshing opaco, geometría transparente, frustum culling, caché de mallas y niveles LOD.
- OpenGL ES y los recursos GPU se administran desde el hilo gráfico. Los trabajadores de CPU no deben invocar OpenGL.
- La persistencia principal usa MFVOX004 y conserva lectura de MFVOX001, MFVOX002 y MFVOX003. Sidecars versionados guardan sistemas añadidos sin reinterpretar el formato histórico.
- Hay registro de bloques/objetos, atlas generado, recursos de entidades, animaciones, RmlUi, HUD alternativo Android, mundos separados, inventario, recetas, audio, mods y LAN.

## 2. Inventario por estado

### Android, controles, HUD y menús

**Implementado y cubierto por pruebas de código**
- Un solo esquema de control D-pad; el selector antiguo de modos de control queda como compatibilidad y no cambia el esquema activo.
- Captura de punteros táctiles, movimiento de cámara con otro dedo, liberación de todos los IDs al recibir ACTION_CANCEL y propiedad del ratón virtual de RmlUi para que un dedo secundario no suelte el botón de otro.
- Controles para movimiento, salto, agacharse, inventario, chat, perspectiva, pausa y barra rápida; romper/colocar/usar/atacar se resuelve en el flujo de interacción con el mundo y el objetivo apuntado, no todos mediante botones independientes.
- HUD RmlUi y una ruta de recuperación Android cuando RmlUi no puede inicializarse.
- Personalizador de seis grupos del HUD, con posiciones guardadas en SharedPreferences.
- Creación/selección de mundos, pausa, chat, inventario, fabricación y ajustes rápidos.
- El HUD registra FPS, barras de vida/comida/XP, barra rápida e información del minimapa.

**Parcial o pendiente**
- El HUD principal y el fallback no tienen una matriz de pruebas visuales/táctiles equivalente en todos los tamaños, notch/insets, tabletas, rotación y modo zurdo.
- Los símbolos de los controles se han homogeneizado como glifos de fuente vectorial en esta rama; deben verificarse tipografía, legibilidad y disponibilidad de glifos en dispositivos Android reales.
- El mapa de 64×64 aumenta el número de celdas DOM. Hay caché e invalidación, pero falta medir el coste real en móviles lentos y valorar renderizarlo como textura si el coste de RmlUi es excesivo.
- El botón de ataque no es independiente: se usa el toque de objetivo/mundo. Minar, colocar y usar dependen del gesto y del estado del objeto seleccionado. Deben probarse explícitamente los gestos de toque, pulsación larga, arrastre y multitáctil.
- La personalización del HUD agrupa controles; no permite todavía mover cada botón individualmente.
- CI usa emulador y pruebas de accesibilidad/jerarquía, pero no certifica tacto físico, latencia, háptica ni todos los drivers.

### Minimap

**Implementado**
- Muestra terreno, agua, arena, nieve/hielo, roca, terreno húmedo, altura relativa, chunks desconocidos, coordenadas y ocho direcciones de orientación.
- Consulta altura/material/agua con una búsqueda de chunk por muestra.
- Cachea la geometría y evita reconstruirla si no cambió el terreno, la posición relevante o el rumbo.
- El panel ampliado usa una cobertura mayor y no repinta el minimapa oculto.
- Visibilidad, forma y posición se guardan en sidecar .hud, separado de MFVOX.
- En esta rama se corrigió la ventana de muestras a **exactamente 64×64 bloques**, con límites semiabiertos para no generar una fila/columna extra. El minimapa previo de la PR era 32×32.

**Pendiente**
- Pruebas de FPS/memoria y lectura visual con 4096 celdas en hardware real.
- Confirmar que la posición del minimapa nunca invade botones ni zona segura en todas las relaciones de aspecto.
- Decidir si el mapa debe conservar cobertura fija 64×64 o permitir escalas futuras sin cambiar el contrato de guardado.

### Pausa, mundos y guardado

**Implementado**
- Pausar y reanudar el motor en el hilo GL, con confirmación de resultado de guardado.
- Guardado MFVOX temporal y sustitución por rename; validación de tamaños, coordenadas, IDs y versiones al cargar.
- Compatibilidad de lectura de formatos MFVOX001–004.
- Migración del mundo antiguo con archivo temporal y conservación del origen hasta confirmar destino y metadatos.
- Protección contra guardar el mundo saliente sobre el archivo del mundo entrante durante un cambio de partida.
- Guardados separados de supervivencia, durabilidad, spawn, mods, IDs de mods, protección y HUD.
- En esta rama se añade fsync del archivo temporal antes del reemplazo y sincronización del directorio cuando el sistema la admite.
- Se añade aviso al volver a la app si Android no confirmó el guardado durante onPause.

**Parcial o pendiente**
- El método de pausa espera hasta cinco segundos por el hilo GL. Debe medirse con mundos grandes y evitar ANR sin dejar de proteger el guardado.
- Hay sidecars con distintas rutas de escritura; deben tener política uniforme de versión, integridad, fsync/rename, recuperación y tratamiento de error.
- Falta probar fallos inducidos: proceso terminado durante escritura, espacio insuficiente, archivo temporal truncado, sidecar corrupto, cambio rápido entre dos mundos y actualización sobre una instalación antigua.
- La carga completa del mundo aún puede mantener demasiados chunks en memoria. La expulsión regional no se debe activar antes de persistir cada chunk modificado.

### Motor, chunks y renderizador

**Implementado**
- Núcleo Rust conectado a C++; generación, culling, greedy meshing y validaciones tienen pruebas.
- Trabajos asíncronos usan snapshots/revisiones para evitar publicar algunas mallas obsoletas.
- La PR de fase 1–3 corrige un error de coordenada vertical al emitir vértices de mallas y añade pruebas de chunks vacíos, bloques elevados, cavidades y revisiones vecinas.
- Hay presupuestos para uploads GPU, colas de generación y mallas; se conservan mallas visibles si falla una actualización por capas.

**Parcial o pendiente**
- No existe aún un scheduler persistente de meshing completamente separado del ciclo actual de construcción, con cancelación/prioridad integral por cámara.
- La expulsión regional segura y el almacenamiento diferido de chunks no están cerrados. El límite actual de mundo/chunks y la carga en RAM limitan mundos grandes.
- El LOD lejano es una aproximación por altura/material y puede perder cuevas, túneles, voladizos y estructuras verticales.
- La transparencia tiene límites: ordenar por chunk no resuelve todos los triángulos que se cruzan dentro de un mismo chunk. Agua, hojas y vidrio requieren escenas de regresión.
- Falta certificación visual de EGL, FBO, atlas, shaders, pérdida de contexto, resize y GPU Mali/Adreno en dispositivos físicos.

### Terreno, biomas y contenido

**Implementado o en la PR pendiente de validación**
- Generación versionada y determinista.
- Biomas existentes, ríos, cuevas, vegetación y ruinas.
- La PR añade Redwood Forest, Autumn Forest y Alpine Grove, tres familias de madera, recetas, árboles y mejoras de hierba/hojas/flores.
- La PR conserva IDs anteriores 0–438, agrega bloques 439–486 y biomas 32–34; mundos antiguos conservan algoritmo de generación anterior.

**Pendiente**
- Integrar y validar la PR sin colisiones de IDs/recetas y sin perder contenido.
- Mejorar variedad y densidad de estructuras, transiciones de bioma, vegetación por clima/altura, ríos y generación en límites de chunks.
- Brotes con crecimiento persistente, tintes por bioma y pruebas visuales Android siguen pendientes.
- Un catálogo amplio no equivale a paridad completa: cada bloque necesita forma, colisión, drop, herramienta, sonido, luz, receta, transparencia y comportamiento comprobados.

### Jugador, inventario, entidades y combate

**Implementado**
- Jugador en primera/tercera persona, brazo de primera persona, objetos sostenidos y personalización básica.
- Inventario de 36 espacios, barra rápida de 9, cuatro espacios de armadura, movimiento/transferencia/división de pilas y recogida de objetos.
- Recetas, mesa de trabajo, horno y cortapiedras en recetas que lo requieren.
- Vida, hambre, regeneración, inanición, daño de caída, reaparición, XP y logros básicos.
- Durabilidad de herramientas y armas guardada en sidecar.
- Combate cuerpo a cuerpo inicial y criaturas pasivas/hostiles con IA sencilla.

**Pendiente**
- Durabilidad, protección y reparación de armaduras.
- Tablas de botín por entidad, experiencia/drop completo, cadáveres, domesticación, reproducción, monturas y jefes.
- IA con navegación, pathfinding, memoria, grupos, rutinas y límites por región.
- Combate con ataques enemigos animados, proyectiles, retroceso, invulnerabilidad y efectos.
- Animaciones completas sincronizadas para todos los estados; mejorar rig y pose de los objetos sostenidos.
- Físicas de objetos soltados con colisión/reposo/recogida y pruebas de no duplicación.

### Agua, fluidos, clima y natación

**Implementado**
- Agua y lava como bloques fluidos de nivel estático con shaders/efectos visuales.
- Algunas partículas y efectos ambientales.

**Pendiente**
- No existe todavía simulación física completa de flujo de líquidos.
- Transparencias intersectadas y ordenación de superficies requieren correcciones.
- Faltan natación, flotación, buceo, transiciones de entrada/salida, animaciones submarinas, corrientes y efectos completos.
- Falta cerrar clima, lluvia, nieve, tormentas, acumulación y ciclos ambientales.

### Mods, LAN y progreso

**Implementado**
- MFMod v1 es el runtime canónico; formatos v2/v3 sirven como paquetes/importadores de compatibilidad.
- Validación Rust de ZIP, rutas, symlinks, hashes, manifiestos, dependencias, conflictos, orden topológico y contenido namespaced.
- Se bloquea ejecución arbitraria de DEX/JAR, bibliotecas nativas y scripts no confiables.
- LAN con descubrimiento NSD/TCP, negociación de protocolo y huella de mods, chat y controles de permisos.
- Logros básicos y XP.

**Pendiente**
- Registry dinámico universal de bloques, objetos, materiales, recetas, loot, entidades, atributos, biomas, estructuras, sonidos y partículas.
- Eventos/lifecycle de mods más completos y seguros, capacidades por lado, diagnósticos de dependencias y rollback transaccional.
- LAN aún no es servidor autoritativo completo con replicación de chunks, inventario, entidades, clima, persistencia y reconexión robusta.
- Logros, estadísticas, desafíos y progreso necesitan catálogo completo y búsqueda.

## 3. Cambios de Fase 1 ya aplicados en esta rama

1. El minimapa pasa a 64×64 muestras exactas; se corrigió el error de límites que podía generar 33×33 cuando se declaraban 32×32.
2. El tamaño visual de cada celda se ajusta para encajar la cuadrícula de 64×64 en el panel compacto.
3. Los controles principales y el fallback Android sustituyen letras/texto por glifos de símbolo: flechas, chat, inventario, perspectiva y pausa. Se conservan descripciones accesibles.
4. El guardado MFVOX sincroniza el archivo temporal con fsync antes del rename y sincroniza el directorio cuando es posible.
5. El ciclo onPause deja de ignorar silenciosamente un fallo de guardado; informa al volver a la app.
6. Se añaden regresiones para tamaño exacto del mapa, glifos, sincronización del guardado y notificación de error.

**Estado de validación:** cambios de código publicados en la rama de trabajo; CI y emulador deben completar. La prueba física Android sigue pendiente. Por tanto, Fase 1 no se etiqueta como cerrada hasta que pasen ambos gates.

## 4. Riesgos P0/P1 que gobiernan el nuevo plan

- P0: pérdida/corrupción de mundos, guardado cruzado, pausa/reanudación y cambio de mundo.
- P0: input multitáctil atascado, acciones del HUD sin destino, botones fuera de la zona táctil o fallback divergente.
- P0: primer arranque, pérdida del contexto EGL, pantalla blanca/negra y fallo de atlas/shader.
- P1: mallas obsoletas/caras fantasma, límites de chunks, transparencia, LOD y memoria.
- P1: crecimiento de RAM al explorar y ausencia de almacenamiento regional seguro.
- P1: falta de pruebas en GPU real y calentamiento/consumo.
- P1: sistemas anunciados como completos cuando solo existe una capa visual o una prueba estática.

## 5. Criterio de integridad de contenido

Antes de cada release comparar el árbol y catálogo contra la versión anterior:
- IDs de bloques/objetos/entidades/biomas/recetas sin renumeración accidental.
- Assets y recursos anteriores presentes.
- Lectura de todos los formatos de mundo admitidos.
- Sidecars desconocidos preservados; sidecars conocidos migrados solo con versión y checksum.
- Mundos anteriores no regenerados ni reescritos sin necesidad.
- PR/diff revisado para borrados masivos, cambios de paquetes, ABI, firma, versionCode y recursos.
- APK anterior y nuevo instalados sobre la misma carpeta de datos en una prueba de actualización.



## Estado de esta iteración (17-12-2026)

Cambios de código añadidos a la rama de trabajo:
- Fase 1: la prueba de pausa/reanudación localiza el botón por accesibilidad en vez de coordenadas fijas; el sidecar HUD sincroniza datos y directorio antes de declarar éxito.
- Fase 2: se conserva el mesher Rust con guardas de revisiones, terreno versionado y nuevos biomas. Sigue pendiente la certificación visual en GPU física y estabilidad tras exploración prolongada.
- Fase 3: mitigación de daño por armadura en Rust; movimiento y pose distinguen natación en agua/lava; inventario y física de drops ya tienen funciones Rust. Pendiente armadura durable, pathfinding, loot completo, domesticación/monturas y carga de entidades.
- Fase 4: kernel Rust para caída, expansión limitada desde fuentes y reacción agua/lava, integrado en el tick de mundo con instantánea, límite de 24 cambios y región próxima al jugador. Los bloques se guardan como IDs MFVOX existentes.
- No se añaden niveles de fluido por celda ni campos nuevos al save; siguen pendientes cubos, corrientes, oxígeno y visuales submarinos.


- Fase 5: búsqueda de mundos por nombre/semilla y de logros por título/descripción; ambos filtros son de solo lectura, permiten cancelar/mostrar todos y tienen pruebas de regresión.
- Se corrigió una prueba C++ de reacción agua/lava que invocaba `StepFluids` con centro Y/Z incorrecto. La CI que contiene esta corrección debe terminar antes de considerar validado el cambio.

**No marcar como completadas:** el gate Android requiere que pausa/reanudación, entrada al mundo, guardado y reapertura pasen; también faltan pruebas en dispositivos físicos.


## Optimización de minimapa — 17-12-2026
- Se añadió una caché runtime de superficie por chunk (16×16 columnas) con invalidación por revisión.
- El cálculo de invalidación ahora combina las revisiones de los chunks dentro del radio visible, evitando refrescos por cambios lejanos.
- El rumbo se pinta en el indicador de brújula por separado; girar no reconstruye el terreno del mapa.
- Se corrigió el smoke de pausa para calcular la posición del botón GLES de RmlUi mediante la geometría real del panel; se mantiene la comprobación de despacho del evento resume y estado despausado.
- Validación pendiente en CI y dispositivo: esta mejora no se considera certificada hasta pasar build, pruebas y smoke completo.
