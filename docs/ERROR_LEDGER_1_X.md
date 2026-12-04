# Registro maestro de errores y correcciones — Minefade 1.x

Este registro conserva fallos observados, hipótesis, cambios y pruebas. Una hipótesis nunca se marca como causa confirmada sin evidencia reproducible.

| ID | Área | Error observado | Evidencia / causa confirmada | Corrección aplicada | Estado / prueba pendiente |
|---|---|---|---|---|---|
| MF-001 | Arranque Android | El job 782 no encontró PID de Minefade 20 s después de iniciar MainActivity. | El APK se instaló y ActivityManager registró el lanzamiento. Logcat capturó inicio de proceso y "Skipped 1070 frames"; no se capturó una excepción fatal atribuible a Minefade en el extracto disponible. Causa raíz aún desconocida: puede ser bloqueo/lentitud de inicialización, salida nativa o limitación del emulador software. | Ninguna corrección se atribuye todavía. Se conserva el logcat del artefacto Minefade-emulator-diagnostics-782. | ABIERTO. Reproducir con logcat filtrado por PID, tombstones, debuggerd, dumpsys activity y prueba en dispositivo ARM real. |
| MF-002 | CI Android | El job completo queda en fallo aunque el APK ARM se compile y verifique. | En ejecución 782, tests Python/Rust/C++ y APK CI pasaron; falló exclusivamente el paso de instalación/arranque x86_64. | Separar estado de compilación de estado de smoke test; mejorar captura de diagnóstico para distinguir crash, ANR, cierre voluntario y arranque lento. | EN INVESTIGACIÓN. No silenciar el fallo ni convertirlo en éxito artificial. |
| MF-003 | Renderer / chunks | Históricamente se reportaron caras fantasma, caras faltantes y tirones al generar chunks. | Reporte del usuario; no se ha adjuntado aún una reproducción determinista para esta baseline. La rama contiene correcciones previas de snapshots/versiones y publicación de mallas. | Mantener pruebas geométricas de oclusión, revisiones de chunk y publicación transaccional como requisitos. | PENDIENTE DE AUDITORÍA Y PRUEBAS EN DISPOSITIVO. |
| MF-004 | Inventario / mods / mundos | Riesgo de incompatibilidad al migrar formatos y contratos heredados. | La documentación de Fase 1 identifica loaders históricos, importación SAF, migraciones y validación MFVOX como pendientes. | Mantener los formatos antiguos solo para importación; migraciones versionadas con backup y rollback antes de retirar compatibilidad. | PENDIENTE. |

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
