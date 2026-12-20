# Auditoría de minimapa, rendimiento y generación de Minefade 1.0.5

Revisión de código: rama `release/1.0.4-world-ui-phase1`, diciembre de 2026.

## Diagnóstico técnico

### Minimapa anterior

La interfaz tenía una cuadrícula 7×7 con muestras separadas tres bloques. Cada 0,75 s reconstruía el HTML del HUD y escribía exactamente las mismas 49 celdas en el panel de mapa ampliado. Cada muestra invocaba `GetSurfaceHeight`, que podía recorrer 96 alturas y, por cada altura, pasar por `IsSolid/GetBlock` y volver a buscar el chunk en el mapa ordenado. El panel ampliado no era un mapa de mayor alcance. La flecha tampoco mostraba el rumbo. Al refrescar el mapa, `SetMinimap` podía volver a dejar visible el widget aunque el usuario lo hubiera ocultado.

### Rendimiento de mundo y renderer

El proyecto ya cuenta con dos trabajadores de generación, cola por distancia, deduplicación de ventanas, publicación por epoch, revisión de chunks, greedy meshing en Rust con fallback C++, dos trabajadores de malla, LOD, frustum culling y subida GPU presupuestada por chunk/bytes/tiempo. Rust calcula en lote las 256 columnas de un chunk y sus campos de ruido; mods y estructuras atraviesan FFI como IDs numéricos estables.

Los siguientes límites siguen siendo reales: el mundo conserva los chunks residentes y no tiene todavía evicción segura con deltas persistidos; falta desglosar el tiempo de construcción de cada chunk frente al coste de recoger resultados; no hay occlusion culling ni sistema regional de pueblos/ruinas conectadas. El motor ya registra p50/p95/p99 de frame time, tiempo de la bomba de generación, CPU meshing, subida GPU, bytes de subida, cola de generación y MiB de bloques/mallas/GPU. La fase 1 añade el tiempo directo de `MakeChunk` y lo expone en ese mismo log. No se sustituye el renderer actual, porque ya usa buffers persistentes por chunk y presupuestos adaptativos.

### Generación antes de la fase 1

La generación v2 de Rust ya ofrece variación de biomas, ríos, océanos, cuevas, estratos, minerales y vegetación. También existe la colocación determinista de una ruina simple y las estructuras declaradas por mods, confinadas al chunk propietario. Faltan hitos reconocibles por bioma y una jerarquía de estructuras por región.

## Cambios implementados en fase 1

1. `GetSurfaceHeight` localiza el chunk una vez y lee directamente su columna.
2. `GetMinimapSurfaceSample` devuelve altura, bloque de superficie y presencia de agua desde una sola referencia al chunk.
3. `WorldRevision` invalida la caché después de editar bloques o publicar chunks.
4. El minimapa de 7×7 se regenera solo cuando cambia el centro cuantizado, la orientación o la revisión del mundo.
5. La coordenada se actualiza por separado de la geometría.
6. La flecha del jugador muestra ocho rumbos.
7. El terreno del mapa diferencia agua, arena, nieve/hielo, roca, barro, altura y chunks no cargados.
8. El panel ampliado obtiene una cuadrícula 13×13 a mayor cobertura y no repinta el HUD oculto.
9. Se corrige el refresco que ignoraba la preferencia de minimapa oculto.
10. Visibilidad, forma y esquina se guardan en sidecar `.hud` con versión, tamaño limitado, rechazo de symlinks y escritura temporal atómica. MFVOX no se modifica.
11. La generación aumenta a v3 conservando los cálculos de ruido v2. Los guardados antiguos continúan usando su versión almacenada.
12. Mundos nuevos pueden generar una torre forestal, un pozo de arenisca desértico o un santuario de hielo. La colocación usa hash del seed/chunk, bioma, suelo seco, pendiente acotada y footprint interno del chunk.

## Límites que permanecen abiertos

La fase 1 no implementa niebla de guerra persistente, iconos de estructuras/mobs, waypoints, mapas compartidos por LAN, rutas o mapas por dimensión. Tampoco se hace evicción de chunks: hacerlo sin guardar primero los deltas de bloques podría perder construcciones del jugador, por lo que queda para fase 2 con diseño y pruebas de persistencia.

## Plan de 100 mejoras reales

### Fase 1 — mejoras inmediatas y compatibles (1–34)

1. Cachear alturas de superficie por chunk.
2. Obtener una muestra del minimapa con una sola búsqueda de chunk.
3. Invalidar el mapa por revisión global del mundo.
4. Evitar reconstruir HTML si el terreno muestreado no cambió.
5. Separar coordenadas de la geometría del mapa.
6. Crear una vista ampliada con más celdas y mayor cobertura.
7. Corregir el estado visual al ocultar/mostrar el minimapa.
8. Indicar el rumbo del jugador con ocho direcciones.
9. Colorear agua, arena, nieve, roca, barro y elevación.
10. Mostrar chunks no generados como desconocidos.
11. Persistir forma, visibilidad y esquina del mapa por mundo.
12. Probar coherencia entre altura de terreno y altura del minimapa.
13. Probar invalidación tras romper/colocar bloques.
14. Medir tiempo CPU real de `MakeChunk` por chunk, separado de la bomba de resultados.
15. Mantener medición del meshing CPU por chunk y perfil gráfico ya presente.
16. Mantener bytes de subida GPU por frame ya presentes.
17. Mantener p50/p95/p99 de frame time ya presentes.
18. Mantener métricas de profundidad de cola y MiB de bloques/mallas/GPU ya registradas.
19. Probar determinismo de landmarks y generación entre ABI.
20. Conservar reutilización de buffers de trabajo y reservas limitadas ya existentes.
21. Añadir perfiles de estructura por bioma.
22. Generar torres de vigilancia forestales.
23. Generar pozos de arenisca en desiertos.
24. Generar santuarios de hielo en biomas fríos.
25. Rechazar estructuras en agua o pendientes bruscas.
26. Confinar landmarks a un chunk para evitar medias estructuras.
27. Preservar versión de ruido de mundos guardados.
28. Probar determinismo de landmarks por seed/chunk.
29. Diferenciar materiales de terreno con clases de mapa.
30. No actualizar el minimapa HUD cuando el mapa ampliado está abierto.
31. Mantener el fallback Android si falla RmlUi.
32. Registrar diagnóstico GPU/driver.
33. Comprobar recursos base en el APK de cada actualización.
34. Validar arranque, guardado y reapertura en CI.

### Fase 2 — mundo persistente, mejor streaming y estructuras regionales (35–67)

35. Evicción LRU solo de chunks limpios y persistidos.
36. Guardar deltas de bloques antes de evicción.
37. Rehidratar chunks desde terreno base más deltas.
38. Guardado incremental por chunk sucio.
39. Compresión de regiones persistidas.
40. Presupuesto adaptativo de generación según p95 de frame time.
41. Bajar prioridad de generación al abrir inventario.
42. Priorizar chunks en la dirección de movimiento.
43. Predicción de chunks según velocidad y rumbo.
44. Cancelar jobs obsoletos selectivamente.
45. Reutilizar muestras de ruido/columnas entre mapa y generación.
46. Pasar features de superficie a una fase posterior.
47. Estructuras por región, no evento aislado por chunk.
48. Structure starts y bounding boxes multi-chunk.
49. Pueblos pequeños con caminos y edificios conectados.
50. Campamentos abandonados.
51. Ruinas subterráneas con salas y pasillos.
52. Minas abandonadas con raíles y soportes.
53. Faros y torres costeras.
54. Puentes en ríos y barrancos.
55. Oasis con palmeras y pozos.
56. Aldeas de taiga con arquitectura propia.
57. Santuarios en pasos de montaña.
58. Estructuras de pantano sobre pilotes.
59. Templos de jungla con mecanismos de bloques existentes.
60. Variantes de ruinas por bioma y altura.
61. Cofres con loot tables deterministas y versionadas.
62. Reglas de separación para que los pueblos no se solapen.
63. Footprints que validen todas las columnas, no solo el centro.
64. Referencias de estructuras que continúan en chunks vecinos.
65. Decoración por densidad y distancia.
66. Cap de entidades por región/bioma.
67. Pruebas de estructuras al borde, guardado y recarga.

### Fase 3 — cartografía avanzada, rendering y ecosistemas (68–100)

68. Niebla de guerra persistente por jugador.
69. Regiones descubiertas guardadas.
70. Iconos de aldeas, ruinas, portales y estructuras.
71. Indicadores acotados de entidades cercanas.
72. Waypoints editables y etiquetas.
73. Brújula con escala.
74. Rutas guardadas y navegación de vuelta.
75. Mapas por dimensión.
76. Compartir mapas y waypoints en LAN.
77. Caché de mapa por región independiente de los chunks de render.
78. Zoom escalonado con niveles de detalle.
79. Sombreado de relieve de bajo coste.
80. Líneas de contorno opcionales.
81. Ríos y lagos continuos entre chunks.
82. Culling por oclusión por regiones.
83. LOD guiado por error de pantalla.
84. Hysteresis de LOD para evitar saltos.
85. Occlusion queries selectivas en drivers compatibles.
86. Agrupación de materiales/atlas por draw call.
87. Instancing de vegetación repetida.
88. Submallas/meshlets por región.
89. Buffers GPU persistentes cuando el driver lo permita.
90. Presupuesto VRAM y liberación LRU de buffers GPU.
91. Reutilizar buffers temporales para meshes/partículas.
92. Iluminación ambiental por probes de chunk.
93. Cálculo incremental de luz local.
94. Oclusión de luz en cuevas y estructuras.
95. Sombras direccionales escalables.
96. Clima y cielo persistentes por región.
97. Rayos con impacto y audio sincronizados.
98. Audio ambiental según biome/hora.
99. Ecosistemas con crecimiento determinista.
100. Benchmarks automáticos con escenas y dispositivos de referencia.

## Compatibilidad

No se cambian IDs de bloques ni formato MFVOX. Los mundos antiguos conservan generationVersion 1 o 2; los mundos nuevos usan v3. La generación v3 mantiene el muestreo de terreno v2 y añade solo landmarks. No se retiran Java ni los formatos anteriores. No se activa evicción de chunks hasta tener persistencia de deltas probada.
