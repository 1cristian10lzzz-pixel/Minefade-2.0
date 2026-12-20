# Minefade 1.0.0 — baseline congelada

- Versión Android: 1.0.0
- versionCode: 38
- Commit de origen: bc4320a37450c0133d0cf33b328d2cfb34a4428f
- Rama de origen: minefade-phase1-mfmod-v1-complete
- Ejecución CI: 782 (4 dic 2026)
- Artefacto: Minefade-1.0.0-APK-782
- APK CI: debug, ABI arm64-v8a + armeabi-v7a
- APK extraído: 23.879.349 bytes (23,88 MB decimales / 22,77 MiB)
- SHA-256 del APK: 592504226536f6dbdcba5be2213eea572408b4949b5020118b234231c84e97ee
- Verificación apksigner y generación de checksum: correctas en CI.
- Compilación ARM64/ARMv7: correcta.
- Pruebas Python, Rust y C++: correctas.
- Prueba de arranque en emulador x86_64/API 35: fallida; no se observó PID de la aplicación 20 s después del lanzamiento.

Esta es la base de continuidad de Minefade 1.x. No implica que el APK sea una release estable ni que haya superado una prueba en un teléfono físico. El APK original y su commit deben conservarse sin modificaciones.

## Regla de continuidad

Toda actualización parte de esta línea 1.0.0 y aumenta versionCode. Los cambios se hacen en ramas de trabajo; no se sobrescribe ni se reescribe el commit de baseline. La línea 2.4.x queda fuera de esta evolución y no se mezclan sus archivos sin auditoría de compatibilidad.
