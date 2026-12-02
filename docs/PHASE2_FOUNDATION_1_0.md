# Minefade 1.0 — Fase 2: base de renderer, streaming y rendimiento

Esta fase empieza sobre la rama integrada 1.0. No declara optimización terminada: cada mejora debe medirse y compararse contra una compilación de referencia.

## Base ya conectada
- Culling AABB/frustum conservador en Rust; los datos inválidos mantienen el chunk visible para evitar desapariciones.
- WorldMeshRenderer.cpp llama al ABI Rust para decisiones de visibilidad; GLES, VAO/VBO, uploads y draw continúan en el hilo gráfico C++.
- Validación de estado de jugador y edición de bloques LAN en Rust.
- Interpolación de snapshots remotos en Rust con interpolación angular por el camino más corto.
- Inventario transaccional y worldgen por columnas/chunks ya permanecen en el núcleo Rust desde la base 1.0.

## Orden de trabajo

### 2.1 — Corrección geométrica y estabilidad
1. Tests golden para caras faltantes/duplicadas, vecinos, bordes de chunk, cavidades, cutout y transparencias.
2. Snapshots inmutables de chunk con revision IDs; descartar toda malla cuyo snapshot ya no coincida.
3. Separar meshing opaco, cutout y transparente; no ordenar ni mezclar fluidos con cubos opacos.
4. Verificar orientación/normales/UV y caras de bloques parciales antes de optimizar.

### 2.2 — Streaming y scheduler
1. Scheduler Rust acotado por presupuesto de tiempo y número de trabajos.
2. Deduplicación de solicitudes, prioridad por distancia/visibilidad y cancelación.
3. Backpressure de cola CPU→GPU; ningún trabajo de worker llama OpenGL.
4. Limitar memoria de snapshots y mallas pendientes; liberar recursos solo en hilo EGL.

### 2.3 — Persistencia de mundo
1. Formato regional versionado, índice y checksum por región.
2. Journal o escritura copy-on-write, flush y commit atómico.
3. Recuperación tras cierre forzado, backup y migración de formatos antiguos.
4. No expulsar chunks de memoria hasta confirmar persistencia; eliminar el riesgo de pérdida al alcanzar el límite de chunks.

### 2.4 — Calidad y rendimiento
1. Perfil de CPU/GPU/RAM, tiempos de generación, meshing, upload y draw.
2. Métricas p50/p95/p99, FPS, frame pacing, stutter y thermal throttling.
3. Presupuestos separados para ARM64 Mali y Adreno; ajustar calidad por histéresis, no por oscilaciones de cada frame.
4. Streaming de texturas/audio, cachés con límites y liberación segura.
5. Agua, lava, iluminación y sombras solo después de pruebas de transparencia, overdraw y consumo.

## Validación obligatoria
- cargo fmt --check, cargo test, cargo clippy.
- Python regressions y C++ WorldSmokeTests.
- APK ARM64 y ARMv7 con checksum y verificación de firma.
- Prueba en emulador con instalación, primer arranque, abrir mundo, cargar chunks, pausar/reanudar y guardar.
- Prueba física en al menos un Mali y un Adreno; registrar modelo, Android, ABI, GPU, FPS y temperatura.

## Límites actuales
La integración de esta rama añade culling Rust y LAN Rust; todavía no mueve la creación/subida/dibujo OpenGL a Rust. No hay resultados de perfil de dispositivo ni pruebas físicas todavía. No activar eviction agresiva ni declarar mejoras de FPS sin mediciones comparables.
