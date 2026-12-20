# Minefade 1.0.2 — HUD y continuidad

- Se mantiene intacta la baseline Minefade 1.0.0 (compilación 782) y se construye sobre la rama de continuidad 1.x.
- El HUD de RmlUi mantiene su contador FPS y minimapa. El HUD Android de recuperación ahora muestra el mismo FPS y un minimapa de 7×7 generado desde el estado real del mundo, junto con coordenadas.
- El mapa usa el estado de fluido sobre la superficie para identificar agua; no clasifica automáticamente cualquier terreno bajo como océano.
- La cuadrícula del inventario usa nueve columnas fijas en el panel de 36 espacios y reduce la casilla en lugar de cambiar el número de columnas.
- No se elimina la implementación Java existente ni se altera el formato MFVOX. La migración a Rust continúa de forma gradual y los sustitutos se mantienen sujetos a pruebas.
- La release solo se considera entregable tras validar el APK firmado con la clave persistente, el paquete, la versión y el arranque en emulador.
