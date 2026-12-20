# Minefade — nuevo plan maestro de cinco fases

**Base:** Minefade 1.1.5, versionCode 54, rama de integración `work/1.1.5-phase1-2-renderer`.  
**Repositorio principal:** `1cristian10lzzz-pixel/Minefade-1.0`.  
**Auditoría asociada:** `docs/AUDITORIA_INTEGRAL_MINEFADE_1_1_5.md`.

Este plan no vuelve a implementar desde cero lo que Minefade ya tiene. Cada tarea comienza por inspeccionar su implementación actual, reparar lo incompleto y conservar compatibilidad.

## Reglas que no se negocian

1. No eliminar una función, asset, ID, receta, entidad, bioma, mod o mundo anterior para introducir una mejora.
2. Mantener MFVOX001–004 legibles y conservar los IDs históricos. Las migraciones deben ser versionadas, comprobables y recuperables.
3. No fusionar una rama de trabajo sin revisar el diff, el catálogo de IDs y los resultados CI.
4. Mantener una sola ruta principal de cada sistema; el fallback Android se conserva solo como recuperación real, con el mismo contrato de acciones.
5. No quitar C++/Java de una ruta hasta probar su sustituto. Rust será el núcleo de lógica donde corresponda; Android seguirá usando las APIs necesarias del framework.
6. No llamar "física", "simulación", "multijugador completo" o "terminado" a una capa visual o un test estático.
7. Cada entrega de trabajo debe compilar APK, empaquetar APK+evidencias en ZIP y publicar artefacto antes de pruebas posteriores. Si el smoke test falla, el artefacto de diagnóstico sigue disponible, pero no se declara release estable.

---

# Fase 1 — Controles, HUD, minimapa, pausa y protección de partidas

**Objetivo:** que cada acción táctil funcione, el HUD sea coherente y los mundos no pierdan progreso.

### 1.1 Unificar y cerrar el sistema de entrada
- Conservar el D-pad único ya existente y eliminar rutas de control duplicadas que no se usan.
- Auditar individualmente: arriba/abajo/izquierda/derecha, salto, agacharse, atacar, romper, colocar, usar, seleccionar hotbar, inventario, chat, perspectiva, pausa, reanudar, guardar y salir.
- Documentar qué acciones son botones y cuáles son gestos sobre el mundo; no duplicar un botón si la acción ya se resuelve correctamente con el toque/hold de objetivo.
- Probar toque, hold, arrastre, multitáctil, cambio de dedo, cancelación Android, dedo secundario sobre HUD, cámara simultánea y salida de la app.
- Asegurar que cada pointer ID se libera en ACTION_UP, ACTION_CANCEL, pérdida de foco, cierre de diálogo y destrucción del Surface.
- Mantener el puntero propietario de un botón RmlUi; otros dedos no pueden disparar UP/CANCEL de ese botón.
- Alinear el contrato de acciones entre RmlUi, JNI, fallback Android y Engine. Evitar IDs duplicados, botones sin acción y acciones registradas dos veces.

### 1.2 HUD compacto y accesible
- Unificar posición, tamaño, márgenes y áreas táctiles en RmlUi y fallback Android.
- Sustituir letras por glifos vectoriales consistentes: flechas de movimiento, salto/agachado, chat, inventario, ojo/perspectiva y pausa; sin emojis ni etiquetas dentro de botones.
- Mantener content descriptions/etiquetas de accesibilidad y estados normal, pulsado, deshabilitado y activo.
- Mantener la barra rápida de nueve espacios con iconos reales, cantidad y durabilidad, sin números de slot superpuestos.
- Evitar que los botones tapen minimapa, barras de vida, hotbar, mira o zona de interacción.
- Comprobar layout en 360/390/430 dp, tabletas, densidades distintas, insets, notch, orientación y modo zurdo.
- La personalización del HUD debe persistir y no sacar controles de la zona táctil. Añadir restablecer distribución predeterminada.

### 1.3 Minimapa 64×64 y mapa ampliado
- Mantener la cobertura exacta 64×64 bloques, centrada en el jugador, con orientación y coordenadas.
- Evitar una fila/columna extra; verificar 4096 muestras y centro del jugador.
- Fondo visual discreto/transparente, sin panel blanco; botón integrado en el propio mapa.
- Actualización incremental por movimiento, rumbo y revisión de chunks; no reconstruir HTML completo si no cambió la superficie.
- Medir coste de 4096 nodos DOM; si produce stutter, sustituir internamente la cuadrícula por una textura RGBA generada en CPU y dibujada como un único quad, conservando el mismo API y colores.
- El mapa ampliado debe ofrecer más cobertura, cerrar correctamente y no reactivar el minimapa si el usuario lo ocultó.
- Probar agua, nieve, arena, roca, elevación, chunks desconocidos, límites negativos y cambios de bloque.

### 1.4 Pausa, ciclo de vida y guardado
- Pausa y reanudación sin reiniciar jugador, mundo, inventario, entidades o recursos.
- Guardar antes de salir, cambiar mundo o suspender; si falla, mostrar aviso y no fingir éxito.
- Revisar timeout de cinco segundos de la espera GL; medir mundos grandes y evitar ANR. No mover estado del mundo a un hilo que no lo posee.
- Unificar la política de sidecars: escritura temporal, validación, fsync cuando proceda, rename atómico, checksum/versionado y recuperación.
- Probar cierre forzado durante escritura, poco espacio, archivo temporal roto, sidecar inválido, pérdida de EGL y recuperación.
- Probar A→B→A: guardar A, abrir B, volver a A y comprobar que ninguno recibe el guardado del otro.
- Probar migraciones MFVOX001, 002, 003 y 004, sidecars de supervivencia, durabilidad, spawn, mods, claims, mapa e IDs.

### 1.5 Pruebas de aceptación de fase 1
- Suite Python, Rust y C++ completa.
- Emulador: instalación, arranque, creación de mundo, entrada, movimiento, salto, agacharse, ataque, romper, colocar, inventario, chat, perspectiva, pausa, reanudar, guardar, salir y reabrir.
- Prueba manual en teléfono: multitáctil real, gestos, zona segura, rotación, background/foreground y GPU real.
- Comparar contenido antes/después y actualizar un mundo existente sin pérdida.
- No se cierra Fase 1 mientras el emulador o la prueba física de guardado/reapertura fallen.

**Estado de partida:** hay mucho de este sistema implementado y probado por contrato; en la rama de trabajo se han ampliado minimapa a 64×64, unificado glifos y reforzado fsync/notificación de fallos. Faltan CI de esta revisión y pruebas físicas.

---

# Fase 2 — Renderer 2.0, chunks, terreno, biomas y estructuras

**Objetivo:** eliminar errores visuales, estabilizar exploración y ampliar el mundo sin destruir generaciones antiguas.

### 2.1 Renderer
- Conservar renderer C++/GLES y lógica Rust existente; corregir por evidencia, no sustituirlo todo.
- Pruebas golden de caras faltantes/duplicadas, bloques elevados, cavidades, límites XYZ, bloques parciales, hojas, agua, vidrio y transparencias intersectadas.
- Invalidación por chunk y vecinos; rechazar mallas obsoletas por revision/epoch.
- Separar opaco, cutout, fluido/transparente, entidades, partículas y HUD.
- Mejorar ordenación de transparencias dentro de chunk; fallback completo sin descartar un prefijo de triángulos.
- Corregir normales, winding, UV, atlas, iluminación y caras internas.
- Mantener la malla visible anterior si la nueva falla.
- Añadir overlay de diagnóstico para atlas, shader, FBO, chunks, malla, transparencia y HUD.

### 2.2 Streaming y memoria
- Scheduler persistente con cola acotada, deduplicación, prioridad por distancia/dirección, cancelación y backpressure.
- Presupuesto CPU/GPU por frame y límites explícitos de bytes, trabajos y memoria temporal.
- Cache de chunks y mallas con métricas de residentes, pendientes, reservados y expulsados.
- Diseñar almacenamiento regional con checksum/índice/journal antes de activar eviction.
- Guardar cada chunk modificado antes de expulsarlo; recuperar journal tras cierre inesperado.
- Medir p50/p95/p99 de frame time, generación, meshing, upload, RAM y GPU en ARM de baja memoria.

### 2.3 Terreno y biomas
- Integrar la PR actual de biomas después de revisar IDs y recursos.
- Mejorar hierba, flores, hojas, troncos, copas, madera, tablones, brotes y familias completas.
- Añadir transiciones suaves de bioma, distribución por clima/altura, vegetación por región y densidad de fauna.
- Añadir árboles y estructuras con footprints, límites entre chunks, determinismo por semilla y prevención de solapamiento.
- Completar crecimiento persistente de brotes, tintes de hojas por bioma y variantes de suelo.
- Mejorar cuevas, túneles, ríos y lagos continuos entre chunks.
- Rehacer LOD lejano para representar cuevas, voladizos y estructuras verticales, con transiciones sin costuras.

### 2.4 Criterios
- Cero caras fantasma en pruebas repetidas de romper/colocar.
- Sin pérdidas de chunks al explorar/guardar/expulsar.
- Sin caída de FPS no medida al generar regiones.
- Mundos anteriores conservan la generación versionada original.

---

# Fase 3 — Jugador, objetos, entidades, supervivencia y combate

**Objetivo:** que las entidades y el jugador tengan comportamiento completo y consistente.

### 3.1 Jugador y animación
- Mejorar rig, proporciones, textura y transiciones de animación.
- Primera persona: eliminar solo el cubo grande de la mano, conservar mano y muñequera.
- Tercera persona: objeto equipado visible y correctamente orientado.
- Animaciones sincronizadas de reposo, caminar, correr, saltar, caer, nadar, atacar, recibir daño y morir.
- Balanceo de cámara/mano configurable y desactivado sin afectar movimiento.

### 3.2 Objetos y equipo
- Revisar modelos/iconos de herramientas, armas, armaduras y objetos.
- Físicas de drops con gravedad, colisiones, fricción, reposo, rotación limitada y recogida fiable.
- Corregir escala, pivote, orientación y anclaje de cada objeto.
- Evitar duplicación o pérdida al mover, dividir, fusionar, recoger, intercambiar y guardar.
- Durabilidad de armadura, reducción de daño por material, reparación y compatibilidad con herramientas existentes.

### 3.3 Entidades y combate
- IA con navegación y pathfinding, obstáculos, alturas, memoria de objetivos, huida, persecución y comportamiento por bioma.
- Loot tables, drops, XP, cadáveres, domesticación, reproducción y monturas.
- Combate con alcance, cooldown, hitbox, knockback, invulnerabilidad, daño por armadura y animaciones.
- Cargar animales pacíficos agachándose y tocándolos.
- Cargar jugadores con opción por mundo, persistida y replicada en LAN.
- Guardar salud, equipo, estado, posición y relaciones de entidad.
- Cap de entidades y actualización por distancia para evitar picos de CPU.

### 3.4 Supervivencia y progresión
- Completar alimentos, cocción, cultivos, crecimiento, cosecha, carne, pescado y recetas.
- Efectos temporales/pociones con duración y guardado.
- Progresión de herramientas/equipos, experiencia, logros y recompensas.
- Balancear hambre, daño, curación, durabilidad y loot con pruebas.

---

# Fase 4 — Agua, fluidos, clima y movimiento ambiental

**Objetivo:** pasar de efectos visuales a sistemas de fluido y natación funcionales.

### 4.1 Fluidos
- Mantener texturas y shaders de agua/lava, corregir transparencia y profundidad.
- Simulación por celdas/regiones con actualización local, límites de trabajo por tick y propagación determinista.
- Interacciones con terreno, contención, fuentes, caídas y recipientes.
- Recoger y colocar líquidos solo con cubos; no recoger por tocar directamente el bloque.
- Persistir niveles/estados de fluido sin cambiar el formato histórico de mundos.
- No simular todo el mundo cada frame.

### 4.2 Natación
- Flotación, superficie, inmersión, buceo, nado, corriente y salida del agua.
- Transiciones caminar→caer→entrar→flotar→nadar→sumergirse→salir.
- Animaciones, cámara, sonido, burbujas, salpicaduras y visibilidad submarina.
- Controles táctiles y estados de supervivencia coherentes bajo el agua.

### 4.3 Clima y rendimiento
- Lluvia, nieve, tormentas, nubes y ciclos ambientales con opciones.
- Efectos por distancia y presupuesto; no crear miles de partículas activas.
- Pruebas de piscinas, cascadas, límites de chunk, cubos, guardado, carga y FPS.

---

# Fase 5 — Interfaces, ajustes, mods, LAN y Release

**Objetivo:** completar el producto, sus herramientas de configuración y la compatibilidad final.

### 5.1 Interfaces y navegación
- Rediseñar menú principal, mundos, pausa, inventario, fabricación, ajustes, módulos y logros con una línea visual común.
- En la pantalla de mundos, situar módulos junto al botón salir y un buscador entre salir y módulos.
- Buscar mundos por nombre y logros por nombre; filtrar sin bloquear el hilo UI.
- Añadir estados vacíos, carga, error, confirmación, accesibilidad y animaciones discretas.
- Mantener las funciones ya conectadas; no exponer opciones sin implementación real.

### 5.2 Ajustes persistentes
- Render distance 2–16 chunks con aplicación segura.
- Niebla, nubes, luna y sol: interruptores independientes.
- Minimapa y coordenadas independientes.
- Mostrar días jugados.
- Perspectiva inicial y mostrar/ocultar botón de perspectiva.
- Cuatro límites de FPS seleccionables; limitar frame pacing sin consumir CPU en espera activa.
- Balanceo de cámara y mano al caminar/correr.
- Permitir o no cargar jugadores en cada mundo.
- Guardar y aplicar ajustes globales y por mundo, con migración de valores por defecto.

### 5.3 Mods
- Ampliar MFMod v1 canónico: registros de contenido namespaced, dependencias, conflictos, compatibilidad de versión, capacidades y hooks tipados.
- Añadir rollback transaccional al activar/desactivar mods.
- Mantener validación segura de ZIP/hash y prohibición de ejecutar código arbitrario.
- Añadir diagnóstico que identifique cadena de dependencia y conflictos.
- Guardar lockfile/huella de mods por mundo y conservar partidas cuando falta un mod.

### 5.4 LAN
- Evolucionar protocolo actual a servidor autoritativo.
- Replicar chunks, inventario, jugadores, entidades, combate, clima, cambios de bloque y guardado.
- Reconciliación, interpolación, predicción limitada, reconexión, timeout y control de paquetes.
- Compatibilidad exacta de mods/registries, permisos por mundo y protección contra duplicación.
- Pruebas con dos dispositivos físicos y redes con latencia/pérdida.

### 5.5 Release
- Validar ABI, dependencias, firma persistente, package, versionCode y versionName.
- Instalar sobre versión anterior conservando datos.
- Correr Python, Rust, C++, emulador, smoke de mundo y pruebas físicas.
- Publicar APK y ZIP temprano; luego resultados de pruebas y diagnósticos.
- Solo etiquetar Release estable cuando todas las pruebas críticas estén verdes.

---

### Fase 5 — implementación añadida (17-12-2026)
- La pantalla de mundos incorpora búsqueda por nombre o semilla, con opción de limpiar el filtro y volver a mostrar todas las partidas.
- La pantalla de logros incorpora búsqueda por título o descripción y muestra el progreso actual; la búsqueda es de solo lectura y no altera XP ni estadísticas.
- Ambos buscadores tienen estados vacíos, cancelación y opción de mostrar todos los resultados.
- Se añadieron pruebas de regresión para filtro, limpiar, cancelar y búsqueda de logros.

**Pendiente de Fase 5:** buscador de logros, rediseño y validación de todos los paneles, ajustes persistentes completos, protocolo LAN autoritativo/replicación, y certificación de actualización sobre instalación previa.

## Orden de ejecución y gates

| Gate | Entregable | No se avanza si… |
|---|---|---|
| F1-A | controles/HUD/minimapa | hay botones sin acción, multitáctil atascado o mapa fuera de pantalla |
| F1-B | guardado y ciclo de vida | no se puede guardar, reabrir o recuperar una partida |
| F1-C | APK de validación | falla build, firma/paquete o smoke de mundo |
| F2 | renderer/chunks/biomas | quedan caras fantasma, pérdida de chunks o IDs incompatibles |
| F3 | jugador/entidades | hay duplicación/pérdida de objetos o animaciones desincronizadas |
| F4 | fluidos/natación | los fluidos bloquean el hilo o producen caída de FPS no acotada |
| F5 | integración | ajustes no persisten, LAN/mods rompen compatibilidad o upgrade pierde datos |

## Regla de publicación por actualización

1. Checkout del commit exacto.
2. Ejecutar tests y generar catálogo/atlas deterministas.
3. Compilar APK Release firmado en rama de publicación y APK de validación en PR.
4. Verificar package, versionCode, certificado y SHA-256.
5. Crear ZIP con APK, checksum, tipo de build y estado de validación.
6. Subir APK+ZIP inmediatamente antes del emulador.
7. Ejecutar instalación, arranque, entrada a mundo, pausa, guardado y reapertura.
8. Si falla una prueba posterior, conservar el artefacto temprano y subir logs; nunca etiquetarlo como estable.
9. Comparar IDs, assets, mundos y diff contra la versión anterior antes de integrar.



---

## Registro de implementación — iteración 1.1.5 (17-12-2026)

Esta sección registra cambios reales de código; no convierte automáticamente una fase en «completa».

### Fase 1 — cambios añadidos
- La prueba Android de pausa/reanudación localiza «Volver al juego» mediante el árbol de accesibilidad y sus límites reales; deja de depender de una coordenada fija obsoleta.
- El sidecar `.hud` sincroniza el archivo temporal con `fsync` antes del reemplazo y sincroniza el directorio después del `rename`.
- Se conserva la compatibilidad MFVOX y sus formatos antiguos. La prueba de actualización y reapertura del mundo sigue siendo un gate obligatorio.

### Fase 2 — cambios mantenidos y pendientes
- Se conserva el mesher Rust, la protección contra publicación de mallas obsoletas mediante revisiones del chunk y sus cuatro vecinos, y la generación de terreno versionada.
- Se mantienen Redwood Forest, Autumn Forest y Alpine Grove, vegetación, recetas y bloques añadidos sin renumerar IDs anteriores.
- Pendiente: certificación visual de caras/transparencias en GPU física, límites de chunks, exploración prolongada, RAM y mundos grandes.

### Fase 3 — implementación añadida
- La mitigación de daño por armadura se calcula en Rust; conserva la curva anterior para armadura vanilla y la protección por puntos de armadura de mods.
- El movimiento distingue aire, agua y lava: velocidad, gravedad, resistencia y flotación diferentes.
- El botón de salto produce un impulso de nado en agua/lava en lugar de saltos terrestres ilimitados.
- El avatar recibe una pose de nado calculada en Rust. Se mantienen los sistemas Rust existentes de inventario y física de objetos soltados.
- Los animales pasivos pueden cargarse al agacharse y tocarlos; otro toque los deja en el suelo con posición segura.
- Pendiente: durabilidad/reparación de armadura equipada, knockback e invulnerabilidad completos, pathfinding, loot/cadáveres, domesticación/monturas y carga de jugadores replicada por LAN.

### Fase 4 — implementación añadida
- Kernel Rust determinista para flujo vertical, expansión horizontal desde fuentes con suelo de apoyo y reacción agua/lava (obsidiana para lava fuente, adoquín para lava corriente).
- El mundo ejecuta el kernel con una instantánea por tick y aplica cambios después del barrido, evitando propagación dependiente del orden de lectura.
- Trabajo limitado a una región próxima al jugador, con máximo de 24 cambios por tick y reloj de 0,24 s; no se recorre el mundo entero cada frame.
- Los bloques resultantes se guardan mediante MFVOX existente, sin campos nuevos ni cambios de IDs.
- Pendiente: niveles/caudales por celda, regeneración de fuentes, cubos/recipientes, corrientes, inmersión de cabeza/oxígeno, visibilidad submarina y pruebas de piscinas/cascadas físicas.

### Gate de publicación
Fase 1 y avances de fases 2–4 están en la rama de trabajo. Solo se marcarán validados tras Python, Rust, C++, compilación Android, firma, instalación/arranque y prueba de crear-guardar-salir-reabrir un mundo. La certificación visual/táctil y GPU física no se infieren de CI.


### Optimización adicional del minimapa — 17-12-2026
- Caché de 256 muestras de superficie por chunk, reconstruida únicamente al cambiar la revisión del chunk.
- Firma de revisión local para el área de mapa de 64×64; las modificaciones fuera de ese radio no invalidan el minimapa.
- Brújula separada de la geometría del mapa: girar actualiza el indicador, no los 4.096 mosaicos.
- Ningún dato de esta caché se guarda en MFVOX; no cambia compatibilidad de mundos.
