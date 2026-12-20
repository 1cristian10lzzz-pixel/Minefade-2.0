# Minefade — mejoras solicitadas de gameplay y presentación

Base: `release/1.0.4-world-ui-phase1`, derivada de la Release 1.0.3. MF-003 (caras fantasma) permanece cerrado por confirmación del usuario.

## Implementado en este cambio (1.0.4, fase 1)
- Cactus: soporte válido, perímetro horizontal libre, rotura automática al colocar un bloque a su lado.
- Romper un segmento de cactus elimina también todos los segmentos superiores.
- Generación de cactus separada dentro de cada chunk y sin columnas en los bordes, evitando adyacencias entre chunks generados en paralelo.
- Daño por espinas al rozar el volumen de contacto, con cooldown de 0,75 s; se respeta el modo creativo y el cálculo de armadura.
- Pruebas C++ de soporte, adyacencia y rotura en cadena.
- Barra de vida con el mismo tono rojo que el corazón.
- Ajustes de minimapa: mostrar/ocultar, forma cuadrada/circular y cuatro posiciones.
- Control de visibilidad de FPS desde los ajustes de pausa.
- Inventario JEI: catálogo real de recetas clicables a la izquierda y mochila de 36 espacios en 9 columnas a la derecha.
- Panel de crafteo dividido en catálogo a la izquierda y ayuda contextual a la derecha.
- Nuevas variantes de sabana, taiga, llanura nevada, lagos del desierto y océanos por temperatura/profundidad.
- Cuevas con túneles sinuosos y cámaras ampliadas, conservando el volumen de chunk actual.

## Trabajo pendiente (no declarar como terminado)
- Altura -72 a 288: exige migración versionada del almacenamiento de chunks, offsets verticales, colisiones, raycast, mallas, estructuras y guardados. Se conserva la altura 96 para no invalidar mundos existentes.
- Física real de agua/lava: las ondas y animaciones actuales no equivalen a fuentes, propagación y cascadas; falta simulación por ticks con niveles persistentes y pruebas de compatibilidad.
- Clima completo: faltan nubes, tormentas, rayos y truenos; la lluvia visual actual no es un sistema meteorológico completo.
- Carga: falta instrumentar etapas reales de lectura, generación, meshing y subida GPU; no se mostrará progreso inventado.
- Mesa de crafteo: falta rehacer su textura/modelo de atlas y comprobar apertura al tocarla en el mundo. El catálogo de recetas actual se conserva.

## Trabajo pendiente
1. **Textura y modelo del cactus:** rehacer el atlas con píxeles nítidos, espinas laterales y top/bottom diferenciados; el ID 99 y sus referencias de atlas deben mantenerse.
2. **Chat funcional:** conectar el botón HUD al chat de partida con historial, entrada de texto, comandos, envío/recepción LAN y estado offline explícito; no fingir que un mensaje local fue enviado a otros jugadores.
3. **Pausa/ajustes:** asegurar Ajustes en el HUD RmlUi y en el fallback Android; añadir pestañas de vídeo, controles, interfaz, audio y accesibilidad con persistencia.
4. **Inventario JEI:** 36 slots a la derecha en 9 columnas; catálogo de recetas a la izquierda con búsqueda, categorías, ingredientes y botones conectados al sistema CraftRecipe. Craftear mesa y usarla al mirarla/tocarla.
5. **Mesa de trabajo:** rehacer textura/modelo conservando ID, recetas y compatibilidad de mundos.
6. **Agua/lava:** ticks de propagación, fuentes, niveles, caída, cascadas derivadas, interacción y límites de trabajo; separar simulación de animación y mantener guardado determinista.
7. **Altura -72 a 288:** migrar coordenadas, almacenamiento de chunk, malla, raycast, colisiones, estructuras, guardado y carga como un único cambio de formato versionado; no basta con cambiar una constante.
8. **Terreno/biomas:** ampliar biomas y variantes solicitadas (sabana, taigas, tundras, playas, ríos, océanos por temperatura/profundidad, pantanos, junglas, montañas, bosques, badlands, champiñones y más), mejorar biomas actuales y añadir tintes de césped/hojas por clima.
9. **Flores:** modelos y texturas diferenciadas, variantes y distribución por bioma; evitar cruces en X genéricas.
10. **Minimapa:** ajustes persistentes de activar/desactivar, circular/cuadrado, escala, posición, tamaño, opacidad y mejor muestreo de terreno/agua.
11. **Entorno:** sol, luna, nubes, lluvia, rayos/truenos y ciclo día/noche integrados con clima/bioma.
12. **Pantallas de carga:** animación y progreso medido para inicio, conexión, creación/carga de mundos y multijugador; nunca mostrar porcentajes inventados.
13. **Marca:** mostrar solo Minefade en la pantalla previa al juego, sin el número de versión en el nombre visible.

## Criterios obligatorios antes de APK
- Conservar applicationId, firma JKS, ARM64/ARM32, IDs de bloques, assets, inventario, cofres, entidades, estructuras, mods y mundos.
- Abrir, guardar y volver a abrir mundos creados en 1.0.2.
- Ejecutar pruebas C++/Rust/Python, validar firma con apksigner e instalar sobre 1.0.2 sin desinstalar.
- Verificar chat, pausa, ajustes, inventario, crafteo, minimapa y cactus en emulador y dispositivo Android físico.
- No publicar APK hasta que CI genere el artefacto y todas las verificaciones anteriores pasen.
