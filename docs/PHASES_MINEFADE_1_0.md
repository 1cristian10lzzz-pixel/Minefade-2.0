# Minefade 1.0 — plan de tres fases

**Objetivo:** estabilizar y evolucionar Minefade como juego Android, con Rust como núcleo portable y una sola línea de versiones 1.x. Este plan consolida las prioridades P0/P1 de la Guía Maestra V4; las propuestas del backlog no se presentan como funciones ya implementadas.

## Fase 1 — Base 1.0, contratos y seguridad (P0)

**Meta:** una base integrada y reproducible sobre la que se puedan construir las siguientes fases sin duplicar runtimes ni romper mundos.

1. Congelar baseline: commit, APK, SHA-256, ABI, logs y escenas reproducibles; conservar copias de mundos.
2. Unificar contratos Rust/C++: ABI versionada, structs estables, static_assert y tests de layout.
3. Reiniciar el versionado del juego en 1.0.0; versionCode Android monotónico. Separar versión del juego, ABI, API de mods y formato de mundo.
4. MFMod v1: un único ZIP .mfmod, manifiesto canónico, IDs namespaced, SemVer, dependencias, conflictos, capacidades, hashes y presupuestos centralizados.
5. Un solo validador Rust para paquetes; JNI solo transporta bytes y errores. Prohibidos DEX/JAR/SO/APK/WASM y ejecución de código de mods en v1.
6. Importación transaccional a staging, verificación completa, commit atómico y rollback. El estado enabled no debe modificar el paquete instalado.
7. Migrador de entrada para formatos históricos v1/v2/v3: convertir a MFMod v1; el runtime no carga formatos antiguos.
8. Resolver dependencias y orden de carga determinista; generar lockfile/fingerprint por mundo.
9. Revisar solapamientos de PRs de renderer, mods/LAN, UI y worldgen; integrar contratos uno a uno.
10. Auditar MFVOX001–004 y generationVersion; no activar eviction de chunks hasta tener guardado regional y recuperación confirmados.
11. CI en el commit combinado: Rust fmt/test/clippy, C++ tests, Python tests, APK ARM64/ARMv7, firma/verificación y checksum.
12. Matriz de aceptación física Android: arranque, pausa/reanudación, importación de mods, mundos, controles, GPU y sesión prolongada.

**Cierre de fase:** no quedan loaders v1/v2/v3 activos; un mod MFMod v1 se importa, lista, habilita, deshabilita, resuelve dependencias y se carga end-to-end; importación recuperable ante fallos; mundos antiguos con backup/migración; CI verde en el SHA exacto; APK instalado y probado físicamente.

### Estado de implementación en esta rama

- Hecho en código: validador MFMod v1 en Rust, límites ZIP, rutas seguras, rechazo de symlinks y ejecutables, manifiesto estricto, SemVer, índice exacto y SHA-256; resolver Rust de dependencias, conflictos, ciclos y orden determinista con pruebas unitarias; comprobación de dependencias directas en Rust y delegación desde ModManager.
- Hecho en integración: ABI 5, declaración C, adaptadores JNI para validación y resolución de dependencias, CMake y declaraciones Java; ModManager ya delega la validación de dependencias al núcleo Rust.
- Hecho en versión: versionName 1.0.0 y versionCode 38.
- Integración reconciliada en la rama candidata: inventario y operaciones de slots en Rust (Player.cpp); worldgen por columnas/chunks, vegetación y estructuras en Rust (VoxelWorld.cpp); culling AABB del renderer en Rust con GLES aún en C++; validación de paquetes MFMod v1 y dependencias en Rust; validación/interpolación LAN en Rust mediante JNI.
- Pendiente para cerrar Fase 1: conectar SAF importer con el validador e instalador transaccional; convertir loaders heredados en import-only; migrador v1/v2/v3; registry/lockfile y consumo end-to-end; validar MFVOX; CI verde en el SHA final y pruebas físicas de instalación. Esta actualización todavía no cierra estos puntos.
- No se declara terminado el sistema de mods ni se anuncia un APK 1.0 estable: falta completar SAF/migración/lockfile, CI de la rama integrada y pruebas físicas.

## Fase 2 — Renderer, mundo grande y rendimiento Android (P0/P1)

### Corrección aplicada en esta actualización

- Cada ventana de streaming recibe un epoch. Los resultados de generación de chunks pertenecientes a una ventana anterior se consumen y descartan; no pueden añadirse al mundo ni borrar la solicitud nueva del mismo chunk. El límite de workers sigue siendo dos y no se aumenta la carga de CPU.
- La ruta de producción del meshing opaco de cubos completos llama al greedy mesher Rust mediante ABI C. El buffer Rust se copia y libera explícitamente; si falla la llamada se conserva el mesher C++ de respaldo. Las formas parciales y las superficies transparentes siguen en C++.
- El registro nativo de MFMod v3 construye el grafo de dependencias y delega a Rust la resolución SemVer, detección de ciclos y orden topológico determinista antes de registrar contenido. C++ conserva una comprobación defensiva de dependencias instaladas.

1. Meshing por secciones 16×16×16 con snapshots inmutables y halo versionado.
2. Oráculo geométrico para caras faltantes/duplicadas, formas parciales, cavidades y límites XYZ.
3. Scheduler Rust persistente y acotado: prioridad, deduplicación, cancelación y rechazo de resultados obsoletos.
4. Cola CPU→GPU con backpressure; GLES solo en hilo EGL; publicación atómica de capas.
5. Contratos de oclusión por máscara/cobertura, capas opaca/cutout/transparente/fluidos y malla vacía válida.
6. Formato regional de mundo con índice, checksum, journal, escritura atómica, recovery y backup.
7. Eviction de chunks solo después de confirmar escritura; resolver límite de 4.096 chunks sin pérdida.
8. Medición con Perfetto/AGI, Frame Pacing y ADPF; perfil térmico por dispositivo y calidad con histéresis.
9. Presupuestos CPU/GPU/RAM, texturas/audio bajo demanda, cachés y liberación segura.

**Cierre de fase:** tests geométricos sin caras incorrectas; cero resultados obsoletos publicados; recuperación tras interrupciones; sesiones largas sin crecimiento no acotado; métricas p50/p95/p99 comparadas con baseline en Mali y Adreno.

## Fase 3 — Mundo, jugabilidad, contenido y multijugador (P1/P2)

### Primer cimiento añadido en esta actualización

- Nuevo validador Rust de definiciones declarativas con IDs namespaced, límites por categoría, referencias internas verificables, estaciones/atributos acotados y rutas de recursos seguras.
- ABI C y JNI exponen la validación a Android. Esto prepara el registro de contenido, pero todavía no registra ni activa bloques/ítems nuevos en el motor.

### Ampliación de IA en esta actualización

- El movimiento de huida/persecución de entidades ahora consulta un planificador A* local escrito en Rust, integrado desde `EntitySystem::Update` mediante ABI C.
- La búsqueda está limitada a una cuadrícula 5×5 (máximo 25 expansiones), usa un mapa de ocupación capturado desde el mundo, impide cortar esquinas en diagonales y devuelve el primer paso.
- Si la ventana local no tiene ruta, se conserva el steering C++ seguro anterior como fallback; no se bloquea el hilo de render con búsquedas globales.
- Pruebas Rust cubren rodeo de obstáculos, esquina diagonal, destino inválido y movimiento directo; prueba Python verifica la integración ABI/CMake.

Esto mejora el pathfinding local, pero no equivale todavía a navegación global: siguen pendientes rutas largas entre chunks, escalada/saltos complejos, memoria de objetivos, línea de visión y recuperación persistente de atascos.

1. Worldgen Rust completo por etapas, generationVersion efectivo, golden seeds, coordenadas negativas y estructuras trans-chunk.
2. Bloques/objetos con forma, orientación, colisión, interacción, receta, sonido, luz, drops y serialización coherentes.
3. IA con pathfinding presupuestado, percepción/LoS, memoria de objetivo, evasión y recuperación de atascos.
4. Entidades con rigs, blending, pooling, límites de assets y sincronización remota.
5. Supervivencia completa: armadura, alimentos, efectos, loot, XP, muerte/respawn persistentes.
6. Fluidos y clima por ticks deterministas y acotados; separar simulación de efectos visuales.
7. Registries de contenido, recursos, audio, UI, progresión y herramientas de creación para MFMod v1.
8. LAN autoritativa: snapshot, streaming de chunks, deltas, entidades, inventario, reconexión y límites de paquetes.
9. Accesibilidad, localización, diagnóstico y pulido final.

**Cierre de fase:** contenido y gameplay guardan/cargan correctamente; mods de ejemplo funcionan end-to-end; dos dispositivos reales completan sesión LAN estable; APK release firmado y actualizable.

## Regla de migración a Rust

- Mover a Rust la lógica portable: validación, reglas, serialización, dependencias, simulación, scheduler, worldgen, física, IA y transformación de datos.
- Mantener como adaptador Android: Activity, permisos, SAF, ciclo de vida, NSD y SurfaceView.
- Mantener como backend C++ lo que dependa directamente de GLES/RmlUi: creación/subida/dibujo/liberación de recursos y widgets.
- No duplicar contratos en Java, C++ y Python; los adaptadores llaman al núcleo Rust.

## Reglas de release

- Juego: SemVer 1.0.0, 1.0.1, 1.1.0, etc.
- Android versionCode: siempre aumenta.
- MFMod format_version 1 es independiente de la versión del mod.
- API de mods, ABI nativa y formato de mundos tienen números propios.
- Release estable requiere CI verde para el SHA exacto, APK verificado y prueba física.
