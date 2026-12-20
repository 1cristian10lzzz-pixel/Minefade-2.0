# Plan — Minefade 1.1.5 HUD y sistema de mods

## Fase 1 — pruebas de regresión primero
- Añadir pruebas de contrato para la disposición normalizada de seis grupos y los dos caminos de HUD.
- Añadir fixture de MFMod v3 instalado y prueba del hash en el verificador Rust.
- Conectar el workflow Android a la rama de reparación para poder observar los fallos antes de implementar y la validación verde después.

## Fase 2 — modelo único de controles
- Crear `HudControlLayout` Java con seis grupos, valores predeterminados, validación/clamp y persistencia.
- Añadir el puente JNI de seis pares de coordenadas y conservar el layout dentro de `Engine` para la restauración de EGL.
- Añadir `SetHudControlLayout` a RmlUi; adaptar el layout responsivo de las zonas al modelo normalizado.
- Aplicar el mismo modelo al HUD Android de recuperación y quitar la segunda hoja de estilos/documento RmlUi de seguridad que no se renderiza.

## Fase 3 — editor dentro de la partida
- Añadir el botón **PERSONALIZAR CONTROLES** al menú de pausa.
- Enviar una solicitud de edición desde el motor a la actividad.
- Crear un overlay con seis grupos arrastrables, botón Guardar, Cancelar y Restablecer.
- Guardar las nuevas coordenadas, aplicarlas en vivo al HUD nativo y al HUD de recuperación y reanudar la partida.

## Fase 4 — integridad de mods
- Extender la validación Rust de árbol instalado a MFMod v3 sin relajar las reglas MFMod v1.
- Exponer una función C ABI específica para MFMod v3 instalado.
- Invocar el verificador desde `ModContentRegistry::Load` antes de ordenar/registrar paquetes.
- Añadir pruebas de paquete válido, archivo modificado, archivo no indexado, ruta insegura y symlink cuando la plataforma lo permita.
- Mejorar el mensaje de error para identificar el mod y el archivo rechazado.

## Fase 5 — build y entrega
- Ejecutar pytest y pruebas Rust/C++ desde GitHub Actions.
- Resolver cada fallo del workflow antes de usar el APK.
- Ejecutar el arranque y smoke test de mundo en el emulador configurado.
- Descargar el artefacto ZIP desde la ejecución que haya compilado el HEAD definitivo.
- Inspeccionar el ZIP, extraer/verificar el APK, confirmar applicationId/versionName/versionCode/firma y entregar el ZIP exacto.
