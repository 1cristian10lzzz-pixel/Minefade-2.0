# Minefade 1.0

Repositorio principal y exclusivo de la línea **Minefade 1.x**. No importar código, assets ni flujos desde Minefade 2.0/2.x.

## Estado actual

- Versión Android de esta base: **1.1.5** (`versionCode 54`).
- `applicationId`: `com.minefade.nativeengine`.
- Motor nativo: Java/Android + C++/OpenGL ES + Rust.
- Esquema canónico en consolidación: MFMod v1 ZIP, con validación Rust y ajustes de gameplay declarativos en data/gameplay.json. La retirada completa de adaptadores antiguos sigue pendiente de pruebas.
- Rama de consolidación: `release/1.1.5-repository-refresh`.

## Compilación y validación

El flujo oficial es [android-apk.yml](.github/workflows/android-apk.yml). Ejecuta generación determinista de recursos, pruebas Python, Rust y C++, compilación Android, verificación de paquete/firma y prueba de entrada y reentrada a un mundo en emulador.

Una compilación no se considera validada solo porque el APK se haya generado. Para publicar una Release deben pasar también las pruebas de arranque, entrada al mundo, guardado y reentrada.

**Última validación conocida:** el flujo #601 compiló el APK Release firmado y pasó las pruebas Python, Rust y C++; falló en la prueba de inicio/entrada al mundo del emulador. Por tanto, ese APK quedó como candidato de compilación, no como versión verificada para distribución.

## Reglas del repositorio

- Mantener aquí únicamente el código y los recursos necesarios para Minefade 1.x.
- No sobrescribir el motor con Minefade 2.0/2.x.
- No borrar código, assets, pruebas ni documentación técnica de 1.x sin comprobar antes sus dependencias.
- No guardar claves privadas, contraseñas ni secretos de publicación en Git.
- Mantener una única canalización Android oficial para evitar builds duplicados con números de versión obsoletos.
- Conservar el mismo `applicationId` y certificado de firma para actualizaciones instalables sobre versiones anteriores.

## Trabajo pendiente prioritario

1. Resolver el cierre durante la primera entrada al mundo y verificar el renderer en emulador/dispositivo.
2. Consolidar los controles táctiles en un único sistema configurable.
3. Completar el runtime MFMod v1 para gameplay.json y retirar los lectores/importadores antiguos sin perder drops, spawns, estadísticas ni recursos.
4. Integrar LevelPlay Android cuando estén disponibles el App Key y los IDs de anuncios; los anuncios no deben bloquear el juego.
5. Publicar APK y ZIP de Actions solo después de pasar todas las pruebas de distribución.
