# Versionado de Minefade 1.0

## Contratos independientes

| Campo | Valor inicial | Qué versiona |
|---|---:|---|
| Juego | 1.0.0 | Producto Android y sus funciones |
| Android versionCode | 38 | Orden de actualización Android; siempre creciente |
| Core ABI | 5 | Contrato binario Rust ↔ C/C++ |
| MFMod format_version | 1 | Estructura del paquete de mods |
| Mods API | 1 | Funciones/capacidades disponibles para mods |
| Mundo | MFVOX por versión | Serialización y migraciones |

No reutilizar la versión del juego para representar el formato de mods, ABI o guardado.

## SemVer del juego

- PATCH (1.0.x): correcciones compatibles.
- MINOR (1.x.0): nuevas funciones compatibles.
- MAJOR (x.0.0): cambios incompatibles con migración explícita.

La primera línea se inicia en 1.0.0. Las etiquetas y notas deben apuntar al SHA probado. versionCode no se reinicia aunque versionName pase a 1.0.0.

## Compatibilidad

- Un mundo declara su versión de formato y generación.
- Un mod declara versión SemVer propia, rango de motor y rango de API.
- El paquete declara format_version: 1.
- ABI Rust/C se valida al iniciar el motor.
- Las migraciones preservan copia original y sustituyen el archivo solo después de validar el resultado.

## Estado

La rama de Fase 1 cambia versionName a 1.0.0 y aumenta versionCode de 37 a 38. No implica que se haya publicado o probado un APK estable.
