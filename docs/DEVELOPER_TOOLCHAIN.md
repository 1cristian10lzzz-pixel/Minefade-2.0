# Herramientas de desarrollo y diagnóstico de Minefade

Esta guía separa las herramientas instaladas en CI de las que requieren un ordenador y un dispositivo Android físico. Los perfiladores no se incorporan al APK de producción.

## Herramientas integradas en el repositorio

- **Rust stable + rustfmt + Clippy**: formato y análisis del núcleo Rust para los targets Android `aarch64-linux-android` y `armv7-linux-androideabi`.
- **Cargo test + pytest + C++ smoke tests**: pruebas de regresión del núcleo, catálogos, importadores, entidades, renderizador y arranque.
- **zizmor**: auditoría de seguridad de workflows de GitHub Actions.
- **actionlint 1.7.12**: valida sintaxis YAML, expresiones, entradas/salidas de acciones y dependencias.
- **Trivy 0.77.0**: escaneo del árbol del repositorio para vulnerabilidades detectables, configuraciones inseguras y secretos. Informa sin bloquear hasta revisar la línea base.
- **cargo-llvm-cov**: genera cobertura de líneas/regiones del núcleo Rust y guarda un informe LCOV como artefacto de CI.
- **cargo-machete**: detecta dependencias declaradas pero no utilizadas; inicialmente informativo para revisar falsos positivos.
- **Cppcheck**: análisis estático C/C++ centrado en errores, portabilidad y rendimiento; genera un informe descargable de CI.
- **Dependabot**: actualizaciones semanales agrupadas para Gradle, Cargo y GitHub Actions.

Workflows:
- `.github/workflows/android-apk.yml`: pruebas y compilación Android.
- `.github/workflows/security-analysis.yml`: actionlint, zizmor y Trivy.
- `.github/workflows/performance-analysis.yml`: cobertura Rust, dependencias no utilizadas y análisis C++.

Comandos locales:
```bash
cargo fmt --manifest-path rust-core/Cargo.toml --all -- --check
cargo clippy --manifest-path rust-core/Cargo.toml --all-targets --no-deps
cargo test --manifest-path rust-core/Cargo.toml
cargo install --locked cargo-llvm-cov cargo-machete
cargo llvm-cov --manifest-path rust-core/Cargo.toml
cargo machete rust-core
cppcheck --enable=warning,performance,portability app/src/main/cpp
python3 -m pytest -q tests
bash tests/run-world-tests.sh
```

## Diez herramientas adicionales investigadas

Estas diez opciones amplían el conjunto anterior. Las cuatro primeras son especialmente valiosas para el diagnóstico de la GPU Mali; las demás se adoptan según la API gráfica y los subsistemas que se vayan instrumentando.

1. **Arm Performance Studio** — suite gratuita para Android/ARM con perfiles de CPU/GPU y análisis de fotogramas. Es la mejor ampliación para investigar el rendimiento real en una GPU Mali. Incluye Streamline, Frame Advisor, RenderDoc para ARM y Mali Offline Compiler.
   https://developer.arm.com/tools-and-software/arm-performance-studio
2. **Streamline** — captura contadores de CPU/GPU, actividad de hilos, planificación y métricas del controlador Mali. Sirve para separar límites de CPU, GPU, memoria y temperatura.
   https://support.arm.com/tools-and-software/streamline-performance-analyzer
3. **Frame Advisor** — analiza un fotograma problemático, sus llamadas gráficas, geometría y flujo de renderizado; complementa la captura de sistema de Streamline.
   https://developer.arm.com/tools-and-software/frame-advisor
4. **Mali Offline Compiler (malioc)** — analiza shaders OpenGL ES/Vulkan/OpenCL sin conectar el teléfono; estima registros y costes por etapa. Solo se podrá usar cuando se recopilen los shaders reales de Minefade y la versión de shader sea compatible.
   https://developer.arm.com/Tools%20and%20Software/Mali%20Offline%20Compiler
5. **Android Performance Tuner (APT)** — agrega métricas de rendimiento, calidad gráfica y tiempos de carga por modelo de dispositivo. Requiere instrumentación y un canal de distribución/telemetría; no se añade sin decidir primero la política de privacidad.
   https://developer.android.com/games/sdk/performance-tuner
6. **Android Dynamic Performance Framework (ADPF)** — API para adaptar la carga a condiciones térmicas y de rendimiento del dispositivo. Útil para evitar que el juego se sobrecaliente o reduzca bruscamente su frecuencia.
   https://developer.android.com/games/optimize/adpf
7. **Memory Advice API** — permite consultar estimaciones y avisos de presión de memoria para reducir cierres por falta de memoria en Android.
   https://developer.android.com/games/optimize/memory-advice
8. **Vulkan Validation Layers (Khronos)** — detecta errores de uso, sincronización y recursos Vulkan durante desarrollo. Minefade usa actualmente GLESv3, así que no se habilita hasta que exista un backend Vulkan real.
   https://developer.android.com/ndk/guides/graphics/validation-layer
9. **cargo-flamegraph** — genera flamegraphs de CPU para localizar funciones Rust que consumen más tiempo. Requiere un entorno de perfilado con soporte perf/xctrace y símbolos adecuados.
   https://github.com/flamegraph-rs/flamegraph
10. **samply** — perfilador de muestreo interactivo con visor basado en Firefox Profiler; alternativa cómoda para inspeccionar CPU en escritorio.
    https://github.com/mstange/samply

## Otras herramientas candidatas para etapas posteriores

- **cargo-fuzz**: fuzzing con libFuzzer para importadores de paquetes, JSON y parsers; necesita crear primero targets de fuzzing y usar nightly.
  https://github.com/rust-fuzz/cargo-fuzz
- **cargo-geiger**: inventario de bloques/dependencias Rust que usan unsafe; útil para priorizar auditorías del FFI.
  https://github.com/geiger-rs/cargo-geiger
- **cargo-bloat**: identifica qué crates y funciones aumentan el tamaño del binario nativo.
  https://github.com/RazrFalcon/cargo-bloat

## Perfilado Android: orden recomendado

1. **Arm Performance Studio Streamline** para encontrar si el límite es CPU, GPU, ancho de banda o temperatura en Mali.
2. **Frame Advisor / RenderDoc for Arm GPUs** para inspeccionar los fotogramas lentos.
3. **Mali Offline Compiler** para evaluar los shaders implicados.
4. **Perfetto / APA** para correlacionar el juego con la planificación, memoria, consumo y estado térmico del sistema.
5. **Macrobenchmark** para medir arranque y recorridos repetibles una vez creado el módulo de instrumentación Android.

Para comparar versiones, usa la misma escena, semilla, resolución, dispositivo, temperatura aproximada y configuración gráfica. Registra FPS, tiempos de frame p50/p95/p99, stutter, memoria y consumo. No aceptes una optimización basándote solo en FPS promedio.

## Compatibilidad y seguridad

- El motor Android actual usa **OpenGL ES 3**, C++20 y un núcleo Rust enlazado por FFI. Las herramientas Vulkan se mantienen en espera hasta que exista un backend Vulkan.
- Arm Performance Studio se instala en un ordenador Windows/macOS/Linux compatible y perfila un dispositivo Android conectado. No puede instalarse remotamente en el teléfono desde GitHub.
- APA, Perfetto, AGI, RenderDoc y Streamline no se incrustan en el APK de producción.
- APT necesita telemetría y revisión de privacidad; ADPF y Memory Advice requieren integración deliberada en el código Android.
- cargo-audit/cargo-deny se activarán como puertas de seguridad después de versionar un `Cargo.lock` reproducible y revisar la política de licencias.
- No subir keystores, contraseñas, tokens, capturas con datos personales ni trazas sin revisar.
- No borrar versiones, ramas ni ejecuciones históricas de Actions.
