# Minefade 1.0

**Versión de desarrollo:** `1.0.0` · Android `versionCode 38`  
**Plataforma:** Android · **ABI:** ARM64 y ARMv7  
**Estado:** desarrollo activo. Una compilación CI no se considera estable hasta superar las pruebas de instalación, renderizado, controles y guardado en dispositivos físicos.

Minefade es un juego voxel nativo para Android. Este repositorio contiene el motor, la aplicación, los recursos, el sistema de mods, herramientas de validación y pruebas.

## Navegación

- [Estado y auditoría del repositorio](docs/REPOSITORY_AUDIT_2026-12-02.md)
- [Plan de tres fases para Minefade 1.0](docs/PHASES_MINEFADE_1_0.md)
- [Versionado de juego y mods](docs/RELEASE_VERSIONING_1_0.md)
- [Especificación MFMod v1](docs/MFMOD_V1_SPEC.md)
- [Arquitectura del motor](docs/ENGINE_ARCHITECTURE.md)
- [Construir y descargar APK](docs/ANDROID_BUILD_AND_RELEASE.md)
- [Auditoría del renderizador](docs/MINEFADE_2_4_5_RENDERER_AUDIT.md)
- [Herramientas de desarrollo](docs/DEVELOPER_TOOLCHAIN.md)
- [Registro de cambios](CHANGELOG.md)

## Descargar y probar el APK

Cada push y pull request dirigido a `main` ejecuta las pruebas y compila un APK de depuración cuando todas pasan.

1. Abre [GitHub Actions](https://github.com/1cristian10lzzz-pixel/Minefade-2.0/actions).
2. Selecciona una ejecución completada correctamente.
3. Descarga el artefacto `Minefade-2.0-APK-...`.
4. Comprueba el archivo `SHA256SUMS.txt` incluido en el artefacto.

Los tags `v*` generan un APK release firmado y un borrador de prerelease. La firma requiere los cuatro secretos documentados en la guía de compilación. No publiques una release como estable hasta probar instalación limpia, actualización sobre una instalación anterior, carga/guardado de mundos y controles en Android físico.

## Arquitectura

| Capa | Responsabilidad |
|---|---|
| Android / Java | Actividad, ciclo de vida, entrada táctil, almacenamiento, importación y servicios Android |
| C++20 | Motor nativo, OpenGL ES 3, RmlUi, adaptadores de plataforma y puente JNI |
| Rust | Simulación portable, animación y validación/ordenación de dependencias MFMod v1 |
| CMake + NDK | Compilación nativa para las ABI Android |
| Gradle | Empaquetado, versionado y firma APK |

La migración a Rust es incremental: no se reemplazan APIs Android ni llamadas OpenGL que necesitan sus adaptadores nativos. La frontera entre Rust y C++ se mantiene mediante una ABI C versionada y estructuras `#[repr(C)]`.

## Sistemas incluidos

- Mundo voxel, generación por chunks y persistencia con migraciones de formato.
- Renderizador GLES3, greedy meshing, culling, buffers GPU incrementales y LOD opcional.
- Entidades, modelos y animaciones.
- HUD, menús, controles táctiles, inventario y fabricación.
- Modificación de contenido y perfiles de shader con validación.
- Multijugador local experimental mediante descubrimiento LAN.
- Herramientas para catálogos, modelos, mods y shaders.

La presencia de un sistema en el código no significa que esté terminado ni validado en todos los dispositivos. Consulta las auditorías y los resultados CI antes de considerar una función estable.

## Versionado

- Versión del juego: `1.0.0` con SemVer.
- `versionCode` Android es un entero monotónico e independiente del nombre visible.
- Formato canónico de mods: `MFMod v1`.
- Formato de guardado del mundo, ABI nativa, API de mods y versión de la aplicación son contratos separados.
- Las migraciones deben ser explícitas, probadas y no destructivas. No se cambia el formato de mundos sin respaldo y pruebas de compatibilidad.

## Compilación local

Requisitos: JDK 17, Android SDK 36, NDK `28.2.13676358`, CMake `3.22.1`, Rust stable con los targets Android y Python 3 con pytest.

```bash
python3 -m pip install pytest
python3 tools/generate_audio.py
python3 tools/generate_block_catalog.py
python3 tools/mfmodelc.py
python3 -m pytest -q tests
bash tests/run-world-tests.sh
gradle --no-daemon :app:assembleDebug
```

Para una release firmada, configura la clave persistente mediante variables de entorno y secretos de Actions; nunca añadas keystores, contraseñas ni claves privadas al repositorio.

## Organización

- `app/` — aplicación Android, código Java, C++ y recursos.
- `rust-core/` — núcleo Rust y cabecera ABI C.
- `tests/` — pruebas Python, Rust y C++.
- `tools/` — generadores y validadores.
- `docs/` — arquitectura, formatos, auditorías y guías.
- `.github/workflows/` — automatización CI y generación de APK.

## Seguridad y compatibilidad

- No almacenar secretos de firma en Git.
- Validar entradas de mods, rutas, tamaños, hashes y dependencias antes de instalar.
- Instalar mods nuevos desactivados y conservar rollback ante errores.
- Mantener compatibilidad de mundos mediante migraciones versionadas.
- No ejecutar código nativo o bytecode arbitrario desde paquetes de mods.
