# Minefade — línea de desarrollo 1.x

**Baseline:** Minefade 1.0.0 · Android versionCode 38 · commit bc4320a37450c0133d0cf33b328d2cfb34a4428f.

Este repositorio mantiene el juego voxel nativo para Android. La línea 1.x continúa desde la compilación CI 782 como baseline; no se mezcla con la línea 2.4.x.

## Estado real de la baseline
- APK CI debug ARM64 + ARMv7 compilado y verificado por apksigner.
- Pruebas Python, Rust y C++: correctas en la ejecución 782.
- Prueba automática de arranque x86_64/API 35: fallida porque no se encontró el PID de Minefade tras 20 segundos. La causa raíz no está confirmada.
- No existe todavía una release estable firmada ni validación física completa.

## Documentos principales
- [Baseline 1.0.0](docs/BASELINE_1_0_0.md)
- [Registro de errores y correcciones](docs/ERROR_LEDGER_1_X.md)
- [Plan de reconstrucción y mejoras](docs/REBUILD_PLAN_1_X.md)
- [Plan técnico de tres fases](docs/PHASES_MINEFADE_1_0.md)
- [Versionado y contratos](docs/RELEASE_VERSIONING_1_0.md)
- [Especificación MFMod v1](docs/MFMOD_V1_SPEC.md)

## Arquitectura objetivo
- **Rust:** lógica portable, validación, simulación y subsistemas migrados con ABI C versionada.
- **Java/Kotlin Android:** ciclo de vida, permisos, SAF, superficie y puente JNI cuando sea imprescindible.
- **C++ / OpenGL ES:** compatibilidad temporal donde aún no exista sustituto Rust verificado; no retirar hasta superar pruebas diferenciales.

## Reglas de desarrollo
1. Cada APK parte de la baseline 1.0.0 y aumenta versionCode.
2. Cada cambio incluye pruebas automatizadas y APK ARM64/ARMv7.
3. Los mundos se migran con backup, checksum, validación y rollback.
4. Los mods se validan como datos declarativos; no ejecutar código nativo de mods.
5. No borrar archivos hasta demostrar que no son usados por build, runtime, herramientas o documentación.
6. Un build exitoso no equivale a una app funcional; el arranque y los flujos de juego deben probarse.

## Descargas
Los APK de CI están en [GitHub Actions](https://github.com/1cristian10lzzz-pixel/Minefade-2.0/actions). Busca el artefacto Minefade-1.0.0-APK-* de la ejecución que corresponda al commit deseado. Los artefactos debug no son releases firmadas para distribución.
