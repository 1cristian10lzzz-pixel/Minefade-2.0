# Reinicio controlado de Minefade 1.x sobre la baseline 1.0.0

## Principios
- La compilación 782 y el commit bc4320a37450c0133d0cf33b328d2cfb34a4428f son la baseline inmutable.
- No reescribir el historial ni borrar el repositorio por impulso. Primero inventariar dependencias, recursos, licencias, formatos y uso real.
- Rust será el núcleo de lógica portable; Java queda solo donde Android exige ciclo de vida, permisos, SAF, superficie y JNI. C++/GLES se retira gradualmente, solo tras reemplazo y pruebas equivalentes.
- Cada cambio debe incluir pruebas, documentación y APK ARM64/ARMv7. El versionCode siempre aumenta.
- La rama minefade-1.0.0-next es de integración; no se convierte en main sin revisión y pruebas.

## Fase A — Recuperación de la baseline y calidad de entrega
1. Inventario completo del árbol y clasificación: producción, pruebas, documentación, herramientas, assets, generado y obsoleto.
2. Reproducir MF-001 con logs por PID, tombstones y pruebas ARM reales; resolver arranque antes de añadir carga.
3. Corregir el smoke test para diferenciar instalación, actividad visible, proceso vivo, ANR y crash.
4. Añadir pruebas de versionado, ABI, manifiesto, permisos, carga de bibliotecas y compatibilidad Android 12.
5. Auditar mundos MFVOX, copias de seguridad, recuperación ante cierre y migraciones.
6. Completar importación MFMod v1 de extremo a extremo: SAF, staging, validador Rust, lockfile, commit atómico y rollback.
7. No retirar código Java/C++ hasta que el sustituto Rust pase pruebas diferenciales.

## Fase B — Motor Rust y rendimiento
1. Perfilar el cuello de botella real antes de reescribir.
2. Mover scheduler de chunks, generación determinista, meshing, culling, inventario y sistemas de entidades a Rust por contratos versionados.
3. Renderer móvil: greedy meshing correcto, máscaras de oclusión para formas parciales, snapshots versionados, cancelación de trabajos obsoletos y publicación GPU atómica.
4. Presupuestos CPU/RAM/GPU, LOD selectivo, streaming de recursos, control térmico y telemetría de FPS/jank.
5. Pruebas de geometría oracle, semillas doradas, coordenadas negativas, chunks de borde y mundos largos.

## Fase C — Juego completo y expansión
1. Worldgen: altura Y=-72..144, cuevas, minerales, ríos, lagos, montañas, llanuras, biomas y estructuras con generación versionada.
2. Interfaz: hotbar con icono/cantidad, inventario completo, fabricación desde mesa, búsqueda/filtros y pausa funcional.
3. Combate por toque al objetivo, reacciones de impacto, recogida de animales agachado + toque.
4. Modelos, rigs, animaciones, audio ambiental/footsteps por material, agua, iluminación y sombras ajustables a móvil.
5. Mods declarativos: bloques, objetos, entidades, modelos, texturas, estructuras, recetas, sonidos, biomas e interfaces con IDs namespaced y límites de seguridad.
6. LAN: sesiones, descubrimiento, transporte y sincronización autoritativa con límites de paquetes y reconexión.

## Criterio para cada APK
- Compilación Gradle y apksigner correctas.
- ABI ARM64 y ARMv7 verificadas.
- Tests Python/Rust/C++ verdes.
- Instalación, primer arranque, segundo arranque, crear/guardar/cargar mundo y pausa/resume probados.
- En caso de fallo: conservar APK, logs, tombstones, SHA y entrada en ERROR_LEDGER_1_X.md.
