# Herramientas de desarrollo recomendadas

Esta lista prioriza herramientas que aportan diagnósticos medibles a Minefade. No todas deben añadirse como dependencias del APK: varias son utilidades de desarrollo o diagnóstico.

## Núcleo Rust

- **rustup**: mantener Rust stable y targets `aarch64-linux-android` y `armv7-linux-androideabi`.
- **Cargo**: compilar, resolver dependencias y ejecutar pruebas.
- **rustfmt**: formato reproducible de código Rust.
- **Clippy**: detectar errores frecuentes y patrones ineficientes.

Enlace: https://www.rust-lang.org/tools

Comandos locales:
```bash
rustc --version
cargo --version
cargo test --manifest-path rust-core/Cargo.toml
cargo fmt --manifest-path rust-core/Cargo.toml -- --check
cargo clippy --manifest-path rust-core/Cargo.toml --all-targets -- -D warnings
```

Ejecuta fmt/Clippy como tareas de mantenimiento y corrige sus avisos antes de convertirlos en bloqueos CI, para evitar romper el flujo por advertencias heredadas.

## Android y GPU

- **Android Studio Profiler**: CPU, memoria, energía, hilos y trazas del proceso. Úsalo para medir carga de chunks, pausas y fugas.
  https://developer.android.com/studio/profile
- **Android GPU Inspector (AGI)**: análisis de frames, comandos GPU y métricas compatibles con el dispositivo.
  https://gpuinspector.dev/
- **RenderDoc**: capturas de frames y recursos gráficos cuando el driver/dispositivo ofrece soporte.
  https://renderdoc.org/
- **Android NDK + CMake**: toolchain nativa reproducible para ARM64/ARMv7.
  https://developer.android.com/ndk

Para Mali/Android de gama baja, registra modelo de GPU, versión del controlador, resolución, ABI, FPS, tiempo de frame, memoria y escena exacta. No compares perfiles usando solo FPS promedio: mide también percentiles p95/p99 y stutter.

## CPU y código nativo

- **Tracy Profiler**: trazas de CPU, zonas, tareas y sincronización.
  https://github.com/wolfpld/tracy
- **clang-tidy**: análisis estático C++ y reglas de mantenibilidad.
  https://clang.llvm.org/extra/clang-tidy/
- **AddressSanitizer y UBSan**: localizar errores de memoria y comportamiento indefinido en builds compatibles.
  https://clang.llvm.org/docs/AddressSanitizer.html

No actives sanitizers en el APK release; úsalos en configuraciones de diagnóstico compatibles y conserva builds normales para medir rendimiento.

## Pruebas y calidad

- **pytest**: pruebas de contratos, importadores, catálogos y regresiones.
  https://docs.pytest.org/
- **Cargo test**: pruebas unitarias del núcleo Rust.\n- **cargo-audit**: revisar dependencias Rust contra la base de avisos RustSec; incorporarlo cuando el proyecto mantenga un `Cargo.lock` versionado y reproducible.\n  https://github.com/rustsec/rustsec/tree/main/cargo-audit\n- **cargo-deny**: revisar avisos, licencias y fuentes de dependencias; requiere una política `deny.toml` revisada para las licencias reales del proyecto.\n  https://github.com/EmbarkStudios/cargo-deny\n- **cargo-nextest**: ejecutor alternativo de pruebas Rust con aislamiento por test; opcional hasta que la suite justifique su coste adicional.\n  https://nexte.st/
- **C++ smoke tests**: integración de mundo, jugador, modelos y registro de mods.
- **GitHub Actions**: ejecución reproducible de suites y APK por commit.
  https://docs.github.com/actions

## Orden recomendado de incorporación

1. Mantener pytest + Cargo test + pruebas C++ como puerta obligatoria.
2. Añadir métricas de profiling detrás de una build de diagnóstico.
3. Incorporar clang-tidy en un perfil incremental, empezando por archivos modificados.
4. Añadir AGI/RenderDoc como procedimiento manual reproducible, no como requisito de cada PR.
5. Publicar informes comparables de escenas y dispositivos antes de aceptar optimizaciones.

## Reglas

- Medir antes y después con la misma escena, semilla, resolución y dispositivo.
- No sacrificar corrección geométrica ni persistencia para ganar FPS.
- Mantener todas las llamadas GLES en el hilo dueño del contexto.
- Mantener workers de meshing limitados y basados en snapshots inmutables.
- No introducir dependencias de profiling en el paquete release salvo necesidad justificada.
