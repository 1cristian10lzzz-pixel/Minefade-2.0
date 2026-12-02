# Auditoría del repositorio Minefade — 2 de diciembre de 2026

## Alcance

Revisión estática del repositorio principal, de la rama de trabajo `phase1-minefade-1.0-rust-core`, del flujo Android, del puente JNI/Rust, de la estructura de documentación y del historial visible de GitHub Actions. Esta auditoría no sustituye una compilación ni pruebas en un dispositivo Android.

## Estado del repositorio

- Repositorio: `1cristian10lzzz-pixel/Minefade-2.0`.
- Rama principal de publicación: `main`.
- Rama de trabajo más reciente examinada: `phase1-minefade-1.0-rust-core`.
- Versión declarada en esa rama: Minefade `1.0.0`, Android `versionCode 38`.
- Arquitectura: Android/Java para integración de plataforma; C++20 para OpenGL ES 3, RmlUi y adaptadores nativos; Rust para lógica portable y validación MFMod v1.
- CI: un flujo de compilación Android en `.github/workflows/android-apk.yml` en la rama inspeccionada.

**Importante:** `main` todavía conserva documentación y metadatos de una línea 2.4.x. La rama de trabajo 1.0.0 contiene el reinicio de versión y cambios posteriores. No se deben mezclar archivos de ambas ramas sin revisar sus commits y contratos.

## Hallazgos de GitHub Actions

La API de GitHub informó **613 ejecuciones históricas** en el repositorio en el momento de la consulta. En la rama principal inspeccionada hay un único archivo de workflow: `.github/workflows/android-apk.yml`.

Las ejecuciones son registros históricos, no archivos YAML. El conector GitHub disponible permite consultar ejecuciones y logs, pero no ofrece una operación para borrar ejecuciones históricas. Por eso no se afirma que se hayan borrado las 400 más antiguas. Para eliminarlas se necesita una integración con permiso Actions write que invoque el endpoint oficial de eliminación de una ejecución por ID; antes debe generarse y revisarse la lista exacta de 400 IDs.

El workflow actual conserva artefactos APK durante 90 días. Mantenerlos permite recuperar builds de prueba; no equivale a conservar indefinidamente los logs o a borrar ejecuciones.

## Incidencia CI observada

La ejecución #601 (2 de diciembre de 2026, commit `8f9ea8df97548f69cf068f1643266dff421ff2ad`) terminó con:

- 177 pruebas Python correctas.
- 3 pruebas Python fallidas.
- El build APK y la suite Rust/C++ quedaron omitidos por el fallo previo.

Fallos reportados:
1. Dos aserciones esperaban `versionCode = 37`; la rama de reinicio de versión ahora declara `versionCode = 38` y `versionName = 1.0.0`.
2. Faltaba el export JNI `nativeValidateModPackage` en el archivo nativo principal. La rama posterior incluye `app/src/main/cpp/mods/ModPackageJNI.cpp`, y la prueba de cobertura JNI incorpora ese adaptador al análisis.

El commit actual de la rama de trabajo es posterior al commit fallido y contiene esos cambios de corrección en el código/pruebas. **La corrección solo se considera verificada cuando una nueva ejecución CI termina en verde**; no se ha afirmado aquí que ya exista un APK válido.

## Riesgos técnicos y prioridades

### P0 — validar la frontera JNI/Rust
- Mantener `NativeBridge.java`, los exports JNI y `minefade_core.h` sincronizados.
- Comprobar errores de memoria, argumentos nulos, límites de tamaño y excepciones antes de cruzar JNI.
- Añadir pruebas para cada función JNI y para el contrato ABI.

### P0 — reproducibilidad de builds
- Ejecutar pruebas Python, Rust y C++ antes de compilar el APK.
- Verificar APK con `apksigner`, identidad de paquete, versionCode, ABI y SHA-256.
- Mantener la clave de firma fuera del repositorio y no regenerarla entre releases.

### P1 — renderer móvil
- Completar máscaras de oclusión parcial entre formas distintas.
- Mantener la creación de mallas fuera del hilo EGL y todas las llamadas OpenGL dentro del hilo propietario del contexto.
- Añadir mediciones de bytes GPU, tiempo de meshing, transparencia y memoria por escena.

### P1 — mundo y persistencia
- No expulsar chunks de RAM hasta contar con almacenamiento por regiones, escrituras atómicas y recarga verificada.
- Preservar migraciones MFVOX y probar mundos de versiones antiguas.
- Ampliar pruebas de guardado, cambio de mundo y recuperación tras cierre inesperado.

### P1 — mods
- Mantener MFMod v1 como formato canónico de creación.
- Importar formatos anteriores mediante migradores explícitos, no con varios runtimes paralelos.
- Mantener el validador Rust como autoridad y probar ZIP traversal, duplicados, tamaños, hashes, dependencias y recursos inválidos.
- No permitir código ejecutable arbitrario, DEX/JAR o bibliotecas nativas en paquetes de mods.

### P2 — contenido y experiencia
- Añadir contenido de bloques, herramientas, armaduras, entidades, recetas, biomas y estructuras mediante registros versionados.
- Mejorar agua/lava, iluminación, animaciones y efectos mediante perfiles escalables por GPU.
- Validar controles táctiles, HUD y menús en varias resoluciones y teléfonos reales.

## Limpieza segura

No se ha eliminado código ni documentación histórica en esta auditoría. Antes de borrar un archivo se debe demostrar que:
1. No está incluido por Gradle/CMake ni por el empaquetado de recursos.
2. No lo consumen scripts, pruebas, generadores o workflows.
3. No está enlazado desde README, documentación o ejemplos.
4. No es necesario para migrar mundos, mods o partidas antiguas.
5. No es el único respaldo de un recurso o formato legado.

La documentación de versiones anteriores debe archivarse claramente, no borrarse a ciegas: contiene contratos de migración y contexto para diagnosticar regresiones.

## Herramientas recomendadas

| Herramienta | Uso propuesto | Enlace |
|---|---|---|
| Rust, Cargo, rustfmt, Clippy | Núcleo portable, dependencias, formato y análisis estático | https://www.rust-lang.org/tools |
| Android NDK + CMake | Compilar C++ y Rust para ARM64/ARMv7 | https://developer.android.com/ndk |
| Android Studio Profiler | CPU, memoria, energía y trazas en dispositivo | https://developer.android.com/studio/profile |
| Android GPU Inspector (AGI) | Capturas y análisis GPU/GLES cuando el dispositivo lo permita | https://gpuinspector.dev/ |
| RenderDoc | Capturas de frame y estado gráfico en dispositivos compatibles | https://renderdoc.org/ |
| Tracy Profiler | Trazas CPU y tareas del motor | https://github.com/wolfpld/tracy |
| clang-tidy | Errores y mantenibilidad C++ | https://clang.llvm.org/extra/clang-tidy/ |
| AddressSanitizer / UBSan | Errores de memoria y comportamiento indefinido en builds compatibles | https://clang.llvm.org/docs/AddressSanitizer.html |
| pytest | Regresiones de importadores, formatos y contratos | https://docs.pytest.org/ |
| GitHub Actions | Compilación y validación automatizada | https://docs.github.com/actions |

## Sitio y página del proyecto

En la raíz inspeccionada no aparece una aplicación web independiente (por ejemplo `website/`, `web/`, `package.json` o un `index.html`). La página pública del proyecto es actualmente la portada README de GitHub. Se debe actualizar esa portada y su índice de documentación; no hay evidencia suficiente para afirmar que exista un sitio desplegado que pueda rediseñarse desde este repositorio.

## Próximos pasos

1. Ejecutar de nuevo CI sobre la cabeza actual de `phase1-minefade-1.0-rust-core`.
2. Corregir cualquier fallo restante antes de crear APK.
3. Abrir PR hacia `main) solo tras revisar el diff y la compatibilidad.
4. Revisar ejecuciones históricas y preparar una lista auditada de IDs para la eliminación solicitada, usando una integración con permiso de borrado.
5. Hacer limpieza archivo por archivo con pruebas y referencias.
6. Validar APK en Android físico y conservar checksum y logs de la release.
