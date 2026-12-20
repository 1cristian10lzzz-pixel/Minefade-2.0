# Minefade — minimapa compacto, rendimiento y revisión visual

Fecha: 17-12-2026  
Rama de trabajo: `work/1.1.5-phase1-2-renderer`

## Hallazgos observados

- Las capturas del usuario muestran aproximadamente 6 FPS en la escena enviada.
- El minimapa compacto anterior generaba 64×64 = 4.096 celdas de interfaz para una vista pequeña.
- La actualización del minimapa podía continuar calculando muestras mientras una ventana de inventario u otro panel cubría la pantalla.
- El CSS del minimapa tenía varias reglas históricas superpuestas, incluida una variante de fondo claro y colores RGBA de 8 dígitos que no eran consistentes entre las reglas.
- El modelo de primera persona ya usaba geometría separada y animación de caminar, reposo, cambio de objeto y acción, pero su posición podía acercarse demasiado al centro y su movimiento lateral era limitado.
- El generador de atlas definía los nombres de textura por cara (`grass_top`, `grass_side`, `grass_bottom`), pero las reglas de hojas de hierba comprobaban principalmente la clave de bloque sin sufijo. Las texturas por cara no recibían siempre la franja de suelo ni el patrón de briznas.

## Cambios de esta actualización

1. Minimapa compacto reducido a 32×32 bloques: 1.024 celdas, un 75% menos que 4.096.
2. El mapa se convierte en una textura RGBA de 32×32 actualizada con glTexSubImage2D y se presenta como una sola imagen de 64dp; se elimina la creación de 1.024 nodos RmlUi por actualización.
3. El minimapa se oculta mientras se muestra inventario, fabricación, pausa, ajustes, cofre inicial, muerte o panel de mods.
4. El motor deja de muestrear las celdas del minimapa compacto mientras esos paneles están abiertos.
5. Se fuerza un fondo opaco oscuro para el mapa y su cuadrícula, evitando que dependa de reglas CSS translúcidas heredadas.
6. El botón de ajustes `Minimapa: mostrar / ocultar` ya existente sigue usando el estado persistente por mundo; no se cambia el formato de guardado MFVOX.
7. El modelo de primera persona se desplaza ligeramente hacia el lado de la mano activa y hacia delante en profundidad, con el desplazamiento espejado para zurdos.
8. Se añade un balanceo de guiñada suave al caminar y al reposo, sin modificar la cámara del mundo ni el estado de simulación.
9. El generador ahora reconoce explícitamente las claves de textura `grass_top`, `grass_side` y `grass_bottom`, con briznas verdes, banda de césped y capas de suelo. El workflow regenera el atlas antes de compilar el APK.
10. Se añaden pruebas de regresión para el minimapa, visibilidad de paneles, fondo opaco, modelo de primera persona y capas de textura de hierba.

## Investigación de optimización y prioridades siguientes

- Medir CPU y GPU por separado antes de cambiar más parámetros: el contador de FPS por sí solo no identifica el cuello de botella.
- Usar Android GPU Inspector o RenderDoc para inspeccionar draw calls, overdraw, pases innecesarios, estado de texturas y coste de transparencias.
- Revisar el coste de UI y reducir trabajo cuando los paneles están abiertos; no renderizar el mundo debajo de una pantalla opaca si el diseño permite pausarlo.
- Evaluar Android Frame Pacing (Swappy) para sincronizar la presentación con la pantalla y reducir frames tardíos; no se integra en este commit porque requiere validar el ciclo EGL/swap actual.
- Revisar transparencia de agua/hojas, orden de dibujo, precisión de shaders, tamaño de texturas, LOD y culling. Mantener atlas y mallas por chunk ya existentes.
- No añadir occlusion culling ni cambiar formatos de mundo sin pruebas de persistencia, porque una optimización incorrecta puede ocultar geometría o perder modificaciones.

## Estado de validación

Las modificaciones están en la rama de trabajo y requieren superar las pruebas Python, Rust/C++, compilación Android y smoke test del emulador. La captura previa del emulador mostró que el mundo llega a `WORLD_ENTRY_READY`, pero el smoke test de reanudación del menú de pausa no detectó el evento `resume`; ese fallo sigue siendo una condición de aceptación independiente. No se declara una mejora de FPS medida hasta comparar la misma escena y dispositivo antes/después.

## Referencias de investigación

- Android Developers, CPU/GPU optimization: https://developer.android.com/games/optimize/optimization-tips
- Android Developers, textures and atlases: https://developer.android.com/games/optimize/textures
- Android Developers, materials, transparency and overdraw: https://developer.android.com/games/optimize/materials
- Android Developers, Frame Pacing / Swappy: https://developer.android.com/games/sdk/frame-pacing
- Samsung Developer, OpenGL ES recommendations: https://developer.samsung.com/galaxy-gamedev/resources/articles/opengl.html
