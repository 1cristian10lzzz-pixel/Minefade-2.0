# Registro maestro de errores y correcciones — Minefade 1.x

Este registro conserva fallos observados, hipótesis, cambios y pruebas. Una hipótesis nunca se marca como causa confirmada sin evidencia reproducible.

| ID | Área | Error observado | Evidencia / causa confirmada | Corrección aplicada | Estado / prueba pendiente |
|---|---|---|---|---|---|
| MF-001 | Arranque Android | El job 782 no encontró PID de Minefade 20 s después de iniciar MainActivity. | El APK se instaló y ActivityManager registró el lanzamiento. Logcat capturó inicio de proceso y "Skipped 1070 frames"; no se capturó una excepción fatal atribuible a Minefade en el extracto disponible. Causa raíz aún desconocida: puede ser bloqueo/lentitud de inicialización, salida nativa o limitación del emulador software. | Ninguna corrección se atribuye todavía. Se conserva el logcat del artefacto Minefade-emulator-diagnostics-782. | ABIERTO. Reproducir con logcat filtrado por PID, tombstones, debuggerd, dumpsys activity y prueba en dispositivo ARM real. |
| MF-002 | CI Android | El job completo queda en fallo aunque el APK ARM se compile y verifique. | En ejecución 782, tests Python/Rust/C++ y APK CI pasaron; falló exclusivamente el paso de instalación/arranque x86_64. | Separar estado de compilación de estado de smoke test; mejorar captura de diagnóstico para distinguir crash, ANR, cierre voluntario y arranque lento. | EN INVESTIGACIÓN. No silenciar el fallo ni convertirlo en éxito artificial. |
| MF-003 | Renderer / chunks | Caras fantasma de bloques destruidos, caras visibles que desaparecen y caras ocultas que aparecen. | La persona usuaria confirma expresamente que el fallo quedó solucionado en la Release 1.0.2. | Se acepta la corrección como resuelta para la línea base 1.0.2. Se conserva la cobertura de regresión de mallas y límites de chunk para evitar reintroducirlo. | CORREGIDO (confirmado por el usuario). Reabrir únicamente si una versión posterior reproduce el fallo. |
| MF-005 | Streaming / worldgen | Tirones fuertes e inestabilidad al explorar zonas nuevas y generar chunks. | Reporte del usuario. La documentación técnica indica límites de workers y descarte de resultados de ventanas obsoletas, pero no existe aún medición p95/p99 en su teléfono. | Medir generación, meshing, subida GPU y guardado por separado; limitar cola y memoria; priorizar chunks visibles/cercanos y cancelar trabajos obsoletos. | ABIERTO; falta perfil en ZTE A7050/Android 12. |
| MF-006 | Menús / crafting | Pausa descrita como pantalla negra con texto; flujo de fabricación y UI no cumplen el diseño solicitado. | Reporte del usuario; falta matriz visual y de interacción automatizada completa. | Rediseñar con estados reales del motor, navegación accesible y pruebas de interacción; no reemplazar una UI funcional por una maqueta estática. | PENDIENTE. |
| MF-007 | Contenido / mods | Los mods aún no ofrecen el control completo solicitado sobre interfaces, biomas, bloques, armas, armaduras, texturas, entidades, modelos y estructuras. | La especificación MFMod v1 y el plan Fase 1 limitan actualmente el formato a datos declarativos; el registro/activación end-to-end aún tiene puntos pendientes. | Completar registries y APIs de contenido por capacidades, validar recursos y dependencias, y no permitir ejecución arbitraria de código del mod. | PENDIENTE; no prometer soporte que el runtime no tenga. |
| MF-008 | Mundo / biomas | El usuario solicita mayor rango vertical, cuevas, minerales, ríos, lagos, montañas, llanuras y biomas con vegetación propia. | Requisito de producto; no es un fallo de compilación. La cobertura actual debe verificarse contra generationVersion y pruebas golden-seed. | Implementar por etapas con generación determinista, estructuras trans-chunk y migración versionada de mundos. | PENDIENTE. |
| MF-009 | Entidades / audio | Animaciones, reacciones de golpe, sonidos por criatura/material y animación de mano requieren mejora. | Requisitos del usuario; la rama tiene un sistema parcial de entidades, animaciones y assets de audio. | Auditar rigs, clips, blending, tamaños/loops de audio y disparadores; añadir pruebas de recursos y escenas. | PENDIENTE. |
| MF-004 | Inventario / mods / mundos | Riesgo de incompatibilidad al migrar formatos y contratos heredados. | La documentación de Fase 1 identifica loaders históricos, importación SAF, migraciones y validación MFVOX como pendientes. | Mantener los formatos antiguos solo para importación; migraciones versionadas con backup y rollback antes de retirar compatibilidad. | PENDIENTE. |

| MF-010 | Prueba de entrada a mundos | El smoke test 1.0.9 fallaba antes de abrir una partida al no encontrar un nodo de texto JUGAR con clickable=true. | En MinefadeHomeScreen el texto JUGAR es hijo de un FrameLayout pulsable; el texto no recibe el click directamente. El log de CI se detuvo en esa búsqueda y no demuestra un cierre del motor. | La prueba asciende desde el texto al antecesor pulsable y espera la etiqueta accesible «Minefade: partida lista» junto con WORLD_ENTRY_READY emitido tras la inicialización nativa. | EN VALIDACIÓN; requiere crear mundo, volver guardando y reabrir en emulador. El cierre comunicado por el usuario en 1.0.9 sigue requiriendo reproducción física si reaparece. |
| MF-011 | Pruebas de worldgen Rust | Seis pruebas de 1.1.0 seguían exigiendo la antigua selección v1/v2/v3 y el sampler C++ de referencia. | La rama unificó el terreno en Rust V1 y eliminó intencionalmente el dispatch legado y el switch de test. MFVOX001–004 se siguen leyendo; los chunks persistidos no se regeneran. | Se sustituyen las aserciones de texto obsoletas por contratos del generador Rust único, fallback conservador y pruebas nativas de lectura MFVOX003/004 y preservación de bloques guardados. | EN VALIDACIÓN; deben pasar pytest, cargo test, smoke C++ y CI Android en el mismo commit. |

## Plantilla obligatoria para nuevos errores

- ID único:
- Versión / versionCode / commit:
- Dispositivo, Android, ABI y GPU:
- Pasos exactos para reproducir:
- Resultado esperado:
- Resultado observado:
- Logcat / tombstone / stack:
- Causa raíz (confirmada o hipótesis):
- Corrección y archivos modificados:
- Pruebas automatizadas:
- Prueba física:
- Estado: ABIERTO / EN INVESTIGACIÓN / CORREGIDO / REGRESIÓN.

## Política

1. Nunca borrar entradas cerradas; añadir enlaces a regresiones posteriores.
2. Una corrección solo se marca CORREGIDO cuando una prueba reproduce el caso anterior y pasa.
3. Conservar logs y artefactos de fallos junto al ID.
4. Registrar advertencias de compilación por separado de errores funcionales.
5. Nunca etiquetar un APK como estable solo porque Gradle terminó correctamente.
