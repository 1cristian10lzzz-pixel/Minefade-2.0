# Minefade — Fase 1: fundación Rust

**Rama:** `phase1-rust-foundation`  
**Base:** `main`  
**Alcance:** preparar el núcleo Rust sin retirar todavía C++ ni Java y sin cambiar la ABI pública existente.

## Cambios implementados

### 1. Portabilidad de compilación Android

Se eliminó la suposición de que el equipo anfitrión siempre sea Linux x86_64. CMake detecta el host Linux, macOS Intel/Apple Silicon o Windows y selecciona el directorio correspondiente de herramientas LLVM del NDK. Se valida además que el ejecutable de enlace Rust exista antes de iniciar Cargo.

Targets Android conservados:
- `aarch64-linux-android` para `arm64-v8a`.
- `armv7-linux-androideabi` para `armeabi-v7a`.

La API mínima de enlace permanece en Android 24, coherente con `minSdk = 24`.

### 2. Corrección de movimiento de entidades

Se corrigió una condición invertida en `minefade_entity_update`: el motor avanzaba una entidad cuando la celda destino era sólida y la detenía cuando estaba libre. Ahora solo se acepta el desplazamiento si la celda destino está libre.

También se normalizan coordenadas no finitas antes de convertirlas a coordenadas enteras de bloque. Se añadieron regresiones para:
- movimiento en espacio libre;
- bloqueo ante una celda sólida;
- saneamiento de NaN e infinito.

### 3. Fundaciones de runtime Rust

Se añadió `rust-core/src/runtime.rs`, sin dependencias externas y sin modificar la ABI C existente:

- `RuntimeConfig`: límites seguros para FPS objetivo, distancia de renderizado, trabajadores y presupuesto de memoria.
- `DiagnosticLog`: historial circular fijo de 128 eventos, sin asignaciones al registrar errores y con lectura en orden cronológico.
- `FrameMetrics`: ventana fija de 120 muestras, FPS promedio y percentil de tiempo de frame.

Estos componentes son bases reutilizables para las siguientes fases. Todavía no sustituyen los gestores Android Java ni el sistema de renderizado C++.

### 4. Compatibilidad

- Se conserva ABI 2.
- No se cambia el layout de las estructuras expuestas a C++.
- No se cambian los formatos de mundos ni partidas.
- No se cambian protocolos LAN.
- No se cambia el formato de mods.
- No se retira ninguna clase Java en esta fase.

## Validación obligatoria

El workflow Android del repositorio ejecuta:
1. Generación determinista de assets.
2. Pruebas Python.
3. Pruebas unitarias Rust.
4. Pruebas de integración C++.
5. Compilación APK debug para ARM64 y ARMv7.
6. Verificación de firma y metadatos del APK.
7. Publicación del artefacto de CI.

La compilación CI no sustituye pruebas físicas en Android. Se deben probar al menos inicio, controles, guardado/carga de mundos, renderizado y recuperación de superficie EGL.

## Lo que sigue pendiente para completar la fase 1

- Extender pruebas de layout ABI de todas las estructuras Rust/C++.
- Incorporar pruebas de límites y fuzzing del parser de configuración.
- Medir baseline de CPU, RAM, tiempos de frame y carga de chunks en dispositivos de referencia.
- Definir el contrato de eventos entre el runtime Rust y los adaptadores C++.
- Añadir una matriz de pruebas ARM64/ARMv7 y dispositivos Android reales.

## Resultado

La fase 1 queda implementada en código y preparada para validación CI. No debe declararse cerrada hasta que el workflow pase y los APK se prueben en dispositivos reales. La migración Java sigue siendo la fase 2 y 3.
