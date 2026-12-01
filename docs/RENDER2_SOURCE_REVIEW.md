# Auditoría de fuentes y arquitectura — Minefade Render 2.0

## Alcance del archivo recibido

El ZIP contiene 17 repositorios/paquetes comprimidos y aproximadamente 6.300 archivos extraídos. La inspección inicial clasificó fuentes, shaders, configuraciones y licencias. Se revisaron con prioridad los módulos de renderizado, mallas, culling, streaming, shaders y almacenamiento de geometría de Minerust, voxel-engine y Sodium; los demás paquetes se clasificaron por función y licencia antes de considerar cualquier reutilización.

Esta revisión no afirma que se hayan leído literalmente todas las líneas de los aproximadamente 700.000 renglones de código agregados: la revisión detallada se concentra en los subsistemas que pueden trasladarse al motor de Minefade sin romper Android, GLES ni los formatos actuales.

## Hallazgos por referencia

### Minerust (Rust, wgpu; licencia MIT)

Aporta la referencia más directa para una arquitectura Rust:
- Mallas de vóxeles construidas fuera del hilo gráfico.
- Resultados versionados para descartar trabajos obsoletos.
- Quads empaquetados y lectura de vértices desde shaders.
- Arenas GPU compartidas con asignación y compactación.
- Culling por frustum y oclusión Hi-Z.
- Listas de visibilidad y dibujo indirecto cuando el hardware lo permite.
- Rutas separadas para terreno opaco y agua transparente.
- Métricas de GPU y herramientas de diagnóstico.

Límites detectados en su propio README/documentación:
- Es un proyecto experimental y usa wgpu 30, no el backend GLES del Minefade actual.
- El LOD 2×2×2 se genera y almacena, pero no se dibuja porque faltan uniones entre niveles.
- El terreno lejano conserva la resolución de bloques; no es una reducción geométrica real.
- El servidor TCP descrito es una base temprana, no una simulación autoritativa completa.

Conclusión: reutilizar los principios de diseño y contrastar cada algoritmo; no copiar su pila wgpu completa ni activar su LOD inacabado.

### voxel-engine (C++20, OpenGL 4.6; licencia MIT)

Aporta:
- Binary greedy meshing mediante máscaras de ocupación.
- Secciones con paletas comprimidas.
- Quads compactos en SSBO y expansión desde el ID de vértice.
- Arenas de mallas por sección.
- Ring buffers para datos por frame.
- Trabajadores separados para generación y meshing.
- Separación de geometría transparente y opaca.

Límites:
- Está dirigido a Linux/GCC/OpenGL 4.6 y no es una base portable directa para Android GLES 3.
- Sus cifras de rendimiento corresponden a RTX 3060 y no se deben extrapolar a teléfonos.
- Su sistema de secciones y altura de mundo no coincide con la estructura de Minefade.

Conclusión: el binary greedy mesher, la compresión y la gestión de buffers son candidatos de adaptación, no una sustitución directa del mundo actual.

### Sodium 0.9.2 (Java, Minecraft; Polyform Shield)

Referencia útil para:
- Minimizar trabajo de CPU por sección.
- Evitar reconstrucciones innecesarias.
- Separar etapas de terreno y renderizado.
- Controlar memoria y compatibilidad por capacidades.

No se copiará código fuente de Sodium al núcleo de Minefade: su licencia Polyform Shield no es una licencia permisiva para incorporar código arbitrariamente en este proyecto.

### Iris, ImmediatelyFast, Caustica, Fluorite y Meshelium

Son referencias de integración de shaders, pases, efectos, renderizado de entidades y reducción de sobrecarga de UI. Sus repositorios usan LGPL-3.0 o componentes de terceros con licencias propias. No se incorporan archivos fuente directamente en esta etapa; se extraen requisitos arquitectónicos y se mantiene el inventario de avisos de terceros.

### Voxy

Su licencia indica expresamente que no se redistribuya. No se copiará ni adaptará su código. Solo se considera el concepto general de representación de terreno distante, sin reutilizar implementación ni assets.

### Fornax, SmartEntityOptimizer y Radiance

Se clasifican como referencias auxiliares de pipeline, optimización de entidades y efectos. Antes de reutilizar cualquier archivo concreto deben revisarse sus avisos y dependencias. No son una sustitución del renderer móvil.

## Arquitectura objetivo de Render 2.0

1. **Rust Core**
   - Validación de datos geométricos y cámaras.
   - Culling de AABB/frustum.
   - Scheduler de chunks y prioridades de actualización.
   - Greedy meshing y generación de mallas en workers.
   - Selección de LOD solo cuando existan mallas y stitching verificados.
   - Presupuestos de memoria y subida por frame.
   - Métricas de CPU/GPU y diagnóstico.

2. **Adaptador Android GLES**
   - Conserva EGL, creación y destrucción de recursos GPU y llamadas GLES.
   - Recibe lotes y descriptores de malla del núcleo Rust.
   - Gestiona pérdida/restauración de contexto.
   - Mantiene fallback para dispositivos sin extensiones/capacidades opcionales.

3. **Pases gráficos**
   - Terreno opaco/cutout.
   - Transparencias y agua con ordenación estable.
   - Entidades/modelos y animaciones.
   - Iluminación, sombras y cielo.
   - UI y composición final.

4. **Capacidades opcionales**
   - Hi-Z, compute y dibujo indirecto solo si el dispositivo anuncia las capacidades requeridas.
   - Ruta GLES 3.0 conservadora si no hay compute.
   - Vulkan como backend futuro separado, no requisito de arranque.

## Cambio ya incorporado

En la rama `phase2-mods-lan-rust`:
- Se añadió `rust-core/src/render.rs`.
- El núcleo Rust implementa culling conservador de AABB contra seis planos, normaliza planos, aplica margen limitado y falla de forma segura hacia visible ante datos inválidos.
- Se añadió selección LOD condicionada por una máscara de disponibilidad; todavía no se activa en el dibujo.
- Se exportó la función por ABI C.
- `WorldMeshRenderer.cpp` delega en Rust las cuatro decisiones de visibilidad que antes resolvía directamente el código C++.
- Se añadieron pruebas unitarias de interior, exterior, intersección, planos no normalizados, datos inválidos y disponibilidad LOD.

**Límite actual:** la creación de buffers, subida de vértices, shaders y draw calls siguen en GLES/C++. Esto es una primera integración del núcleo Rust, no el renderer completo migrado.

## Fase 1 — estado y cierre pendiente

La rama de fundación Rust y su revalidación tienen CI verde en los workflows consultados. Las pruebas automatizadas incluyen regresiones de colisión, datos no finitos, runtime y layout de las estructuras ABI.

No se puede marcar la fase 1 como completamente cerrada todavía:
- falta medir baseline y comparar tiempos de frame, memoria y streaming en dispositivos Android físicos;
- falta verificar inicio, pausa/reanudación EGL y renderizado en ARM64 y ARMv7 físicos;
- falta formalizar y probar el contrato de eventos runtime entre Rust y adaptadores;
- los PR #18 y #19 siguen abiertos y son candidatas solapadas; no se fusionan automáticamente.

## Fase 2 — trabajo que sigue pendiente

- Migrar a Rust el grafo de dependencias, ciclos, versiones mínimas y conflictos de recursos.
- Verificar el instalador ZIP Rust con CI y ampliar pruebas adversariales; migrar también actualización/eliminación de paquetes.
- Migrar framing TCP, mensajes, colas y ciclo de sesión a Rust.
- Mantener NSD/mDNS, permisos y ciclo de vida Android como adaptadores de plataforma.
- Añadir pruebas de dos clientes, reconexión, desconexión, paquetes malformados y cambios simultáneos.
- No retirar Java hasta que todas las rutas sustitutas superen regresión y pruebas reales.

## Investigación de estabilidad — diagnóstico de los fallos observados

### Revisión del renderer de Minefade

El pipeline actual mantiene un único mesh por columna de chunk de 16×96×16. La edición de un bloque marca el mesh afectado (y vecinos horizontales cuando se toca el borde) como dirty, pero antes de este parche `GetChunkMeshViews` seguía publicando la malla cacheada aunque estuviera dirty. El adaptador GLES, por tanto, continuaba dibujando el VBO de la revisión anterior mientras se esperaba el rebuild. Si una subida nueva fallaba, `WorldMeshRenderer::Sync` también conservaba la geometría GPU anterior. Esto explica directamente caras fantasma persistentes o que reaparecen tras romper bloques.

### Corrección ya aplicada en esta revisión

- `GetChunkMeshViews` ya no expone cachés dirty. Cuando cambia un bloque, el renderer deja de recibir esa revisión antigua y retira el VBO obsoleto en el siguiente Sync.
- Si falla la subida de una revisión nueva, `WorldMeshRenderer::Sync` retira también el VBO de la revisión anterior; no la deja dibujándose como si siguiera siendo válida.
- Se añadieron pruebas de regresión: 9 chunks limpios → edición en el chunk central → solo 8 chunks publicables → reconstrucción → vuelven los 9.
- El fallback de geometría C++ se conserva mientras se valida el mesher Rust.

Este comportamiento prioriza la corrección visual: puede aparecer un hueco muy breve mientras se reconstruye un chunk, pero ya no se permite que una malla obsoleta muestre bloques que el mundo ha eliminado. El paso siguiente será dar prioridad inmediata al chunk editado para minimizar ese hueco.

### Lecciones concretas de Minecraft 1.12.2

Se inspeccionaron `RenderChunk.java`, `ChunkCompileTaskGenerator.java`, `ChunkRenderWorker.java`, `ChunkRenderDispatcher.java` y `VisGraph.java` del código descompilado 1.12.2:
- RenderChunk reconstruye una sección de 16×16×16, no toda la altura de la columna. Minefade debe dividir sus 96 bloques en seis secciones verticales.
- La tarea tiene estados explícitos PENDING → COMPILING → UPLOADING → DONE y puede cancelarse al mover/reasignar un RenderChunk.
- El trabajo CPU se ejecuta en workers persistentes y las tareas se priorizan por distancia; la subida GLES/GL se procesa por separado.
- La captura de datos de render usa un borde de un bloque alrededor de la sección (`ChunkCache`) para que el culling de caras no suponga que fuera de la sección hay aire.
- La geometría publicada solo sustituye la compilada anterior al completar correctamente la etapa de subida.

### Lecciones de Sodium

Se revisaron `RenderSectionManager`, `RenderSection`, `ChunkBuilderMeshingTask` y `LevelSlice`:
- La sección se invalida en la caché de snapshots cuando recibe una actualización.
- La tarea trabaja sobre una copia estable del mundo y tiene puntos de cancelación.
- Resultados de compilación se aceptan solo si son más recientes que lo ya subido o lo que espera subida.
- El manager limita tareas importantes/diferidas y usa presupuestos de tiempo/tamaño de upload; no lanza trabajo ilimitado por frame.
- El renderer mantiene separadas la compilación CPU y la publicación de buffers GPU.

No se copia el código Sodium (Polyform Shield); se adoptan patrones de arquitectura.

### Lecciones de los otros proyectos incluidos en el ZIP

- Minerust: resultados de malla versionados por subchunk, cola de trabajos acotada, deduplicación de solicitudes y snapshots protegidos por lock solo durante la copia.
- voxel-engine: binary greedy meshing con máscaras, halo de vecinos, scratch por hilo, pool de workers persistentes y una arena de mallas que publica una nueva asignación solo después de copiar los datos; las regiones liberadas esperan varios frames antes de reutilizarse.
- OpenGL ES: reescribir un buffer que aún está siendo leído por la GPU puede forzar sincronización; la subida debe usar doble/triple buffer, orphaning o regiones separadas con fences, no escrituras ciegas sobre el mismo rango.

### Causas adicionales de tirones e inestabilidad identificadas

- Las mallas se construyen para 16×96×16; una edición reconstruye seis veces el volumen de una sección de Minecraft 16³.
- La ruta de meshing usa `std::async(std::launch::async)` por lote, creando y destruyendo workers repetidamente durante la exploración.
- La generación de chunks tiene su propio límite de dos trabajos, mientras el meshing crea hasta dos workers adicionales; la competencia de CPU no está coordinada.\n- Antes de esta revisión, los trabajos de generación iniciados antes de mover la cámara podían insertarse al terminar aunque ya quedaran fuera de la nueva ventana. Ahora se descartan por época; esto reduce generación inútil, aunque todavía no descarga chunks antiguos ya residentes.
- La carga GPU crea VAO/VBO por chunk y sube cada reemplazo como recursos nuevos; es segura como publicación transaccional, pero provoca asignaciones frecuentes y picos de memoria.
- Los chunks CPU antiguos no se descargan al alejarse; la memoria del mundo crece durante la exploración. La descarga requiere primero persistencia por regiones para no perder bloques modificados.

### Diseño obligatorio para cerrar Render 2.0

1. Cambiar la unidad de render a sección 16×16×16, seis por columna actual de 96 bloques.
2. Capturar snapshot padded de sección y vecinos, junto con revisión propia y revisiones de vecinos.
3. Scheduler persistente y acotado compartido por generación/meshing, con prioridad por distancia y edición inmediata; cancelar trabajos que ya no son necesarios.
4. Cada resultado llevará `section_key + input_revision + task_generation`; descartar resultados si cualquiera no coincide antes de subir y antes de publicar.
5. Estados de tarea explícitos y publicación atómica CPU→GPU; no conservar geometría obsoleta si el reemplazo falla.
6. Culling por máscara de cara y forma de oclusión, con pases separados opaco/cutout/transparente/fluidos; no inferir que cualquier bloque sólido oculta una cara completa.
7. Arena GPU o buffers por región con doble/triple buffering y fences GLES 3; conservar fallback si una extensión no está disponible.
8. Descarga de chunks lejanos con guardado por regiones, límites de memoria CPU/GPU y cola de carga por cercanía.
9. Pruebas geométricas automatizadas para seis caras, slabs/escaleras/panes/hojas/agua, bordes de chunk/sección, romper/colocar en ráfaga, carga de vecinos en distinto orden y resultados async fuera de orden.
10. Medir en Mali/Android: p50/p95/p99 frame time, CPU mesh ms, upload ms/bytes, cola pendiente, memoria residente y número de chunks/sections.

