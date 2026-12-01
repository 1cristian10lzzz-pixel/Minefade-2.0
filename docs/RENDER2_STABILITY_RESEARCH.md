# Investigación de estabilidad y Render 2.0 de Minefade

Fecha: 2026-12-01
Rama de trabajo: `render2-stability`
Base: revisión del renderer de Minefade y de los archivos de referencia adjuntos.

## Conclusión ejecutiva

Los síntomas reportados no se explican por un shader aislado. El problema está en la coherencia entre cuatro estados que hoy están separados: voxels del mundo, malla CPU, buffers GPU y trabajos asíncronos. El renderer necesita un ciclo versionado de edición → invalidación → snapshot inmutable → meshing → validación de versión → upload acotado → publicación atómica.

La versión actual tiene varios cuellos de botella y riesgos concretos:
1. La unidad de malla es una columna completa de 16×96×16, no secciones de 16×16×16.
2. El camino de baja calidad permite un único trabajo de malla pendiente; el camino de calidad media/alta crea trabajos `std::async` y los espera en la misma llamada, lo que puede bloquear el hilo que actualiza la escena.
3. Cada sustitución de malla crea VAO/VBO nuevos y elimina los anteriores tras la carga correcta. Es seguro como staging, pero genera churn de recursos y picos de memoria en móviles.
4. El streaming mantiene las columnas generadas en `chunks_`; `RequestGenerateAround` reemplaza la cola pendiente, pero los trabajos ya iniciados pueden terminar fuera de la zona solicitada y `PumpChunkGeneration` acepta esos resultados. No hay una política completa de descarga/evicción con persistencia por columna.
5. La regla de oclusión se reduce a un booleano de bloque opaco completo, más una excepción de bloques transparentes idénticos. No representa cobertura por cara ni las formas de oclusión de bloques parciales.
6. El mesher Rust actual trabaja en toda la altura de 96 bloques y crea mapas/máscaras dinámicas por llamada. Solo tenía pruebas pequeñas; no había una prueba de equivalencia exhaustiva contra un oráculo de caras.

Estos puntos explican el lag de exploración y pueden dejar resultados antiguos en pantalla durante colas largas. Los defectos de caras también requieren pruebas de geometría e invalidación antes de cambiar culling a ciegas.

## Auditoría del código Minefade

### `VoxelWorld.cpp` / `VoxelWorld.h`
- `BuildMesh` construye la malla de la columna completa, de Y=0 a Y=95.
- `SetBlock` invalida la columna y, si la edición está en el borde X/Z, invalida la columna vecina. La idea es correcta para culling geométrico simple, pero no cubre todavía dependencias por secciones, iluminación/AO ni formas de oclusión por cara.
- `InvalidateChunkMesh` incrementa una revisión de columna. Los resultados asíncronos se comparan con la revisión de la columna objetivo.
- El camino de una sola malla copia snapshots del chunk y cuatro vecinos y mantiene un único `pendingMeshBuild_`. La revisión objetivo evita publicar algunas mallas obsoletas, pero el sistema no tiene todavía un token de mundo + revisión por sección + revisiones de vecinos.
- El camino por lotes usa `std::async` para crear workers y espera a que todos terminen en la llamada a `BuildMesh`; eso no es un pool persistente y puede trasladar el coste al hilo de actualización.
- `RequestGenerateAround` limpia la cola no iniciada, pero no cancela trabajos en vuelo. `PumpChunkGeneration` incorpora sus resultados sin comprobar si siguen dentro de la región solicitada.
- No hay descarga de columnas de `chunks_` en el streaming normal. El caché de mallas sí se recorta al radio, pero el almacenamiento voxel de las columnas generadas sigue creciendo.

### `render.rs` Rust
- El greedy mesher produce geometría opaca de columna completa con un halo horizontal de un bloque.
- La clasificación de bloques opacos llega desde C++ como un bit; no hay un contrato de oclusión por cara.
- La máscara se crea con `Vec` por plano y el lookup usa `HashMap` por malla. Son correctos como prototipo, pero conviene sustituirlos por tablas compactas y scratch reutilizable por worker.
- Las pruebas existentes cubrían un cubo, dos cubos contiguos y un vecino en el borde. No cubrían patrones aleatorios, cavidades, bloques de distinto material, seis orientaciones, ni consistencia entre las caras emitidas y las caras realmente expuestas.

### `WorldMeshRenderer.cpp`
- La carga GPU se limita por cantidad de chunks, bytes y tiempo aproximado.
- La sustitución de dos pases es atómica: conserva la pareja anterior si falla la nueva carga. Esto evita agujeros transitorios, pero también conserva la malla antigua mientras espera una carga posterior.
- Cada reconstrucción reserva nuevos VAO/VBO y luego destruye los anteriores. Para un renderer móvil conviene pasar a arenas por región/pase o buffers reutilizables con doble staging controlado.
- El renderer recorre todos los chunks activos y solo aplica frustum culling AABB. No hay grafo de visibilidad/occlusion culling entre secciones.

## Qué tomar de las referencias adjuntas

### Minerust (MIT)
Patrones útiles observados en `src/world/terrain.rs` y `src/world/loader.rs`:
- snapshots de subchunk explícitos, con versión de malla y halo de vecinos;
- datos de lectura copiados para que el worker no lea el mundo mutable;
- cola de generación con prioridad, deduplicación y límite de pendientes;
- resultados entregados al hilo propietario, en vez de modificar el renderer desde workers;
- meshing de subchunks y pases separados para terreno opaco/agua;
- versiones de malla para detectar resultados que ya no corresponden al mundo.

### voxel-engine (MIT)
Patrones útiles observados en `src/mesh/CulledMesher.cpp`, `src/mesh/BinaryGreedyMesher.cpp`, `src/app/ChunkStreamer.cpp`, `src/world/World.cpp` y sus tests:
- separa ocupación opaca, cutout y fluidos; no usa un solo booleano para todos los materiales;
- usa un halo de vecinos y una representación plana de trabajo para reducir consultas indirectas;
- invalida las secciones tocadas por una edición y las secciones vecinas afectadas por iluminación/AO;
- limpia la marca dirty antes de enviar el trabajo, para que una edición concurrente vuelva a marcarla;
- mantiene un pool fijo de tareas y un hilo de upload separado;
- si el upload no puede almacenar una malla, vuelve a marcar esa sección dirty en vez de perder la actualización;
- tiene tests para las seis caras, caras compartidas, vecinos de sección y equivalencia de área entre mesher simple y greedy.

### Sodium (PolyForm Shield)
Se usa como referencia arquitectónica, no como código para copiar/redistribuir:
- separación de `RenderSectionManager`, `ChunkBuilder`, `LevelSlice`, `ChunkBuildOutput` y carga GPU;
- snapshots de lectura thread-safe;
- scheduling por prioridad y presupuestos de upload;
- invalidación de resultados de culling asíncronos si la cámara/estado ya cambió;
- frustum culling y occlusion culling por grafo de secciones;
- buffers/arenas regionales para reducir llamadas y asignaciones.

### Minecraft Java 1.12.2 / Forge
Métodos y conceptos a reproducir correctamente, no necesariamente sus clases:
- `RenderChunk.rebuildChunk`: compila el volumen de 16×16×16 y genera los buffers por capa.
- `Block.shouldSideBeRendered`: decide una cara según el estado del vecino y la forma/bounds del bloque; no equivale a preguntar solo si el vecino tiene un flag opaco.
- `Block.getBlockFaceShape` / `isOpaqueCube`: información de forma de cara y oclusión.
- `VisGraph.computeVisibility`: conectividad entre caras de una sección para no visitar/renderizar regiones que no son alcanzables.
- `ChunkRenderDispatcher` / `ChunkRenderWorker`: cola de compilación, workers reutilizables y cola de uploads que se drena desde el hilo con contexto OpenGL.
- `CompiledChunk`: resultado publicado por capas; los pases SOLID, CUTOUT_MIPPED, CUTOUT y TRANSLUCENT deben permanecer separados.

## Diseño propuesto: Render 2.0 estable

### Fase R2-A — corrección verificable de caras
1. Añadir un oráculo de caras unitarias para comparar exactamente la superficie visible con la salida greedy.
2. Definir tres contratos separados: emite cara, ocluye cara y capa/material.
3. Introducir máscara de oclusión de seis caras para cubos completos y máscaras de cobertura para slabs, escaleras, paneles, vallas y trapdoors; si no hay datos de forma fiables, no ocultar (fallo conservador).
4. Separar SOLID, CUTOUT y TRANSLUCENT/FLUID. El agua solo se oculta por agua compatible y sólidos; el cristal no oculta el sólido que hay detrás.
5. Validar orientación, winding, UV, tile y límites entre chunks en las seis direcciones.

### Fase R2-B — secciones y versiones
1. Dividir cada columna 16×96×16 en seis secciones 16×16×16.
2. Crear snapshot 18×18×18 por sección (o halo equivalente), con estados de bloque y material inmutables.
3. Mantener `world_epoch`, `section_revision` y revisiones del halo; el resultado solo se publica si todas coinciden.
4. Marcar dirty por sección y propagar a vecinos solo cuando una edición toca el borde; propagar también dependencias de luz/AO cuando se implementen.
5. Publicar una malla vacía como resultado válido: romper el último bloque debe borrar también el buffer antiguo.
6. Mantener la malla anterior hasta que todas las capas nuevas estén listas; después intercambiar el conjunto completo en el hilo GL.

### Fase R2-C — scheduler y streaming
1. Sustituir `std::async` por pool persistente acotado, con cola de prioridad por distancia y urgencia de edición.
2. Deduplicar trabajos por sección; cancelar trabajos no iniciados al cambiar de región.
3. Rechazar resultados de generación fuera de la región actual.
4. Diseñar descarga segura con persistencia por columna antes de expulsar datos editados; no borrar chunks modificados solo para limitar RAM.
5. Medir y limitar backlog, bytes de snapshots y tiempo de meshing por frame.

### Fase R2-D — upload y draw
1. Sustituir VBO por chunk por arenas de vértices/índices por región y capa, con free-list y compactación diferida.
2. Mantener presupuesto de upload por tiempo y bytes, priorizando chunks cercanos y ediciones del jugador.
3. Usar vertex formats compactos (coordenadas locales, normal/face empaquetada, material entero, UV local) y separar streams de posición/atributos donde la GPU móvil lo beneficie.
4. Agrupar draws por región/capa y evitar cambiar de framebuffer/pipeline innecesariamente en GPUs tile-based.
5. Añadir frustum culling conservador; incorporar occlusion graph por sección solo después de probar que nunca elimina superficies visibles.
6. Mantener el fallback C++ hasta que pruebas y mediciones en ARM64 real demuestren equivalencia.

### Fase R2-E — diagnóstico y aceptación
- Contadores por frame: secciones dirty, jobs pendientes/en vuelo, jobs obsoletos descartados, caras antes/después de greedy, bytes CPU/GPU, uploads, errores GL y tiempo de generación/meshing/upload.
- Reproducciones deterministas: romper/poner en las seis caras, editar bordes y esquinas, cruzar chunk, girar cámara durante rebuild, cargar/guardar, moverse rápido, volver a una zona ya visitada.
- Criterios de aceptación: cero caras fantasma, cero caras faltantes en las pruebas de referencia, ningún resultado viejo publicado, memoria estable tras explorar durante varios minutos y frametime sin picos causados por generar/compilar/subir chunks.

## Orden de implementación

No conviene activar más culling ni más LOD antes de que R2-A y R2-B pasen. Primero se demuestra la geometría, después se mejora el scheduler y por último se optimiza la GPU. La optimización no debe ocultar errores de corrección.

## Licencias de las referencias

- Minerust y voxel-engine indican MIT: se pueden estudiar y reutilizar fragmentos cumpliendo sus avisos.
- Sodium incluido indica PolyForm Shield: se toma como referencia técnica, no se copia código.
- Voxy declara todos los derechos reservados/no redistribuir: no se copia.
- Caustica y Fluorite tienen licencias propias: no se incorpora código sin verificar sus condiciones.
- Meshelium e ImmediatelyFast incluyen LGPL-3.0: cualquier reutilización requeriría cumplir sus obligaciones.
- Iris declara dependencias/licencias incompatibles en su archivo de avisos: no se copia.
