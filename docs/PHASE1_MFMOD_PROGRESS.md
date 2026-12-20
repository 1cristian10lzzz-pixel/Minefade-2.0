# MFMod — avance de la fase 1

Base inspeccionada el 19 de diciembre de 2026:

- Repositorio: `1cristian10lzzz-pixel/Minefade-1.0`.
- Línea del juego: Minefade `1.1.5`, `versionCode 54`.
- Commit de partida: `5dabcd94ecaba2eb3fee000bc90e6b91191052af` (rama de herramientas 1.1.5, basada en `work/1.1.5-phase1-2-renderer`).
- Rama incremental: `work/1.1.5-phase1-mfmod-integrity`.

## Cambio aplicado

La conversión histórica `.mfmod3 → .mfmod` conserva la capability `resource_overrides`, pero la lista canónica de Rust no la admitía. Eso podía hacer que un paquete histórico válido con `data/overrides.json` fallara al normalizarse. Rust ahora reconoce esa capability. Los paquetes API 1 conservan el comportamiento anterior; para API 2 o superior, `data/overrides.json` exige declarar `resource_overrides`.

Además, el gestor único `ModManager.java` incorpora `data/overrides.json` a la validación de contenido que ya delega en Rust. El validador existente comprueba el tipo de reemplazo, que el objetivo local exista y que la textura esté declarada entre los recursos del paquete. El registro C++ existente sigue consumiendo el mismo archivo; no se añadió ningún cargador ni registro paralelo.

## Compatibilidad y límites

- Se mantiene el paquete canónico `.mfmod`, `format_version: 1`, y la ruta histórica de conversión.
- No se borran mods, mundos ni recursos durante este cambio.
- No se habilitan audio, partículas ni otras categorías que todavía no tengan un consumidor completo en el runtime.
- El APK de esta actualización solo se considera entregable después de compilar, verificar versión/ABI/firma e instalar y abrir en el flujo Android existente.

## Validación pendiente

La rama base ya tenía pruebas Python, Rust y C++ que habían pasado en GitHub Actions. El análisis estático adicional detectó errores Clippy preexistentes en funciones FFI inseguras (documentación `# Safety` ausente y otras advertencias). Las nuevas pruebas y la nueva ejecución Android deben terminar antes de marcar esta parte de la fase 1 como completada.


## Actualización incremental del 19 de diciembre de 2026

La rama 1.1.5 incorpora:
- El constructor/validador/inspector/diferenciador canónico `tools/mfmod.py` para `.mfmod` v1. Reutiliza la versión de Gradle, genera registros de tamaño y SHA-256, comprueba rutas, límites, capacidades, dependencias y compara recursos; Rust continúa siendo el validador final del runtime.
- El adaptador de herramientas histórico `tools/mfmod3.py` obtiene el motor desde `minefadeVersionName` de Gradle, en lugar de una cadena de versión separada.
- Se ha iniciado la extensión de `.mfmodel` 2.0 con bloque `MF2X`, conservando el formato 1.0 y su valor por defecto. Añade metadatos de modo loop/once/hold, capas, prioridad, máscaras, eventos y transiciones, con límites validados.
- El avatar de tercera persona recibe de Rust una pose ampliada para sprint, agachado, caída, aterrizaje, ataque, uso/colocación, comer, esquiva, daño, bloqueo, aturdimiento y muerte. En el juego están conectadas por ahora las acciones que ya existían: ataque, minería/uso, colocación y comer; el resto son canales preparados, no controles de juego terminados.
- El sistema de equipo oculta geometría corporal base donde una armadura equipada ya la cubre. El renderizador de entidades reutiliza buffers por pasada, y el recolector de eventos reconoce marcadores iniciales en tiempo cero.

No se marca ninguna fase como terminada todavía. La importación transaccional aún necesita prueba de integración con mods y mundos reales; la fase 2 necesita escena de poses extremas, primera/tercera persona y LAN; la fase 3 necesita consumidor runtime de eventos, mezcla ponderada real de capas, integración con audio/partículas, secuencias completas de muerte/loot y pruebas visuales de rigs equipados.
