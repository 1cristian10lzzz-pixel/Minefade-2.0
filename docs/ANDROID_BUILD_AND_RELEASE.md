# Compilación Android y política de lanzamientos

## Versión Android

`versionCode = 54` · `versionName = 1.1.5`

La candidata de endurecimiento de pila se valida en `release/1.1.5-stack-hardening`; no se considera estable hasta completar el smoke test de entrada al mundo y la comprobación en el dispositivo ARM64 afectado.

## Compilación remota automática

No necesitas computadora ni Android Studio para generar el APK. El repositorio usa GitHub Actions para ejecutar la compilación en servidores de GitHub.

El flujo está en `.github/workflows/android-apk.yml` y se ejecuta:
- En cada pull request dirigido a `main` (pruebas y APK de validación antes de integrar).
- Al recibir cambios en `main`.
- Al hacer push a una rama `release/**`; tras validar, el job de release crea un borrador con tag `v*`.
- Cuando se inicia manualmente desde la pestaña Actions.

El job de compilación usa permisos de solo lectura. El job separado que crea borradores de prerelease recibe permiso de escritura únicamente en tags `v*`. Los generadores se ejecutan en modo de verificación: si producen diferencias, CI falla y pide actualizar los recursos en el mismo commit; no modifica `main` con commits bot fuera de la revisión probada.

El runner configura JDK 17, Android SDK Platform 36, Build Tools 36.0.0, NDK 28.2.13676358, CMake 3.22.1, Rust stable con targets Android y Gradle 9.6.0. Ejecuta primero las pruebas Python y Rust/C++. Los PR y pushes normales producen un APK debug de validación; las ramas `release/**` producen un APK release firmado con la clave persistente, para `arm64-v8a` y `armeabi-v7a`.

En las ramas `release/**`, cuando todas las pruebas —incluida la creación, guardado y reapertura de un mundo— terminan correctamente, Actions publica `Minefade-1.1.5-SIGNED-RELEASE`. El ZIP de este artefacto contiene únicamente el APK firmado y se conserva 90 días. La suma SHA-256 y la verificación de firma se calculan durante el job, pero no se mezclan con el APK distribuible.

Los símbolos nativos completos se conservan en un artefacto independiente llamado `Minefade-1.1.5-NATIVE-SYMBOLS`. Ese ZIP es material de diagnóstico para simbolizar tombstones; no se necesita para instalar el juego ni se incluye en el APK. Los registros de instalación y pruebas del emulador se guardan también por separado.

El APK firmado no se publica cuando falla el smoke test de mundo. Los artefactos de símbolos y diagnósticos sí pueden conservarse para investigar el fallo.

## Cómo descargarlo desde Android

1. Abre el repositorio Minefade 1.0 en GitHub.
2. Entra en la pestaña **Actions**.
3. Abre la ejecución más reciente llamada **Minefade Android APK**.
4. Baja hasta **Artifacts**.
5. Descarga `Minefade-1.1.5-SIGNED-RELEASE`, extrae el único APK incluido y ábrelo desde el gestor de descargas. No descargues el artefacto `Minefade-1.1.5-NATIVE-SYMBOLS`: es solo para diagnóstico.

Si la ejecución está fallida, el APK no se publica. Abre los logs y el artefacto `Minefade-1.1.5-emulator-diagnostics`; los símbolos nativos se conservan en su ZIP independiente.

## Requisitos declarados por el proyecto

- JDK 17.
- Android SDK Platform 36 y Android Build Tools 36.0.0.
- Android NDK `28.2.13676358`.
- CMake 3.22.1.
- Gradle 9.6.0.
- Rust stable + Cargo.
- Targets Rust Android `aarch64-linux-android` y `armv7-linux-androideabi`.
- Conexión a GitHub durante CMake para descargar FreeType 2.13.3 y RmlUi 6.3 (FetchContent).

## Versionado y firma

El módulo conserva `applicationId = com.minefade.nativeengine` y `versionName = 1.1.5`. La candidata publicada de 1.1.5 usa `versionCode = 53`; esta recompilación de mantenimiento usa `versionCode = 54` para instalarse encima de ella sin desinstalar ni perder datos. Todas las compilaciones conservan el mismo certificado de firma. No reducir el versionCode ni cambiar el identificador sin una migración probada.

Los APK de PR y validación normal son debug y no se deben usar como actualizaciones de producción. Las ramas `release/**` generan `app-release.apk`, firmado con la clave privada persistente del proyecto y con `debuggable=false`.

Para activar la firma, añade estos cuatro secretos en GitHub: **Settings > Secrets and variables > Actions > New repository secret**:
- `MINEFADE_RELEASE_KEYSTORE_BASE64`
- `MINEFADE_RELEASE_STORE_PASSWORD`
- `MINEFADE_RELEASE_KEY_ALIAS`
- `MINEFADE_RELEASE_KEY_PASSWORD`

El almacén JKS y los valores correspondientes se entregan al propietario del proyecto por separado. Nunca los subas a Git ni los muestres en logs. No regeneres la clave para próximas versiones: todas deben conservar el mismo certificado y `applicationId = com.minefade.nativeengine`. Si pierdes el almacén privado, no podrás firmar una actualización compatible sobre las instalaciones existentes.

Las ramas `release/**` crean un borrador de prerelease firmado. Antes de declarar estable, prueba instalarlo encima de la versión anterior, abrir/guardar mundos y validar el juego en Android físico.

## Criterios antes de una Release estable

1. Las pruebas Python, Rust y C++ deben pasar.
2. El APK debe compilar para las ABI publicadas y verificarse con `apksigner`.
3. Debe instalarse y abrirse en Android real.
4. Debe probarse la apertura, guardado y reapertura de un mundo existente.
5. Deben comprobarse avatar, inventario, HUD, controles táctiles y tercera persona.
6. Deben probarse agua/transparencia, shaders, carga de chunks, pausa y recreación de Surface/EGL.
7. El multijugador LAN debe probarse entre dos dispositivos.
8. Registrar dispositivos, GPU, logs y métricas; no inventar cifras de rendimiento.
9. La descripción del Release debe incluir cambios, fallos corregidos, pruebas, ABI, versionCode/versionName y limitaciones.

## Construcción manual

Si alguien dispone de Android SDK/NDK, JDK, Rust y Gradle 9.6.0, debe regenerar primero el catálogo y atlas desde las fuentes versionadas (incluidos los sprites proporcionados para herramientas y armaduras) y después compilar desde la raíz:

```bash
python3 tools/generate_audio.py
python3 tools/generate_block_catalog.py
gradle --no-daemon :app:assembleDebug
```

El workflow de GitHub Actions ejecuta estos generadores automáticamente y compara dos pasadas del generador de bloques para comprobar que el atlas es reproducible. No se deben editar manualmente los PNG/RGBA generados; los cambios se realizan en sus fuentes y se regeneran.

Salida esperada: `app/build/outputs/apk/debug/app-debug.apk`.
