# Minefade 1.0.0 — auditoría y 100 mejoras implementables

**Base de trabajo:** línea de juego Minefade 1.0.0, versionCode Android 38.  
**Regla:** este documento separa lo que ya existe, lo que se ha cambiado en esta rama y lo que sigue siendo una propuesta. Una definición de datos o un test estático no demuestra que la función se comporte correctamente en Android.

## Cambios aplicados en esta rama

- Barra rápida: se eliminan los números impresos de los nueve slots; el motor sigue inyectando icono, cantidad y durabilidad.
- Combate táctil: se elimina el botón dedicado y un toque corto no desplazado comprueba si hay una entidad delante; si se confirma el impacto, consume el toque para evitar colocar o minar un bloque accidentalmente.
- Inventario: se introduce una paleta pixel-art de madera/pergamino y se elimina el botón de fabricación de esa pantalla.
- La fabricación se conserva ligada a la interacción con la mesa de trabajo.

## 100 mejoras reales para Minefade

### Renderizador y geometría
1. Oráculo de malla que compare caras visibles esperadas con caras generadas en escenas voxel pequeñas.
2. Pruebas de caras fantasma después de romper y recolocar bloques repetidamente.
3. Máscaras de cobertura por cara para losas, escaleras, vallas y formas parciales.
4. Revisión de costuras en los seis límites de cada chunk, incluidas coordenadas negativas.
5. Separación estricta de geometría opaca, cutout, transparente y fluidos.
6. Ordenación de transparencia por chunk/cámara con límite de memoria y fallback correcto.
7. Publicación atómica de mallas opacas y transparentes para evitar mezclar revisiones.
8. Rechazo de resultados de meshing cuyo snapshot o vecinos hayan cambiado.
9. Culling de frustum conservador con pruebas de cajas parcialmente visibles.
10. Oclusión entre chunks solo cuando la cobertura de las caras lo demuestre.
11. LOD de decoración que nunca elimine terreno, cuevas ni estructuras.
12. Reutilización de VBO/IBO y arenas GPU para reducir asignaciones.
13. Instancing de geometría repetida donde reduzca draw calls en GLES.
14. Atlas con padding/gutters y pruebas contra bleeding de texturas.
15. Diagnóstico visual de normales, UV, chunk, material y capa de render.

### Generación de mundo
16. Extender el rango vertical a Y=-72..144 mediante una nueva versión de generación.
17. Migración versionada para que los mundos antiguos no cambien silenciosamente.
18. Cuevas con varios perfiles: estrechas, cámaras, túneles y sistemas conectados.
19. Distribución de minerales dependiente de altura y bioma, con semillas reproducibles.
20. Vetas de mineral con tamaños y frecuencias controladas por curvas deterministas.
21. Ríos con cauce continuo y conexión entre chunks.
22. Lagos con bordes naturales y prevención de agua flotante.
23. Montañas con perfiles diferenciados y transiciones graduales.
24. Llanuras, mesetas, colinas y valles con siluetas propias.
25. Estructuras con rotación, protección contra solapamientos y colocación trans-chunk.

### Rendimiento y memoria
26. Scheduler persistente de generación y meshing con cola acotada.
27. Prioridad por distancia, visibilidad y dirección de movimiento del jugador.
28. Deduplicación de trabajos por coordenada y revisión.
29. Cancelación de trabajos obsoletos al cambiar de mundo o alejarse.
30. Presupuesto de subida GPU por bytes y milisegundos por frame.
31. Backpressure entre CPU y GPU para evitar picos de carga.
32. Pool de buffers temporales y memoria reutilizable para snapshots.
33. Streaming de recursos de audio y texturas bajo demanda.
34. Presupuesto de RAM por chunks, mallas, entidades y recursos.
35. Perfiles p50/p95/p99 de frame time y pruebas de sesiones largas.

### Interfaces y controles
36. Inventario de 36 espacios en una cuadrícula adaptativa que no oculte casillas.
37. Vista de personaje/equipo separada de la cuadrícula de objetos.
38. Estilo pixel-art coherente con bordes cuadrados, madera, pergamino e iconos legibles.
39. Fabricación accesible únicamente desde la mesa de trabajo en el mundo.
40. Buscador de recetas integrado en la propia pantalla, sin depender del chat.
41. Filtros por categoría con estado activo claramente visible.
42. Filtro «Solo fabricables» calculado con inventario y estación actuales.
43. Dos recetas por fila con tamaño adaptable a pantallas estrechas.
44. Icono del resultado, iconos de ingredientes y cantidades en cada receta.
45. Nombre emergente del ingrediente al tocar su icono.
46. Colores distintos para recetas fabricables, bloqueadas y estación ausente.
47. Menú de pausa con Reanudar, Ajustes y Guardar y salir al menú inicial.
48. Confirmación real de guardado antes de abandonar la partida.
49. Escalado táctil con objetivos de al menos 48 dp donde sea viable.
50. Pruebas multitáctiles para inventario, cámara, movimiento y botones simultáneos.

### Combate y supervivencia
51. Ataque por toque corto sobre entidad enfocada, sin botón separado.
52. Comprobación de alcance y línea de visión para evitar golpes a través de paredes.
53. Feedback de impacto con flash, partículas y animación breve.
54. Reacción de retroceso proporcional al tipo de criatura.
55. Daño de arma derivado de datos de objeto y no solo del nombre del archivo.
56. Enfriamiento de ataque y ventana de animación para evitar daño ilimitado por taps.
57. Drops por entidad definidos en datos y validados antes de aparecer.
58. Protección contra ataques durante inventario, pausa o transición de mundo.
59. Indicador de objetivo y salud para entidades hostiles.
60. Pruebas de combate en supervivencia, creativo, aventura y multijugador.

### Entidades, modelos y animaciones
61. Rig coherente de jugador con manos vinculadas a antebrazos.
62. Animación de brazo visible al minar y golpear en primera y tercera persona.
63. Modelo de gallina con alas de longitud y pivotes corregidos.
64. Frecuencia de aleteo de gallina limitada por estado de movimiento.
65. Ojos y rasgos faciales presentes en todas las criaturas que los necesitan.
66. Animación de cuernos de vaca ligada a cabeza/cuello y no a oscilación permanente.
67. Blending entre reposo, caminar, correr, comer, recibir daño y morir.
68. Actualización de malla de entidad solo cuando cambian pose, modelo o material.
69. Culling y límites de animación para grandes poblaciones.
70. Validación de rigs y clips para detectar huesos, pivotes y escalas inválidas.

### Audio
71. Pasos distintos para tierra, césped, piedra, hojas, tablones, troncos y ladrillo.
72. Variantes aleatorias por material para evitar repetición audible.
73. Sonidos de ruptura específicos para al menos veinte familias de bloques.
74. Mezcla de distancia y atenuación espacial por entidad y fuente.
75. Variación moderada de tono y volumen sin cambiar los sonidos de salto, daño ni ruptura base solicitados.
76. Banco de sonidos de animales con licencias verificables y atribución guardada.
77. Prioridad y límite de voces para evitar saturación en escenas con muchos mobs.
78. Pruebas de latencia y liberación de recursos de audio al cambiar de mundo.

### Agua, iluminación y shaders
79. Agua con normales animadas y reflejos de bajo coste, con perfil móvil.
80. Profundidad y color del agua según distancia y profundidad.
81. Transparencia de agua estable junto a vidrio y otras superficies.
82. Sombras de contacto con límites de coste y sin parpadeo.
83. Iluminación hemisférica por orientación y exposición al cielo.
84. Ciclo día/noche con transición continua y colores de ambiente.
85. Perfiles de shader escalables para GPU Mali y Adreno.

### Mods y multijugador
86. Registro namespaced único para bloques, objetos, entidades y recetas.
87. Recursos de mods con validación de hash, tamaño, ruta y formato.
88. Dependencias y conflictos resueltos antes de cargar el mundo.
89. Pantallas RML/RCSS de mods conectadas realmente al runtime y con acciones permitidas.
90. Sustitución de contenido vanilla con prioridades y rollback.
91. Manifiesto de mods por mundo para impedir cargas incompatibles.
92. Eventos de juego seguros para bloques, entidades, jugador y fabricación.
93. Negociación de huellas de contenido en LAN antes de sincronizar una partida.

### Calidad, guardado y accesibilidad
94. Guardado regional con journal, checksum y recuperación tras interrupción.
95. Pruebas de compatibilidad de todos los formatos de mundo anteriores.
96. Telemetría local de rendimiento que el usuario pueda activar/desactivar.
97. Pruebas automatizadas de rotación, pérdida/restauración de EGL y reanudación.
98. Pruebas de accesibilidad de contraste, tamaño de texto y foco.
99. Matriz de dispositivos Android de baja, media y alta capacidad.
100. Puerta de release que exija CI verde, APK verificado, checksum y prueba de instalación/arranque.

## Criterios de aceptación obligatorios

- No marcar una función como terminada solo por existir su archivo, botón o esquema.
- Cada sistema debe tener prueba unitaria, prueba de integración y comprobación en APK cuando corresponda.
- El APK debe indicar versión, versionCode, SHA-256, ABI y commit exacto.
- Una prueba de emulador no sustituye la prueba física en Android/Mali.
- No eliminar implementaciones Java/C++ existentes hasta validar sus sustitutos Rust en la misma matriz de pruebas.
