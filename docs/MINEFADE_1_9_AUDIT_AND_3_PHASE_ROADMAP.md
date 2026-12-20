# Minefade — auditoría integral y plan de primera gran release 1.9

**Repositorio auditado:** Minefade 2.0 (este repositorio, no el repositorio anterior).  
**Base examinada:** rama `main`, Android 2.4.1, versionCode 32.  
**Objetivo:** llevar el juego a una versión mucho más completa sin romper mundos, IDs de bloques, mods compatibles ni instalaciones existentes.

> La etiqueta «1.9» se conserva como nombre de objetivo solicitado. El proyecto que se está compilando ya declara Android 2.4.1 / versionCode 32; no se debe bajar versionCode ni cambiar la firma/paquete para aparentar una versión anterior. La numeración final de publicación debe resolverse antes de etiquetar un Release.

## 1. Inventario real del juego actual

### Motor y mundo
- Motor nativo C++20 con OpenGL ES 3 y núcleo de simulación Rust conectado por ABI C.
- Mundo voxel dividido en chunks, generación alrededor del jugador, caché de mallas, culling por frustum y tres niveles de detalle.
- Meshing de terreno con trabajos de fondo y snapshots para evitar leer contenedores mutables desde el worker; la publicación comprueba revisiones.
- Render opaco y transparente; el transparente usa ordenación de triángulos con una ruta alternativa por chunks.
- Agua y lava existen como bloques fluidos de nivel estático con shaders/efectos visuales; no son simulación física completa.
- Biomas, ríos, cuevas, vegetación y ruinas deterministas. El LOD más lejano aproxima el terreno por altura/material y pierde cuevas, túneles, voladizos y capas verticales.
- Guardado MFVOX003 y lectura compatible con MFVOX001/002; sidecars versionados guardan datos añadidos sin reescribir el formato histórico.

### Jugabilidad
- Supervivencia, creativo y aventura; vida, hambre, regeneración, inanición y daño por caída.
- Inventario de 36 espacios, barra rápida de 9, 4 espacios de armadura, selección/movimiento/fusión/división de pilas y objetos soltados.
- Fabricación con recetas, mesa de trabajo, horno y cortapiedras en las recetas que los requieren; búsqueda y filtros de recetas.
- Herramientas con durabilidad guardada; equipo y recetas todavía no forman un sistema de progresión de supervivencia completo.
- Combate cuerpo a cuerpo inicial, criaturas pasivas/hostiles, IA sencilla, XP/niveles y logros básicos.
- Punto de aparición configurable, muerte/reaparición y comandos.
- No hay aún un sistema completo de misiones, efectos/pociones, agricultura/cocina integral, monturas, reproducción, loot canónico por entidad ni jefes.

### Android, interfaz y controles
- Menús, selección/creación de mundos, opciones, personalización del avatar, pausa, HUD, chat, inventario y fabricación.
- HUD RmlUi con fallback Android; controles táctiles, D-pad, cámara multitáctil, modo zurdo y controles de respaldo.
- Primera persona con brazo y modelos diferenciados de herramientas/objetos; tercera persona.
- Audio de bloques, pasos, criaturas e interfaz.
- Ya existen pruebas de contratos para IDs de HUD, punteros, JNI, cambio de mundo, inventario, recetas y recuperación gráfica.
- La validación visual/táctil real en teléfonos y tabletas sigue pendiente. CI no prueba el tacto, la GPU real, el calentamiento ni todos los tamaños de pantalla.

### Mods y multijugador
- MFMod de configuración y paquetes de datos v2/v3 según la rama y compatibilidad declarada; recursos de entidades/modelos/animaciones y perfiles MFShader con parámetros permitidos.
- Los paquetes se validan y no ejecutan DEX/JAR, bibliotecas nativas ni scripts arbitrarios.
- LAN con descubrimiento NSD/TCP, negociación de protocolo y huella de mods, chat y controles de permisos.
- No existe todavía un registro universal de contenido con bloques, objetos, recetas, entidades, biomas, estructuras, loot, sonidos y partículas completamente añadibles por mods.
- LAN no es todavía un servidor autoritativo con sincronización completa de chunks, inventarios, entidades, clima y reconexión robusta.

## 2. Hallazgos prioritarios

| Prioridad | Área | Situación comprobada | Mejora necesaria |
|---|---|---|---|
| P0 | Render móvil | Hay presupuestos de upload y fallback, pero la lista temporal de transparencia podía reservar hasta 75.000 triángulos y un buffer grande de vértices. | Limitar memoria transitoria estrictamente y usar fallback completo sin perder geometría. |
| P0 | EGL/GPU | Hay diagnóstico y restauración en inicialización, pero no aceptación física tras pérdida de contexto. | Probar pausa, reanudación, resize, cambio de app y recreación real de EGL. |
| P0 | Guardados | Se conservan formatos históricos y sidecars versionados; hay protección de cambio de mundo y exportación ZIP. | Pruebas físicas de migración, guardado, copia, exportación y recuperación ante interrupción. |
| P0 | Controles | Se corrigieron casos de multitáctil, cancelación y fallback por código. | Matriz real de dedos simultáneos, zurdo, notch, rotación y botones de UI. |
| P1 | Meshing | Snapshots y revisión evitan publicar ciertos resultados obsoletos; aún se crean/esperan trabajos en la ruta de construcción. | Scheduler persistente, cola acotada/deduplicada, cancelación y prioridades por cámara. |
| P1 | Memoria | Se miden partes de RAM/GPU, pero no hay expulsión regional completa y segura. | Presupuesto por dispositivo y almacenamiento regional transaccional antes de liberar chunks. |
| P1 | LOD | La superficie por altura no representa cuevas/voladizos. | LOD volumétrico o por capas con transiciones sin costuras. |
| P1 | Transparencias | Se ordenan triángulos dentro de un presupuesto y hay fallback por chunks. | Separar opaco/cutout/blended y probar agua, vidrio, hojas y fluidos intersectados. |
| P1 | Contenido | El catálogo tiene muchos bloques, pero no equivale a paridad completa con Minecraft ni a todos los comportamientos. | Auditar bloque por bloque: forma, colisión, drop, herramienta, sonido, luz, receta y render. |
| P1 | Supervivencia | Hambre, vida, daño, combate y durabilidad básica existen. | Completar comida/cocción, armadura, botín, IA, progresión y economía. |
| P2 | Mods | Hay paquetes de datos y recursos de entidades, no un API universal. | Registries, dependencias, namespaces, recursos, eventos seguros y herramientas dentro del juego. |
| P2 | LAN | Descubrimiento y validación de compatibilidad funcionan por protocolo/huella. | Replicación autoritativa, persistencia, reconexión, límites de paquetes y pruebas con dos móviles. |
| P2 | Mundo | Hay biomas, cuevas, ríos y ruinas. | Más estructuras, puntos de interés, mazmorras, aldeas y variedad de biomas con generación determinista. |

## 3. Plan de trabajo en tres fases

### FASE 1 — Estabilidad, rendimiento, controles y protección de mundos
**Objetivo:** que el juego sea una base fiable antes de añadir contenido grande.

1. **Renderer y memoria**
   - Limitar las listas temporales de ordenación transparente por cantidad de triángulos y bytes.
   - Si el presupuesto se supera, no dibujar un prefijo incompleto: usar el mesh transparente completo por chunks, ordenado de lejos a cerca.
   - Mantener las capas opaca/transparente coherentes al subir buffers.
   - Validar tamaños antes de convertirlos a GLsizeiptr/GLsizei; conservar malla anterior ante error.
   - Medir memoria CPU/GPU residente, reservada, temporal y pendiente.
2. **Carga de chunks**
   - Conservar snapshots inmutables y revisión de chunk/vecinos.
   - No publicar resultados de una revisión vieja.
   - Limitar la cantidad de trabajos concurrentes y evitar crecimiento de colas.
   - Preparar scheduler persistente como subobjetivo; no introducirlo sin pruebas de cancelación y cierre.
3. **EGL y primer fotograma**
   - Verificar framebuffer, viewport, scissor, depth/color masks, shaders, atlas y primer chunk.
   - Restaurar recursos gráficos sin reiniciar el estado de jugador/mundo.
   - Mostrar error identificable si falla el shader/atlas/FBO; no esconderlo como pantalla blanca.
4. **Controles e interfaz**
   - Validar D-pad, cámara, salto, agachado, ataque, chat, inventario y barra rápida con dedos simultáneos.
   - Mantener IDs y acciones conectados al estado real del motor.
   - Probar fallback Android si RmlUi no está disponible.
   - Adaptar layout a 360/390/430 dp, tabletas, notch, rotación y modo zurdo.
5. **Integridad de mundos**
   - Abrir/guardar/cerrar/reabrir mundos nuevos y MFVOX001/002/003.
   - Probar cambio entre dos mundos para detectar guardado cruzado.
   - Probar sidecars, punto de aparición, progreso, supervivencia, durabilidad, mods y ZIP.
   - No borrar archivos fuente durante migración/exportación hasta confirmar publicación íntegra.
6. **Calidad de aceptación**
   - Python, Rust y C++ en CI.
   - APK ARM64 y ARMv7, manifiesto, firma y SHA-256 comprobados.
   - Android físico: arranque, pausa/reanudación, recreación EGL, controles, inventario, fabricación, guardado y exportación.
   - Registrar modelo/GPU/Android y resultados; no inventar FPS ni porcentajes.

**Entregable de fase 1:** build de validación con regresiones automatizadas, auditoría de riesgos actualizada y lista de aceptación física. No se declara 100 % validada hasta probar en dispositivos reales.

### FASE 2 — Juego completo: mundo, supervivencia y contenido
1. Completar sistema de comida: carne, pescado, pan, cocina, horno/combustible, cultivos con crecimiento y recolección.
2. Armaduras funcionales: defensa por material, durabilidad por pieza, rotura, reparación y equipamiento.
3. Combate: daño con enfriamiento, retroceso, invulnerabilidad breve, proyectiles, ataques animados, daño de caída/fuego/ahogamiento y loot por criatura.
4. IA: navegación y obstáculos, estados de día/noche, huida, persecución, memoria, grupos, reproducción y domesticación donde tenga sentido.
5. Progresión: recetas desbloqueables, logros reales, misiones, recompensas y objetivos opcionales.
6. Mundo: más biomas diferenciados, cuevas por capas, minas, aldeas, templos, fortalezas, mazmorras y estructuras por semilla.
7. Clima y fluidos: lluvia/nieve/tormenta, ciclo ambiental, agua/lava con flujo y estados; mantener modo de bajo consumo.
8. Audio y animación: sonidos por material/acción, pasos por superficie, transiciones y animaciones específicas por criatura.
9. Compatibilidad: cada contenido nuevo debe tener ID estable, receta/drop/colisión/render/guardado y pruebas de regresión.

**Entregable de fase 2:** bucle de supervivencia completo y contenido suficiente para explorar, construir, fabricar, combatir y progresar sin depender de mods.

### FASE 3 — Mods avanzados, multijugador y expansión
1. Registries dinámicos con namespaces para bloques, ítems, herramientas, armaduras, recetas, entidades, biomas, estructuras, loot, sonidos y partículas.
2. Recursos de mods: atlas/texturas, modelos, rigs, animaciones y audio con carga diferida y validación.
3. Dependencias, versiones, conflictos, orden de carga, permisos y compatibilidad de mundo.
4. API de eventos estable; scripting opcional solo en sandbox con límites de memoria/instrucciones y sin acceso libre a sistema/red/JNI.
5. Editor de mods dentro del juego: plantillas, importación, validación, previsualización, activar/desactivar y exportación.
6. LAN autoritativa: host valida acciones, sincroniza chunks, inventarios, entidades, salud, drops, hora/clima y cambios.
7. Reconexión, persistencia, guardado seguro, límites de paquetes, control de versiones y manejo de host desconectado.
8. Pruebas reales de dos o más Android con latencia, pérdida de Wi-Fi, mods iguales/diferentes y cambios simultáneos.
9. Herramientas de diagnóstico y compatibilidad para que un mod defectuoso no cierre el juego ni corrompa mundos.

**Entregable de fase 3:** plataforma ampliable por mods y partidas LAN sincronizadas, sin ejecutar código nativo de terceros.

## 4. Trabajo aplicado en esta rama — Fase 1

- Se redujo el límite de ordenación temporal de transparencia de 75.000 a 24.000 triángulos.
- Se añadió detección explícita de desbordamiento del presupuesto.
- Al superar el límite se descarta la ordenación parcial y se dibuja la geometría transparente completa por el fallback de chunks; no se recorta el agua/vidrio restante.
- Se añadió una regresión automatizada que comprueba el límite, el desbordamiento y el fallback completo.

**Por qué:** el camino anterior podía mantener decenas de miles de referencias de triángulo y crear un buffer de vértices temporal de varios megabytes por frame en escenas densas. El nuevo límite reduce el pico de memoria temporal; cuando se supera, se sacrifica precisión de ordenación dentro del chunk, no la presencia de geometría.

## 5. Lo que aún no se debe anunciar como terminado

- Scheduler persistente completo de meshing y cancelación de tareas.
- LOD que preserve cuevas y voladizos a gran distancia.
- Simulación realista/dinámica de agua y lava.
- Sombras proyectadas completas; las actuales son sombras de contacto.
- Clima completo; lluvia actual es visual.
- Sistema universal de contenido por mods.
- Sincronización LAN integral.
- Aceptación en Android físico de múltiples GPUs/tamaños.
- Funcionamiento «100 %» en todos los dispositivos.

## 6. Puertas de calidad antes de publicar

1. Tests Python, Rust y C++ sin fallos.
2. Compilación Android para ARM64 y ARMv7.
3. APK verificado, checksum publicado y versión/paquete coherentes.
4. Instalación y arranque en Android real.
5. Prueba de mundo nuevo y mundo antiguo, guardado y reapertura.
6. Prueba de controles multitáctiles y todas las pantallas principales.
7. Prueba de agua/transparencias, cambio de aplicación, rotación y recreación EGL.
8. Prueba de exportación/importación de mundos.
9. Registro de errores conocidos y limitaciones.

Una fase se considera terminada cuando supera sus puertas de calidad; no basta con que el código compile.
