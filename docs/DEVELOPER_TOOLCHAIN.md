# Herramientas de desarrollo y diagnóstico de Minefade

Esta guía separa las herramientas que ya se ejecutan en CI de las que requieren un ordenador y un dispositivo Android físico. Ninguna herramienta de perfilado se añade al APK de producción.

## Herramientas integradas en el repositorio

- **Rust stable + rustfmt**: formato y toolchain reproducibles, con targets Android `aarch64-linux-android` y `armv7-linux-androideabi`.
- **Clippy**: análisis estático del núcleo Rust.
- **Cargo test**: pruebas unitarias del núcleo Rust; se ejecutan desde `tests/run-world-tests.sh`.
- **pytest**: regresiones de catálogos, importadores, entidades, renderizador y arranque.
- **C++ smoke tests**: integración de mundo, jugador, modelos y registro de mods.
- **zizmor**: análisis de seguridad de workflows de GitHub Actions.
- **actionlint 1.7.12**: valida sintaxis YAML, expresiones, entradas/salidas de acciones, dependencias y errores habituales en workflows.
- **Trivy 0.77.0**: escanea el árbol del repositorio en busca de vulnerabilidades detectables, configuraciones inseguras y secretos. Por ahora informa sin bloquear; primero hay que revisar falsos positivos y establecer una línea base.
- **Dependabot**: actualizaciones semanales agrupadas para Gradle, Cargo y GitHub Actions.

El workflow `.github/workflows/security-analysis.yml` ejecuta actionlint, zizmor y Trivy en PR, pushes seleccionados y ejecución programada.

Comandos locales:
```bash
cargo fmt --manifest-path rust-core/Cargo.toml --all -- --check
cargo clippy --manifest-path rust-core/Cargo.toml --all-targets --no-deps
cargo test --manifest-path rust-core/Cargo.toml
python3 -m pytest -q tests
bash tests/run-world-tests.sh
```

## Perfilado Android y GPU

### Recomendado para diagnóstico de rendimiento

- **Android Performance Analyzer (APA)**: primera opción para perfilado de sistema Android; permite analizar CPU, GPU, memoria y consumo. Está en beta abierta, así que conviene registrar la versión utilizada en cada medición.
  https://developer.android.com/agi
- **Perfetto**: trazas de sistema para investigar planificación de CPU, frecuencia, procesos, memoria y pausas. Especialmente útil para tirones que no se explican mirando solo el proceso del juego.
  https://perfetto.dev/
- **Android Studio Profiler + Simpleperf**: inspección de memoria, hilos y perfiles de CPU, incluidos procesos nativos.
  https://developer.android.com/studio/profile

### Diagnóstico gráfico especializado

- **Android GPU Inspector (AGI)**: capturas y análisis de frames y llamadas Vulkan/OpenGL ES. Conserva como herramienta complementaria para el análisis GPU detallado; comprueba compatibilidad con la GPU Mali y su controlador concreto.
  https://developer.android.com/agi
- **RenderDoc**: captura de frames y recursos gráficos para OpenGL ES/Vulkan cuando el dispositivo, el driver y la configuración de depuración lo permiten.
  https://renderdoc.org/

### Medición automatizada futura

- **Macrobenchmark / Microbenchmark**: medir arranque, navegación, animaciones y operaciones concretas de forma repetible. Requiere añadir un módulo de instrumentación Android y ejecutar en dispositivo/emulador compatible; no se activa como puerta de CI hasta que exista ese módulo.
  https://developer.android.com/topic/performance/benchmarking/benchmarking-overview

Para comparar versiones, utiliza la misma escena, semilla, resolución, dispositivo, temperatura aproximada y configuración gráfica. Guarda trazas y registra FPS, tiempos de frame p50/p95/p99, stutter, memoria y consumo. No aceptes una optimización basándote solo en FPS promedio.

## Herramientas nativas C/C++

- **Tracy Profiler**: zonas de CPU, tareas y sincronización. Integrarlo solo detrás de una opción de compilación de diagnóstico, nunca por defecto en release.
  https://github.com/wolfpld/tracy
- **clang-tidy**: análisis estático C++; requiere una base de compilación/compile_commands.json fiable para evitar diagnósticos engañosos.
  https://clang.llvm.org/extra/clang-tidy/
- **AddressSanitizer y UBSan**: detectar errores de memoria y comportamiento indefinido en builds de diagnóstico compatibles. No medir rendimiento ni distribuir APK release con sanitizers.
  https://clang.llvm.org/docs/AddressSanitizer.html

## Herramientas Rust evaluadas

- **cargo-audit**: avisos de seguridad RustSec. No se activa como puerta bloqueante mientras el proyecto no tenga un `rust-core/Cargo.lock` versionado.
  https://github.com/rustsec/rustsec/tree/main/cargo-audit
- **cargo-deny**: avisos, licencias, fuentes y dependencias duplicadas. Requiere primero revisar licencias reales y crear una política `deny.toml`; no inventar una lista blanca.
  https://github.com/EmbarkStudios/cargo-deny
- **cargo-nextest**: ejecutor alternativo de pruebas con aislamiento por test. La suite actual ya usa Cargo test y no justifica añadir otra capa todavía.
  https://nexte.st/
- **cargo-llvm-cov**: cobertura de líneas/regiones para localizar código sin pruebas. Incorporarlo cuando se establezca una línea base y umbral realista.
  https://github.com/taiki-e/cargo-llvm-cov
- **cargo-mutants**: pruebas de mutación para comprobar si las pruebas detectan cambios de comportamiento. Es una tarea profunda/manual, no una ejecución por cada commit.
  https://github.com/sourcefrog/cargo-mutants

## Herramientas de seguridad evaluadas

- **Betterleaks**: alternativa activa para buscar secretos en archivos e historial Git, mantenida por el equipo original de Gitleaks. La rama principal está desarrollando v2 y la versión estable consultada sigue en v1; esperar a una versión v2 estable antes de sustituir el escaneo Trivy actual.
  https://github.com/betterleaks/betterleaks

## Orden de adopción

1. Mantener pruebas existentes, rustfmt, Clippy, actionlint, zizmor y Trivy.
2. Crear y revisar el lockfile Rust antes de activar cargo-audit, cargo-deny o análisis de vulnerabilidades de dependencias como puerta obligatoria.
3. Preparar un perfil de diagnóstico Android con APA y Perfetto; usar AGI/RenderDoc para capturas GPU específicas.
4. Añadir Macrobenchmark cuando exista módulo de instrumentación y un dispositivo/emulador de pruebas estable.
5. Añadir cobertura y mutación cuando haya una línea base que permita interpretar los resultados.

## Reglas de seguridad y rendimiento

- No subir keystores, contraseñas, tokens, capturas con datos personales ni trazas sin revisar.
- No añadir herramientas de diagnóstico como dependencias del APK release salvo necesidad demostrada.
- Mantener las llamadas GLES en el hilo dueño del contexto.
- Mantener workers de meshing limitados y basados en snapshots inmutables.
- Medir builds release/profileables para rendimiento; los builds debug distorsionan las mediciones.
- No borrar versiones, ramas ni ejecuciones históricas de Actions como parte de la limpieza de herramientas.
