# 100 mejoras técnicas y jugables para Minefade 1.x

**Base obligatoria:** Minefade 1.0.0, commit `bc4320a37450c0133d0cf33b328d2cfb34a4428f`. Esta lista no autoriza mezclar código de 2.4.x. Las funciones actuales se conservan hasta que su sustituto esté probado.

## Fase 1 — Interfaz, controles y flujo de juego

1. Barra rápida sin números: icono real del objeto y cantidad.
2. Resaltado de selección claro, con contraste para pantallas pequeñas.
3. Contador FPS visible y opción para ocultarlo.
4. Panel de rendimiento opcional con tiempos de frame, chunks y memoria.
5. Minimapa persistente con jugador, orientación y coordenadas.
6. Mapa ampliado con el mismo muestreo del minimapa.
7. Inventario único, sin una segunda pantalla negra.
8. Inventario de 36 espacios con cuadrícula adaptable y todos los espacios accesibles.
9. Casillas de equipo con iconos, estado y durabilidad.
10. Indicador de cantidad y durabilidad en cada casilla.
11. Resaltado de objeto seleccionado y descripción legible.
12. Paneles de inventario con estilo pixel-art, bordes nítidos y paleta coherente.
13. Apertura de fabricación únicamente al tocar una mesa de fabricación.
14. Cierre de fabricación vuelve al mundo, no a otra pantalla de inventario.
15. Dos recetas por fila en móviles.
16. Icono del objeto producido en cada receta.
17. Iconos de todos los ingredientes requeridos.
18. Cantidad requerida visible junto a cada ingrediente.
19. Nombre del ingrediente al tocar su icono.
20. Buscador de recetas por nombre dentro del panel.
21. Filtros por categoría de receta.
22. Filtro para mostrar solo recetas fabricables.
23. Recetas fabricables con color y estado visual propio.
24. Recetas no fabricables diferenciadas sin ocultar sus requisitos.
25. Vista previa de salida y cantidades antes de fabricar.
26. Menú de pausa con Reanudar, Ajustes y Guardar y salir.
27. Guardar y salir vuelve al menú inicial sin finalizar la aplicación.
28. Ajustes accesibles desde pausa y persistentes entre sesiones.
29. Confirmación cuando una operación pueda descartar cambios.
30. Controles táctiles con zonas activas amplias.
31. Distribución para zurdos y diestros sin solapamientos.
32. Interfaz de respaldo Android coherente con la interfaz principal.
33. Escalado de texto y controles para diferentes densidades y relaciones de aspecto.

## Fase 2 — Mundo, generación y rendimiento del motor

34. Ampliar el rango vertical del mundo a Y=-72…144, con coordenadas negativas reales.
35. Versionar el generador para no alterar mundos antiguos silenciosamente.
36. Migrar el formato MFVOX/MFWorld con lectura retrocompatible.
37. Dividir chunks en secciones verticales para actualizar solo las secciones modificadas.
38. Muestreo 3D de densidad para cuevas con formas volumétricas.
39. Túneles sinuosos con variación vertical y ramificaciones.
40. Grandes cavernas y cámaras conectadas.
41. Cuevas pequeñas y grietas de transición.
42. Biomas subterráneos con decoración propia.
43. Bolsas de agua y acuíferos con límites coherentes.
44. Distribución de minerales por profundidad y bioma.
45. Vetas de mineral conectadas en vez de bloques aislados.
46. Variantes de tamaño y rareza de vetas con semilla determinista.
47. Ríos con cauce continuo entre chunks.
48. Lagos y estanques con orillas graduadas.
49. Cascadas donde el relieve lo permita.
50. Erosión y curvas de altura para montañas y valles.
51. Llanuras con variación suave y sin ruido excesivo.
52. Suelo, subsuelo y césped propios por bioma.
53. Variantes de color y forma de hierba por clima y bioma.
54. Árboles con siluetas y densidades distintas por bioma.
55. Arbustos, flores, raíces y vegetación de suelo por bioma.
56. Transiciones graduales entre biomas para evitar fronteras artificiales.
57. Temperatura, humedad, continentalidad y erosión como variables independientes.
58. Estructuras con colocación determinista y validación de terreno.
59. Aldeas, ruinas, campamentos y puntos de interés compatibles con chunks.
60. Generación asíncrona priorizada por distancia y dirección de movimiento.
61. Cola de generación con presupuesto por frame.
62. Límite de memoria y liberación de chunks lejanos.
63. Construcción de mallas fuera del hilo de render.
64. Revisión de revisiones de chunk y vecindad para evitar mallas obsoletas.
65. Regeneración de caras en los límites cuando cambia un bloque vecino.
66. Meshing greedy por material y orientación.
67. Culling de caras internas y bloques completamente ocultos.
68. Culling de frustum y oclusión medidos en dispositivos móviles.
69. LOD de terreno y entidades según distancia.
70. Subida incremental de buffers GPU con presupuesto por frame.

## Fase 3 — Combate, entidades, audio y gráficos

71. Ataque con toque corto sobre la entidad apuntada, sin botón dedicado.
72. Detección de objetivo con alcance y línea de visión.
73. Reacción visual inmediata al recibir daño.
74. Retroceso, invulnerabilidad breve y feedback de impacto.
75. Daño y durabilidad de armas coherentes.
76. Diferencias de daño por tipo de herramienta y entidad.
77. Cargar animales agachándose y tocándolos, con límites de tamaño y seguridad.
78. Jerarquía de huesos consistente para jugador y entidades.
79. Sincronizar rotación de brazo, antebrazo y mano.
80. Animación de brazo en primera persona al minar, colocar y atacar.
81. Ciclos de caminar, correr, agacharse, saltar, caer y reposo.
82. Animación de alas de gallina con amplitud y velocidad naturales.
83. Corregir cuernos y piezas rígidas para que no oscilen indebidamente.
84. Ojos y rasgos faciales presentes en todos los modelos que los necesiten.
85. Texturas de entidades con paletas y resolución coherentes.
86. Modelos con proporciones, pivotes y cajas de colisión verificadas.
87. Controladores de animación por estado y transiciones sin saltos.
88. Animación de daño, muerte, alimentación y reproducción cuando aplique.
89. LOD de modelos y animaciones para entidades lejanas.
90. Sonidos animales originales o con licencia compatible, con atribución registrada.
91. Variaciones de tono, volumen y selección aleatoria para evitar repetición mecánica.
92. Sonidos de pasos según tierra, césped, piedra, hojas, tablones, troncos, ladrillo y otros materiales.
93. Al menos 20 familias de sonido de rotura por material.
94. Atenuación espacial y oclusión de audio.
95. Mezcla de ambiente, criaturas, pasos, interfaz y acciones con prioridades.
96. Agua con normales animadas, reflejos aproximados y transparencia estable para móviles.
97. Iluminación ambiental y oclusión ambiental sin artefactos en límites de chunk.
98. Sombras con calidad escalable, distancia limitada y presupuesto de GPU.
99. Sistema de shaders con perfiles Bajo/Medio/Alto, compilación validada y fallback seguro.
100. Pruebas de rendimiento, guardado, carga, cambios de mundo, regresiones visuales y estabilidad en Android físico.

## Criterios técnicos de aceptación

- Cada cambio debe tener prueba de regresión o una lista manual reproducible.
- No declarar una función terminada solo porque compila.
- Verificar instalación, arranque, partida, guardado y reapertura en Android físico.
- Medir FPS, percentiles de frame-time, memoria y tiempo de generación; no inventar cifras.
- Mantener la compatibilidad de los mundos existentes y registrar cualquier migración.
- Mantener Java solo como puente Android mientras la lógica Rust equivalente no haya superado pruebas.

## Referencias técnicas consultadas

- Android Developers, CPU/GPU optimization tips: https://developer.android.com/games/optimize/optimization-tips
- Android Developers, OpenGL ES graphics configuration: https://developer.android.com/games/agdk/configure-graphics
- Voxel Tools, procedural generation and 3D cave construction: https://voxel-tools.readthedocs.io/en/latest/procedural_generation/
- Microsoft Learn, animation data and animation controllers: https://learn.microsoft.com/en-us/minecraft/creator/documents/animationsvscontrollers
- Microsoft Learn, entity animation overview: https://learn.microsoft.com/en-us/minecraft/creator/documents/animations/animationsoverview
- Microsoft Learn, resource-pack content structure: https://learn.microsoft.com/en-us/minecraft/creator/documents/comprehensivepackcontents

Estas referencias se usan como principios técnicos y ejemplos de arquitectura; no se copian assets, código ni contenido protegido.
