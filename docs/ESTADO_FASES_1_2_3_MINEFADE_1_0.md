# Estado de las fases 1, 2 y 3 — Minefade 1.0

Fecha de actualización: 2026-12-12
Rama: `release/1.1.5-repository-refresh`

Este documento registra el estado real. Una fase solo se marca como terminada cuando su código, pruebas y validación Android correspondientes han pasado.

## Fase 1 — diagnóstico y estabilidad de entrada

### Hecho
- Inspeccionados el arranque Android, EGL/GLES, JNI, inicialización del motor, carga de mundo y primer upload de malla.
- Corregido el log nativo de RmlUi que tenía un marcador de formato sin argumento.
- Corregido el cálculo de coordenadas de pulsación del botón pausa para usar los límites de ventana Android.
- Añadida una prueba preventiva para el log de RmlUi y pruebas del smoke test de pausa.
- Documentado que un run anterior alcanzó `WORLD_ENTRY_READY`; su fallo posterior era la interacción de pausa, no la generación del mundo.

### Validación pendiente
- El smoke test actual debe confirmar entrada, pausa, reanudación, salida y reentrada a mundo guardado en emulador Android.
- El APK candidato anterior fue firmado y verificado, pero su paso de emulador fue cancelado al entrar nuevos commits. No cuenta como aceptación final.

## Fase 2 — recursos y sistema de mods existente

### Hecho
- No se creó un segundo gestor ni una nueva versión de MFMod.
- Corregida la lectura del marcador `.enabled` para los overrides de sonido, manteniendo compatibilidad heredada.
- Corregida la carga de entidades MFMod sin textura externa: el renderer puede usar los colores por cara que ya almacena MFModel v1.
- Ampliado el compilador existente `tools/mfmodelc.py` para convertir:
  - expresiones matemáticas Bedrock limitadas y seguras a keyframes muestreados;
  - keyframes `pre/post`, Catmull-Rom y step;
  - UV de cubo Bedrock [u,v] a seis caras;
  - texturas PNG/TGA a RGBA mediante `--texture-image`.
- Añadidas pruebas preventivas de activación de audio, fallback de textura, expresiones, interpolación y UV.
- SP2 Full Experience se conserva como referencia técnica principal, SP1 como comparación y SP0 como auxiliar.

### Pendiente
- Resolver las referencias reales de geometría, textura, clips y controladores de las entidades seleccionadas de Action Stuff.
- Completar la conversión y validación visual de al menos una entidad y su conjunto de animaciones en Android.
- Adaptar el atlas de bloques completo y sus IDs/UV sin romper mundos guardados.
- Integrar los sonidos compatibles con conversión real OGG/WAV, y revisar partículas, materiales y UI según capacidad del motor.
- Los recursos de Oreville Studios no se copian al repositorio público ni al APK distribuible sin una autorización de redistribución comprobada. El código de conversión sí permanece en Minefade.

## Fase 3 — rendimiento, estabilidad y entrega

### Base existente verificada en el código
- Meshing con snapshots inmutables y rechazo de resultados obsoletos.
- Mesher greedy Rust y pruebas de equivalencia de caras.
- Presupuestos de upload por número de chunks, bytes y tiempo.
- Caché GPU con límite de memoria y expulsión de chunks lejanos.
- Upload transaccional de pases opacos y transparentes.
- LOD opcional, frustum culling conservador y métricas de frametime p50/p95/p99, CPU/GPU y memoria.
- Pruebas de regresión para framebuffer, shaders, límites GPU, streaming y minimapa.

### Aceptación pendiente
- Suite completa Python/Rust/C++ sobre el commit final.
- APK Release firmado, package/version/certificate y SHA-256 comprobados.
- Smoke test Android de entrada a mundo, controles, pausa, reanudación, salida y reentrada.
- Prueba sostenida de exploración en ARM64 real para medir memoria y estabilidad; el emulador por sí solo no certifica rendimiento en el teléfono del usuario.
- Entregar el APK únicamente después de que la validación Android termine correctamente.

## Workflow actual

La última compilación se sigue en GitHub Actions:
https://github.com/1cristian10lzzz-pixel/Minefade-1.0/actions

No se declara terminada ninguna aceptación que siga pendiente en este documento.
