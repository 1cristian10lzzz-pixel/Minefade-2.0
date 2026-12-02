# Auditoría de Minefade 2.4.6

Estado: revisión estática del código de `main` (commit `6275b902f9c5f36d69591656f79c4d9e7d415cee`). No equivale a una compilación ni a una prueba en dispositivo físico.

## Hallazgos confirmados

1. **Publicación de APK rota para tags:** `build-apk` publica `Minefade-2.0-APK-${github.run_number}`, pero `draft-prerelease` descarga `Minefade-1.0.0-APK-${github.run_number}`. El nombre debe ser idéntico en ambos jobs.
2. **Cobertura de runtime incompleta:** el workflow actual compila APK y ejecuta pruebas Python/Rust/C++, pero no ejecuta instalación y arranque Android en emulador; tampoco prueba GPU Mali ni tacto en dispositivo físico.
3. **Limitaciones de renderer ya reconocidas:** la auditoría 2.4.5 declara pendiente la oclusión parcial entre formas distintas, el scheduler persistente/deduplicado de chunks, la cola priorizada de subidas GPU, el fallback de transparencia y el streaming/expulsión segura de chunks.
4. **Mundo grande:** los chunks de bloques permanecen residentes y el guardado limita el mundo a 4.096 chunks. No se deben expulsar chunks hasta disponer de guardado por regiones y recarga segura.
5. **Entidades:** la reconstrucción frecuente de mallas y la falta de instancing/actualización incremental pueden escalar mal con muchos mobs y objetos.
6. **Agua e iluminación:** el estado documentado es de efectos visuales y sombras de contacto; no es simulación hidráulica completa ni shadow mapping.
7. **LAN:** existe descubrimiento/conexión local, pero necesita matriz de pruebas de dos dispositivos, pérdida de conexión, compatibilidad de versiones y contenido de mods.

## Herramientas y aplicabilidad

- **Arm Performance Studio** agrupa Streamline, Frame Advisor, RenderDoc para Mali y Mali Offline Compiler. Es la opción prioritaria para perfilar el ZTE A7050/Mali, pero requiere instalar la aplicación de escritorio compatible y conectar un dispositivo; no se puede instalar desde el repositorio ni dentro del APK.
- **cargo-flamegraph** y **samply** se pueden instalar en el runner Rust y usar con perfiles reproducibles; los permisos de `perf` pueden limitar el muestreo en CI.
- **Android Performance Tuner** requiere instrumentación y decisión de privacidad/telemetría antes de integrarlo.
- **ADPF** y **Memory Advice API** son APIs Android que requieren implementación en código y pruebas térmicas/memoria; no son instaladores independientes.
- **Vulkan Validation Layers** no se aplican al renderer actual, que usa OpenGL ES 3. Solo tienen sentido si se crea un backend Vulkan.

## Limpieza de GitHub

El repositorio no publica Releases ni tags en este momento. Hay múltiples ramas y PR abiertos; no deben borrarse automáticamente porque varias contienen cambios no integrados. Se conserva todo el historial y las ramas con trabajo pendiente.

## Criterios para cerrar la mega actualización

- Corregir la transferencia del artefacto entre jobs y añadir una prueba que compare los nombres.
- Instalar herramientas portables en CI (cargo-llvm-cov, cargo-machete, cargo-flamegraph, samply y Cppcheck) y publicar informes como artefactos.
- Ejecutar pruebas Python, Rust, C++, Android build, instalación/arranque de emulador y pruebas físicas ARM64/ARMv7.
- Implementar mejoras del renderer sobre snapshots inmutables y mantener OpenGL en el hilo EGL.
- No borrar ramas/commits sin confirmar que el trabajo está integrado o duplicado y que no son cabeza de un PR abierto.
- No declarar APK disponible hasta verificar el artefacto generado y su checksum.
