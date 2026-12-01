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
