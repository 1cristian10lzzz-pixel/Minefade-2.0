# Minefade — criterios profesionales de interfaz y UX

Este documento convierte referencias públicas de diseño de juegos en reglas concretas para las pantallas de Minefade. No es una copia visual de otro juego: define un sistema coherente para que pausa, inventario, ajustes, creación de mundos, mods y HUD compartan el mismo lenguaje.

## Principios de diseño

1. **Jerarquía antes que decoración.** Cada pantalla debe tener un título, una acción principal y grupos secundarios reconocibles. El contenido que se consulta poco debe quedar dentro de submenús, no competir con la partida.
2. **Una acción, una respuesta visible.** Los botones muestran estados normal, pulsado, deshabilitado y seleccionado. Las operaciones largas muestran progreso y errores accionables; no se debe simular que una operación se completó.
3. **Patrones constantes.** Volver/cerrar ocupa una posición estable; botones equivalentes comparten tamaño, espaciado y comportamiento; los nombres de acciones no cambian entre pantallas.
4. **Diseño adaptable.** Se priorizan anchuras relativas, límites máximos, scroll solo dentro de paneles largos y reflujo de columnas. Se prueban retrato, paisaje y relaciones de aspecto estrechas y anchas.
5. **Interacción táctil real.** Acciones frecuentes deben tener zonas táctiles grandes y separadas. Ninguna función esencial depende de hover o de una precisión de ratón.
6. **Legibilidad y accesibilidad.** Contraste suficiente, texto escalable, iconos acompañados de etiquetas cuando no sean universales y estados que no dependan únicamente del color. Se deben poder navegar las pantallas con táctil y, cuando esté disponible, mando/teclado.
7. **Información honesta.** Estado de guardado, conexión, descarga, disponibilidad de mods y progreso solo se muestran como confirmados cuando el motor aporta ese dato.
8. **Rendimiento visual.** Animaciones cortas y discretas; evitar blur, sombras y transparencias grandes en paneles extensos en móviles modestos. La interfaz no debe introducir trabajo GPU continuo cuando está quieta.

## Sistema visual propuesto

- **Estructura:** encabezado con título y contexto; cuerpo con secciones; pie con acciones de navegación/confirmación.
- **Espaciado:** escala base 4/8/12/16 dp; separación mayor entre grupos que entre controles de un mismo grupo.
- **Controles:** altura objetivo de 48–54 dp para acciones táctiles principales; estados pressed/focus/disabled visibles.
- **Superficies:** fondo de pantalla atenuado solo para diálogos modales; paneles opacos o semiópacos para lectura; evitar paneles negros vacíos.
- **Tipografía:** título, subtítulo, etiqueta y cuerpo con una escala consistente; no reducir texto secundario hasta hacerlo ilegible.
- **Color semántico:** primario para continuar/confirmar, neutro para navegación, advertencia para acciones destructivas; nunca usar color como único indicador.
- **Movimiento:** transición breve para apertura/cierre; sin animación obligatoria para acceder a acciones.

## Reglas por pantalla

### Pausa
- «Volver al juego» es la acción primaria y la primera.
- Ajustes y paneles de mods son secundarios.
- «Guardar y salir» queda separado visualmente y debe comunicar el resultado real del guardado.
- La pausa debe cubrir bien el área jugable, poder desplazarse en pantallas cortas y no ocultar sus acciones principales.

### Inventario y fabricación
- Rejilla estable, ranuras con estados claros, cantidades y durabilidad legibles.
- Arrastrar y tocar deben ofrecer resultados equivalentes.
- Dividir, mover, combinar y soltar deben dar feedback inmediato y no perder objetos ante una operación inválida.
- Recetas deben distinguir requisitos, estación necesaria y resultado.

### Ajustes
- Agrupar por Juego, Controles, Vídeo, Audio, Accesibilidad y Rendimiento.
- Cada ajuste explica brevemente su efecto; mostrar el valor activo y aplicar cambios con confirmación cuando puedan reducir visibilidad o rendimiento.
- Ofrecer restaurar valores por categoría y conservar preferencias.

### Mods
- Lista con estado, versión, dependencias y conflictos.
- Estados vacíos con explicación y siguiente acción, nunca panel negro sin contenido.
- Errores con archivo/paquete afectado y causa legible; no esconder fallos de carga.

### HUD
- Priorizar salud, hambre, barra rápida y avisos de peligro.
- Minimapa, coordenadas y paneles secundarios deben poder reducirse u ocultarse.
- Evitar que controles táctiles tapen el objetivo, la selección de bloques o el área de construcción.

## Validación visual obligatoria

- Pantallas de 360 dp de ancho en retrato y paisaje.
- Relación de aspecto 16:9, 19.5:9 y 4:3.
- Texto aumentado, paneles con contenido largo y teclado/mando si están conectados.
- Toques repetidos, pulsación larga, scroll, abrir/cerrar rápido y pérdida/recreación del contexto GLES.
- Contraste y legibilidad sobre fondos claros y oscuros del mundo.
- Confirmar que cada botón conserva su acción real y que no aparecen paneles vacíos.

## Referencias investigadas

- Unity, *Video Game UI Basics*: priorizar la información, usar affordances familiares, dar feedback inmediato y mantener controles configurables: https://unity.com/blog/video-game-ui-ux-basics
- Apple, *Designing for games*: legibilidad, objetivos táctiles, adaptación a distintas relaciones de aspecto e interacción apropiada para cada dispositivo: https://developer.apple.com/design/human-interface-guidelines/designing-for-games/
- Apple, *Game controls*: ubicación de controles táctiles, estados visibles de pulsación y navegación coherente con mando: https://developer.apple.com/design/human-interface-guidelines/game-controls
- Google, *Playables design best practices*: diseño adaptable, objetivos táctiles de 48×48 dp, separación y estados de controles: https://developers.google.com/youtube/gaming/playables/certification/best_practices_design
- Microsoft, *Xbox Accessibility Guideline 112*: navegación consistente y foco predecible entre pantallas: https://learn.microsoft.com/en-us/gaming/accessibility/xbox-accessibility-guidelines/112

## Estado de aplicación

El menú de pausa actual se ha reorganizado en una sola columna, con una acción primaria, controles más grandes y texto de estado no engañoso. El resto de pantallas se deben migrar gradualmente usando estas reglas; no se considera rediseñada una pantalla hasta comprobar que sus acciones siguen conectadas al motor.
