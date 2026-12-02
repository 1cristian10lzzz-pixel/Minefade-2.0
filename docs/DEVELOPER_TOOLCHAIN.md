# Herramientas de diagnóstico y rendimiento de Minefade

Base de esta guía: Minefade 2.4.6, Android `versionCode 37`, renderer OpenGL ES 3, núcleo Rust con integración C ABI y motor nativo C++20.

## Estado real de instalación

Las herramientas portables que pueden ejecutarse en CI se instalan en cada ejecución del workflow `.github/workflows/performance-analysis.yml`: `cargo-llvm-cov`, `cargo-machete`, `cargo-flamegraph`, `samply` y `Cppcheck`. No se instalan en el teléfono ni quedan residentes en el APK. Los informes se publican como artefactos de Actions.

Las herramientas de escritorio de Arm y las APIs Android no se pueden instalar de forma honesta desde este workflow: requieren un equipo de desarrollo, el dispositivo conectado o cambios específicos de código. Se indican abajo para que no se confunda una recomendación con una instalación completada.

## Las diez herramientas investigadas

| # | Herramienta | Utilidad en Minefade | Estado |
|---|---|---|---|
| 1 | Arm Performance Studio | Suite de profiling específica para GPU Mali/Arm. Es la opción prioritaria para el ZTE A7050. | Requiere instalar en PC compatible |
| 2 | Streamline | Contadores CPU/GPU, ancho de banda, planificación de hilos y comportamiento térmico. | Incluida en Arm Performance Studio; requiere dispositivo |
| 3 | Frame Advisor | Inspección de frames, llamadas de dibujo, geometría y cuellos de botella del renderer. | Incluida en Arm Performance Studio; requiere captura |
| 4 | Mali Offline Compiler (`malioc`) | Análisis estático de shaders GLES/Vulkan, registros y coste estimado. | Incluida en Arm Performance Studio; requiere shaders compatibles |
| 5 | Android Performance Tuner | Métricas de rendimiento/fidelidad por modelo de dispositivo. | Requiere instrumentación y política de telemetría |
| 6 | Android Dynamic Performance Framework (ADPF) | Ajustar carga de CPU/GPU según estado térmico y rendimiento sostenido. | API Android; falta integración en el motor |
| 7 | Memory Advice API | Detectar presión de memoria antes de que Android mate el proceso. | API Android; falta integración y pruebas |
| 8 | Vulkan Validation Layers | Detectar errores de validación en un backend Vulkan. | No aplicable al renderer actual GLES3 |
| 9 | `cargo-flamegraph` | Perfilar hotspots de CPU del núcleo Rust y su interacción con el motor. | Instalado en CI; captura requiere permisos/perfil de ejecución |
| 10 | `samply` | Muestreo de CPU y perfiles interactivos para Firefox Profiler. | Instalado en CI; requiere una sesión ejecutable |

## Herramientas integradas en CI

- `cargo fmt --check` y `cargo clippy`: formato y lint del núcleo Rust.
- `cargo-llvm-cov`: informe LCOV de cobertura Rust.
- `cargo-machete`: dependencias Cargo declaradas pero no usadas.
- `cargo-flamegraph` y `samply`: utilidades de profiling instaladas y versión registrada; el runner no inventa resultados de perfiles sin una carga reproducible.
- `Cppcheck`: análisis estático de C++ con informe XML; inicialmente informativo para poder clasificar falsos positivos y riesgos antes de convertirlo en bloqueo.

## Protocolo para el ZTE A7050 / Mali / arm64-v8a

1. Compilar una APK de diagnóstico con símbolos nativos y registrar el SHA-256.
2. Conectar el dispositivo a un PC con Arm Performance Studio y capturar una escena repetible.
3. Medir por separado carga inicial, movimiento por terreno, agua/transparencias, inventario y una escena con entidades.
4. Registrar FPS y percentiles de frame time, uso CPU/GPU, memoria, temperatura y throttling.
5. Comparar la misma escena y configuración antes/después. No aceptar mejoras basadas solo en FPS medio.
6. Repetir en modo ahorro, equilibrado y alto; conservar capturas y logs junto al commit.

## Límites y decisiones de arquitectura

- Minefade usa OpenGL ES 3; Vulkan Validation Layers no validan el backend actual. No migrar a Vulkan solo para poder usar esa herramienta.
- APT necesita decidir qué métricas se recogen y cómo se informa al usuario. No introducir telemetría silenciosa.
- ADPF y Memory Advice deben integrarse detrás de comprobaciones de disponibilidad y tener fallback para Android/API sin soporte.
- Arm Performance Studio no sustituye las pruebas táctiles, de instalación ni de guardado en Android real.
- Los perfiles de CPU/GPU deben conservar símbolos suficientes y no compararse entre APKs de configuración distinta.

## Problemas técnicos pendientes que la auditoría 2.4.6 debe cerrar

1. Oclusión parcial exacta entre bloques de formas diferentes.
2. Scheduler persistente de chunks con deduplicación, prioridad por distancia/dirección y descarte de revisiones obsoletas.
3. Presupuesto de subida GLES justo y priorizado sin bloquear el hilo EGL.
4. Transparencia de agua/vidrio que se cruzan y fallback cuando se excede el límite de ordenación.
5. Guardado por regiones y expulsión segura de chunks para mundos grandes.
6. Actualización incremental/instancing de entidades en lugar de reconstruir todas las mallas repetidamente.
7. Matriz de pruebas de dos dispositivos para LAN, reconexión, versiones y mods.
8. Restauración de EGL, Surface, audio y estado de entrada al pausar/reanudar.
9. Validación física de ARM64 y ARMv7; CI no demuestra compatibilidad con cada GPU/controlador.
10. Revisión de dependencias de terceros y fijación reproducible de sus versiones.

## Limpieza de GitHub

El repositorio no tiene Releases ni tags publicados en el momento de la auditoría. Hay ramas y pull requests abiertos con trabajo no integrado. No se deben borrar commits históricos ni ramas que sean cabeza/base de PR abierto. La limpieza debe limitarse a ramas ya integradas en `main` y sin PR asociado, tras verificar el resultado de comparación de GitHub.
