# Herramientas de desarrollo y diagnóstico de Minefade

Este documento describe herramientas para detectar regresiones sin añadir otro motor, renderer, sistema de pruebas o gestor de dependencias paralelo.

## Verificación automática en GitHub

El flujo existente `.github/workflows/android-apk.yml` sigue siendo el único flujo encargado de compilar el APK, ejecutar las pruebas de mundo y regresión, verificar el paquete y probar instalación/arranque en el emulador.

El flujo `.github/workflows/dev-tooling.yml` añade tareas diferentes:

- **rustfmt:** informa las diferencias de formato ya existentes sin bloquear el resto del análisis durante la migración inicial; no reescribe archivos automáticamente. Cuando se normalice la base, se podrá convertir en requisito obligatorio. **Clippy** sí bloquea si encuentra advertencias.
- **cargo-audit y cargo-deny:** vulnerabilidades conocidas, licencias y procedencia de dependencias.
- **cargo-machete:** dependencias Rust declaradas que no se usan.
- **Miri:** detección de comportamiento indefinido en rutas de código Rust inseguro; las pruebas de instalación de paquetes que dependen del sistema de archivos se excluyen de Miri, pero siguen cubiertas por las pruebas normales.
- **Cppcheck:** informe de advertencias, rendimiento y portabilidad para el motor nativo C++. Al principio es informativo para no bloquear cambios por hallazgos antiguos.
- **Android Lint:** informe de problemas Android; permanece como diagnóstico hasta revisar y corregir el estado inicial.
- **actionlint:** valida la sintaxis y las expresiones de los flujos de GitHub Actions.
- **CodeQL:** análisis de seguridad de C++, Java/Kotlin y Python en solicitudes de cambios. Rust se revisa con herramientas específicas del ecosistema Rust.

Las pruebas de regresión Python y las pruebas Rust/C++ normales no se duplican aquí: continúan dentro del flujo único de APK.

## Actualizaciones automáticas de dependencias

Dependabot revisa semanalmente tres grupos: GitHub Actions, Gradle y Cargo. Las actualizaciones menores y de parche se agrupan por ecosistema; las actualizaciones mayores quedan separadas para poder revisarlas con cuidado. Ninguna actualización se fusiona automáticamente: primero debe pasar las pruebas de Minefade.

La política Rust está en `rust-core/deny.toml`. Las vulnerabilidades y fuentes desconocidas se bloquean. Las versiones duplicadas de una dependencia se notifican inicialmente como advertencia para poder revisar el árbol actual antes de convertirlo en bloqueo.

## Herramientas de rendimiento para el dispositivo Android

Las acciones de GitHub pueden compilar y validar el APK, pero no sustituyen una medición de la GPU real. Para investigar los FPS, el coste de las mallas, el minimapa, las texturas, la memoria o los tirones de generación de chunks, usa el mismo teléfono y la misma escena antes y después de cada cambio.

### Android GPU Inspector (AGI)

[Descargar Android GPU Inspector](https://developer.android.com/agi)

AGI es la herramienta prioritaria para el renderer GLES actual. Su perfilador de frames permite inspeccionar llamadas gráficas OpenGL ES, draw calls, framebuffer, mallas, recursos, shaders, estados de render y uso de memoria GPU. Su perfilador de sistema ayuda a relacionar el coste gráfico con CPU, GPU, memoria y batería.

AGI se ejecuta en un PC Windows, macOS o Linux conectado al dispositivo Android por ADB; no es una aplicación APK que se instale en el teléfono. La compatibilidad depende del dispositivo y del controlador GPU, por lo que debe verificarse antes de usar sus contadores.

### Perfetto

[Documentación de Perfetto](https://perfetto.dev/docs/)

Úsalo para registrar trazas de CPU, planificación de hilos, actividad del sistema, memoria y eventos temporales. Es especialmente útil cuando el juego se congela al cargar terreno o cuando no está claro si el cuello de botella está en el hilo principal, el worker de chunks, el renderer o el sistema operativo.

### Android Studio Profiler

[Guía oficial de Android Studio Profiler](https://developer.android.com/studio/profile)

Úsalo para comparar CPU, memoria y consumo energético mientras juegas. Revisa memoria antes y después de explorar, abrir/cerrar interfaces, cargar chunks y cambiar de mundo.

### Flujo de medición recomendado

1. Guarda una compilación de referencia y registra FPS, tiempo de frame, memoria y temperatura.
2. Repite una ruta fija: entrar al mundo, permanecer quieto, romper/colocar bloques, explorar terreno nuevo y abrir/cerrar inventario y pausa.
3. Captura con AGI los frames con más draw calls o coste GPU y con Perfetto los tirones de CPU/streaming.
4. Repite la misma ruta con el cambio nuevo, en el mismo dispositivo y con ajustes equivalentes.
5. Conserva las trazas junto al commit y el APK evaluado. No declares una optimización ganadora por una sola medición.

## Regla de arquitectura

Minefade mantiene un único renderer GLES 3.0 en esta línea de desarrollo. AGI, Perfetto, Android Studio Profiler, Clippy, Miri y CodeQL son herramientas de inspección y validación; no añaden motores de ejecución ni sistemas de juego nuevos.
