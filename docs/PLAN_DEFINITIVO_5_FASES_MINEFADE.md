# Minefade — plan definitivo de cinco fases

Base de integración: continuidad Minefade 1.1.5 (versionCode 54), derivada de release/1.1.5-repository-refresh. Repositorio principal: 1cristian10lzzz-pixel/Minefade-1.0.

**Regla absoluta de conservación:** ningún bloque, ítem, receta, entidad, mundo, identificador, formato de guardado ni recurso existente se elimina o reutiliza con otro significado. Las sustituciones se hacen con compatibilidad temporal; no se retira el sistema anterior hasta demostrar paridad con pruebas.

**Estado:** este documento define alcance y criterios de aceptación; no declara implementadas las funciones pendientes.

## Reglas técnicas transversales

1. Antes de migraciones: copia de seguridad de mundos, snapshot verificable y checksum. Guardados mediante archivo temporal, fsync y rename atómico; journal de recuperación y detección de escritura incompleta.
2. Versionar por separado Android versionCode/versionName, ABI Rust/C++, formato de mundo, versión de generación, catálogo de bloques/ítems y API de mods.
3. IDs inmutables: verificar IDs libres en todos los registros, recetas, inventarios, drops, atlas, modelos, colisiones y serialización.
4. Pruebas reproducibles: seeds fijas, coordenadas negativas, bordes/esquinas de chunks, guardados antiguos, ARM64/ARMv7, recreación EGL, pausa/reanudación y sesiones prolongadas.
5. Instrumentación: FPS y frame-time p50/p95/p99, RAM, memoria GPU, chunks pendientes, tiempo de generación/meshing/upload, errores GLES y estado térmico.
6. Migrar a Rust la lógica portable y determinista. Mantener Java/Kotlin solo donde Android requiera ciclo de vida, permisos, SAF o servicios del sistema hasta que exista sustituto probado. Mantener C++/GLES/RmlUi como adaptadores de plataforma donde dependan directamente de esas APIs.
7. Validar límites, rutas, hashes, dimensiones y tamaños de texturas/modelos/sonidos/mundos/mods. Los errores deben ser recuperables y descriptivos, no cierres del juego.

## Fase 1 — Controles, minimapa, guardado y estabilidad

### Controles y HUD
- Un único esquema táctil: cuatro direcciones, salto, agacharse, atacar, romper, colocar, usar, inventario, chat, perspectiva y pausa.
- Sustituir letras y emojis por iconos vectoriales propios, con estados normal/pulsado/deshabilitado y zonas táctiles de al menos 48 dp.
- Multitáctil real: pointerId por dedo, captura/liberación del mismo control y cámara independiente; un segundo dedo no debe robar el primer toque.
- Verificar cada acción completa: toque → evento HUD → acción del motor → cambio de estado observable.
- Modo zurdo, escala/posición del HUD y restauración de valores por defecto.
- Perspectiva con icono vectorial de ojo, sin texto; comprobar el cambio de cámara y la opción de ocultar el botón.

### Minimap
- Eliminar panel blanco; fondo transparente/oscuro, tiles legibles y contraste estable en todos los biomas.
- Ubicar dentro del área segura sin tapar barra rápida ni controles. Debe abrir/cerrar el mapa ampliado.
- Alcance compacto de **32×32 bloques** alrededor del jugador. Usar atlas de baja resolución y actualización incremental, no miles de nodos UI por frame.
- Norte fijo o rotación con cámara, jugador centrado, coordenadas opcionales y actualización al cambiar de chunk.
- El ajuste de minimapa debe apagar también las consultas de mundo.

### Pausa y persistencia
- Pausa real: detener simulación, mantener UI/audio coherentes y reanudar sin duplicar ticks ni dejar controles capturados.
- Guardar y salir solo después de confirmar escritura; impedir dos guardados concurrentes.
- Probar crear → entrar → pausar → reanudar → guardar → salir → cerrar app → reabrir → volver al mundo.
- Probar interrupción durante guardado, poco espacio, permisos revocados y recreación de Surface/EGL.
- Resolver el fallo actual del smoke test: el build entra al mundo y carga mallas, pero no registra HUD action received: pause. No se acepta la fase hasta verificar el hit-target real y el estado pausado/reanudado.

**Cierre:** controles individuales y combinados aprobados; pausa/reanudación y reapertura probadas en emulador y Android real; minimapa 32×32 sin panel blanco ni caída medible de FPS; mundos anteriores conservados.

## Fase 2 — Terreno, vegetación y biomas

### Terreno y recursos
- Hierba con cara superior de césped real, laterales con transición hierba/tierra y parte inferior coherente.
- Verificar atlas UV, mipmaps, padding, orientación y filtrado para evitar bleeding/texturas negras.
- Pruebas de que cada ID dispone de textura/modelo/colisión/sonido/drops/receta según corresponda.
- Generación de recursos determinista: dos ejecuciones consecutivas producen exactamente los mismos archivos.

### Flores, hojas y árboles
- Modelo y textura propios por variante de flor: silueta, altura y color característicos; cutout sin bordes negros.
- Hojas de mayor calidad conservando el estilo actual: grupos, nervaduras sutiles, variación cromática y transparencia correcta.
- Familias completas de árboles: tronco, hojas, madera, tablones, losas, escaleras, vallas, puertas, trampillas, botones, placas y recetas.
- Variantes de altura, anchura, inclinación y densidad; evitar troncos cortados, copas desconectadas y árboles flotantes.
- Crecimiento persistente de brotes por etapas, guardado y con requisitos de luz/agua/espacio; coste por tick limitado.

### Biomas y worldgen
- Biomas con paletas, temperatura/humedad, color de hierba/hojas/agua, árboles, flores, suelo y estructuras propias.
- Mejorar biomas actuales mediante el mismo sistema de datos, sin lógica especial duplicada.
- Integrar el trabajo de biomas existente solo tras reconciliar IDs/tablas C++ y Rust, catálogo, atlas, recetas, drops, colisiones, guardados y fallback.
- Worldgen versionado: mundos antiguos conservan su algoritmo; solo mundos nuevos usan la nueva versión. Nunca regenerar terreno ya explorado.
- Golden seeds, coordenadas negativas, límites de chunk, estructuras trans-chunk, cuevas, ríos, costas y distribución de biomas.

**Cierre:** IDs anteriores intactos; mundos antiguos conservan terreno; misma seed produce el mismo mundo nuevo; todos los recursos se registran sin errores.

## Fase 3 — Jugador, objetos, entidades y combate

### Jugador y animaciones
- Mejorar modelo, textura, proporciones y rig sin cambiar hitbox ni formato de guardado.
- Primera persona: quitar solo el cubo grande que tapa la vista; conservar mano y muñequera.
- Tercera persona: mostrar objetos sostenidos/equipados con transformaciones por mano, postura y perspectiva.
- Blending de reposo, caminar, correr, saltar, caer, aterrizar, nadar, atacar, recibir daño y morir.
- Evitar saltos de pose y mantener coste de animación acotado.

### Objetos y físicas
- Revisar modelos e iconos de herramientas, armas y armaduras; escala coherente en inventario, mano y mundo.
- Objetos soltados con impulso, gravedad, colisión, fricción, reposo, apilado y recogida por proximidad.
- Sin giro infinito: rotación amortiguada y reposo estable. No atravesar suelo, quedar inaccesible ni bloquearse en paredes.
- Pooling y límites de simulación por distancia para reducir asignaciones y trabajo innecesario.

### Interacción y combate
- Combate con alcance, cooldown, daño, armadura, retroceso, invulnerabilidad breve, impactos y feedback audiovisual; reglas centralizadas.
- Cargar animales pacíficos agachándose y tocando la entidad, con límites de tamaño/peso y animación.
- Cargar jugadores con opción por mundo controlada por anfitrión, sincronizada en LAN y protegida contra abuso.
- Raycasts y colisiones coherentes con bloques parciales; no golpear a través de paredes.
- IA con navegación presupuestada, percepción, obstáculos, recuperación de atascos y límites por área.

**Cierre:** animaciones sin clipping grave; objetos sostenidos correctos en ambas perspectivas; física y recogida fiables; combate reproducible; cargar entidades/jugadores respeta ajustes y red.

## Fase 4 — Agua, fluidos y natación

### Renderizado
- Agua, lava y otros fluidos con materiales separados, transparencia, color/profundidad, reflejos estilizados, niebla subacuática y superficie animada.
- Evitar caras internas, sorting inestable, z-fighting, halos y superficies dentro de sólidos.
- Iluminación/emisión por material; agua y lava no comparten reglas incorrectas.

### Simulación
- Separar simulación física del shader: oleaje visual no equivale a propagación real.
- Simulación determinista por ticks, cola de actualizaciones y presupuesto por frame; sin barridos globales.
- Interacciones con terreno, fuentes, caída, contención y vecinos con coste limitado.
- Recoger/colocar líquidos únicamente con cubo; interacción directa con bloque no llena ni vacía recipientes.

### Natación
- Estados explícitos: tierra, entrada, sumergido, flotación, nado, buceo, salida y caída al agua.
- Animaciones de entrada, zambullida, brazada, flotación, respiración y salida; transiciones suaves.
- Flotabilidad, resistencia, impulso, velocidad vertical y cámara subacuática; compatible con el HUD único.
- Probar cascadas, ríos, piscinas, agua/lava en contacto, bloques parciales y límites de chunk.

**Cierre:** fluidos deterministas y acotados; sin picos de ticks/FPS al explorar; natación/transiciones correctas; cubos funcionales.

## Fase 5 — Ajustes, interfaces, integración y Release

### Interfaces y búsqueda
- Jerarquía visual, espaciado, tipografía, iconos vectoriales, foco y animaciones discretas.
- Lista de mundos: módulos junto a Salir; buscador entre Salir y módulos. Buscar mundos y logros por nombre sin bloquear el hilo UI.
- Navegación coherente en pausa, inventario, ajustes, mundos, logros y mods. Cada botón con acción real, estado de carga/error y retorno seguro.
- Eliminar pantallas negras y controles que solo parezcan funcionales.

### Ajustes obligatorios
- Distancia de chunks de 2 a 16.
- Activar/desactivar niebla, nubes, luna y sol.
- Activar/desactivar minimapa y coordenadas.
- Mostrar días jugados desde el reloj persistente del mundo.
- Elegir perspectiva y mostrar/ocultar su botón.
- Límite de FPS con cuatro opciones discretas.
- Balanceo de cámara y mano al caminar/correr, configurables.
- Permitir/prohibir cargar jugadores por mundo.
- Cada ajuste debe guardarse, restaurarse y aplicarse sin reiniciar cuando sea seguro.

### Integración y Release
- Pruebas de regresión de cada ajuste y migración de preferencias.
- Perfiles de calidad adaptativos, límites CPU/GPU/RAM, sesiones largas y pruebas térmicas.
- Rust fmt/test/clippy, C++ tests, Python tests, APK ARM64/ARMv7 y smoke tests Android.
- Verificar applicationId, versionCode creciente, firma persistente, APK no depurable, SHA-256 e instalación sobre versión anterior sin desinstalar.
- Cada ejecución debe producir ZIP descargable con APK y evidencias. Separar APK debug de validación y Release firmada.
- Clave privada fuera de Git. Si faltan secretos, producir solo candidato de validación y declarar el bloqueo.
- Mantener Release en borrador hasta validar instalación/actualización y guardado en dispositivo físico.

**Cierre:** ajustes persistentes; búsqueda correcta; CI verde en el SHA exacto; Release firmada, ZIP, checksum y evidencia física.

## Prioridad de implementación

1. Resolver pausa/reanudación que bloquea el smoke test y recuperar ZIP candidato marcado como no validado.
2. Cerrar persistencia/compatibilidad de mundos antes de migrar catálogo o generación.
3. Corregir caras fantasma/faltantes con oráculo geométrico y revisiones de sección/vecinos.
4. Eliminar picos de generación/meshing/upload con snapshots, pool fijo, scheduler y presupuestos.
5. Completar controles/minimapa; luego biomas/contenido; después entidades/combate; luego fluidos; por último UI/ajustes y Release.

**Regla de entrega:** cada actualización de juego genera commit, pruebas, APK y ZIP. Si falla una prueba, el paquete se marca como candidato no validado; nunca se etiqueta como estable ni sustituye una Release anterior.


## Registro de actualización — 17-12-2026

- Se implementó el minimapa compacto 32×32 (1.024 muestras), ocultación por panel y fondo opaco oscuro; el toggle existente en Ajustes conserva su persistencia por mundo.
- El generador de atlas ahora aplica texturas de hierba por cara (`grass_top`, `grass_side`, `grass_bottom`) y tiene pruebas de capas.
- El viewmodel de primera persona recibe un pequeño desplazamiento espejado para zurdos y balanceo suave al caminar/reposo.
- Pendiente: validar en CI el SHA exacto, confirmar el smoke de pausa/reanudación, medir FPS antes/después en el mismo dispositivo y completar los puntos restantes de fases 1–5. No se declara Release ni APK estable todavía.
