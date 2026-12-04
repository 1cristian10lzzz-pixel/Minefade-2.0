# Minefade 1.0.1 — reconstrucción controlada sobre baseline 1.0.0

- Se conserva como baseline el commit 782 (1.0.0, versionCode 38).
- Se crea la rama de continuidad minefade-1.0.0-next sin reescribir la versión original.
- Se incorpora el registro maestro de errores, con MF-001 (arranque de CI no confirmado) abierto y su diagnóstico conservado.
- Se reorganiza README para reflejar el estado real de la línea 1.x.
- Se amplía el smoke test: espera de arranque de hasta 60 s, ventana de estabilidad, PID y diagnósticos de actividad/memoria/logcat.
- Android versionCode 39 / versionName 1.0.1. Esta revisión de infraestructura no declara resuelto el fallo de arranque; requiere CI y validación física.
- Se elimina la numeración 1–9 de la barra rápida; las casillas muestran iconos y cantidades.
- Se conserva el contador FPS y el minimapa existentes; ambos se han verificado en el HUD.
- El inventario adopta paneles de bordes pixelados y se elimina el acceso a fabricación desde el inventario.
- La fabricación se abre al tocar la mesa de trabajo y al cerrarla vuelve al mundo.
- El ataque ya no usa un botón dedicado: un toque corto sobre una entidad apuntada intenta golpearla.
- La barra de vida vuelve al rojo del corazón.
- Guardar y salir vuelve a la pantalla inicial dentro de la aplicación; antes finalizaba la Activity.
- Se documentan 100 mejoras técnicas y jugables en tres fases en `docs/PLAN_100_MEJORAS_MINEFADE_1_X.md`.
- Pendiente en esta misma línea: ingredientes visuales y estado fabricable de cada receta, buscador integrado, ampliación vertical del mundo, nuevas funciones de generación, transporte de animales, animaciones, audio y renovación del render/agua/iluminación.

## Minefade 2.4.6 — LOD configurable y geometría voxel
- Se recupera el LOD como opción gráfica activable/desactivable desde Ajustes → Vídeo.
- LOD 0 mantiene detalle completo; LOD 1 reduce solo plantas cruzadas en chunks intermedios; LOD 2 reduce además detalles delgados en chunks lejanos.
- El terreno sólido, capas subterráneas, cuevas, estructuras, agua y lava conservan geometría voxel real en todos los niveles; no se usa un heightfield que borre volúmenes.
- El ajuste se guarda en preferencias Android y llega al motor nativo por JNI; al desactivarlo todos los chunks vuelven a LOD 0.
- Se añaden pruebas nativas para comprobar los tres anillos, conservar dos capas separadas y mantener superficies de agua en LOD lejano.
- Android versionCode 37 / versionName 2.4.6. Requiere CI y validación física antes de declarar estable.

## Preparación de la primera gran release 1.9 — auditoría y Fase 1
- Se limita la ordenación temporal de transparencia a 24.000 triángulos para reducir picos de memoria en móviles.
- Si se excede el límite, se evita dibujar un prefijo incompleto y se usa el fallback completo de mallas transparentes por chunk.
- Se añade una regresión automatizada para el límite y el fallback.
- Se incorpora auditoría integral del estado actual y hoja de ruta dividida en tres fases: estabilidad, jugabilidad y expansión de mods/LAN.
- Esta revisión no cambia el versionCode ni versionName actuales; el plan 1.9 es el objetivo de producto, no una reducción de versión Android.
- La aceptación física en Android sigue pendiente y no se declara funcionamiento universal al 100 %.

# Registro de cambios — Minefade 2.0

## Minefade 2.4.3 — Interfaces, mapa y sistema de mods
- Se sustituyen paneles de juego oscuros por superficies cálidas de piedra y pergamino, con contraste ámbar.
- Se añade un mapa ampliado que reutiliza los datos vivos del minimapa y puede abrirse/cerrarse desde el HUD.
- Se separa el render de entidades de mods en un pase atlas propio y se registran sus texturas RGBA en el atlas de GPU.
- Los modelos MFModel conservan sus clips, pistas, huesos y estados de animación embebidos y se renderizan con el controlador articulado.
- Se añade resolución de dependencias y versiones antes del registro nativo de paquetes MFMod v3.
- Se incorpora diagnóstico de dependencias, editor seguro de parámetros, bloqueo de eliminaciones dependientes y registro de incidencias.
- Los sonidos personalizados se recargan al iniciar cada mundo para reflejar los mods activados/desactivados.


## Minefade 2.4.2 — HUD ámbar y rediseño de interfaz
- Se cambia la paleta azul saturada por tonos pizarra cálidos, carbón y ámbar en menús y HUD.
- Vida, hambre, armadura y experiencia se agrupan en una columna compacta a la izquierda de la barra rápida.
- Se eliminan las placas de fondo de la barra rápida y de las estadísticas.
- Se reserva espacio para la columna de estado y se adapta el tamaño de las nueve casillas a pantallas estrechas.
- Se conserva la identidad de los controles, las acciones JNI, las recetas y los datos de mundo.


## Minefade 2.4.1 — ampliación de jugabilidad y herramientas

- Interacción con mesas de fabricación; carrera mediante doble toque hacia delante y mantener pulsado para comer.
- Animaciones de acción en tercera persona, pose de muerte y partículas de impacto.
- Pérdida de experiencia al morir, caída de un objeto seleccionado y punto de reaparición configurable con `/setspawn`.
- Búsqueda de recetas mediante `/buscarreceta`, filtros por categoría y ajustes rápidos en pausa.
- Exportación de mundos completos a ZIP desde el selector de documentos Android, incluidos sus sidecars.
- Controles de ondas de agua, sombras de contacto, animaciones y lluvia visual de bajo coste; se conserva la arquitectura MFMod v3 de modelos y texturas.
- Validación automatizada: Python, Rust y C++; requiere además compilar APK ARM64/ARMv7 y probar tacto, renderizado, guardado y exportación en teléfonos Android.
- Firma de distribución persistente no configurada: el APK CI es debug y no garantiza actualización in-place con otra clave.

## Mantenimiento MFMod para Minefade 2.4.0
- El generador y validador MFMod v3 usan 2.4.0 como versión actual del motor; los paquetes de prueba declaran compatibilidad 2.4.x.
- El runtime nativo permite omitir módulos de contenido opcionales, pero rechaza módulos JSON presentes que estén vacíos, dañados, sean enlaces simbólicos o no sean archivos regulares.
- Se añaden pruebas Python para el rango de compatibilidad 2.4.0 y una prueba nativa para la carga de paquetes con secciones ausentes/JSON corrupto.
- Esta corrección no cambia el versionCode ni versionName del APK 2.4.0; prepara el sistema MFMod para esa versión.

## Actualización 2.4.0 — inventario jugable
- Los 36 espacios del inventario pueden seleccionarse y transferirse entre sí; el movimiento no queda limitado a intercambiar con la casilla activa.
- Las pilas del mismo objeto se combinan hasta el límite definido en el registro de bloques.
- Se pueden dividir pilas en un espacio vacío y soltar unidades al mundo.
- La durabilidad de las herramientas acompaña al objeto al intercambiar espacios; las herramientas dañadas no se pueden dividir ni soltar todavía, para evitar perder el desgaste.
- El espacio seleccionado queda resaltado y el panel incorpora acciones directas para dividir y soltar.
- Se añaden pruebas nativas para fusión, división, extracción, límites y conservación de durabilidad, además de una prueba de integración de interfaz.
- Android versionCode 31 / versionName 2.4.0. Esta entrega requiere CI y validación táctil en Android físico.


## Candidata 2.3.1 — recuperación gráfica y rediseño de interfaz
- El chunk inicial se malla sincrónicamente antes de mostrar el mundo para evitar el primer fotograma vacío mientras arranca el trabajador de mallas.
- Se separa la restauración de OpenGL de la carga del mundo: al recrearse EGL se reconstruyen shaders, atlas, buffers, renderer de chunks, entidades y HUD sin reiniciar la sesión en memoria.
- Si la restauración gráfica falla, Android vuelve a abrir la última partida guardada como recuperación.
- La barra rápida usa nueve casillas centradas, mayor tamaño de iconos, selección destacada y contadores legibles.
- El HUD separa armadura, vida, hambre, nivel y barra de experiencia.
- Inventario y fabricación adoptan paneles azul pizarra, espacios más amplios, distribución adaptativa y mesa visual 2×2; las recetas existentes mantienen sus acciones reales.
- Se unifica el acabado de botones, navegación y tarjetas del menú principal, mundos y secciones.
- Se añaden pruebas de regresión para el chunk inicial, la recuperación EGL, el HUD y los accesos de interfaz.
- Android versionCode 30 / versionName 2.3.1. La compilación CI no sustituye la validación visual y táctil en Android físico.

## Candidata 2.3.0 — barra rápida y mano en primera persona

## Candidata 2.3.0 — barra rápida y mano en primera persona
- La barra conserva sus nueve IDs y el estado real de inventario; ancho, slots, iconos y márgenes se recalculan desde el ancho actual de Surface.
- La selección usa una placa clara de alto contraste y el nombre del objeto desaparece tras 1,25 segundos.
- Se añade un renderer independiente para manga, antebrazo, muñeca, palma, pulgar y dedos; reutiliza las paletas del avatar.
- Bloques usan atlas; palo, pico, hacha, pala, espada, azada y armadura tienen siluetas específicas.
- El viewmodel se dibuja en coordenadas de cámara después del transparente y antes del HUD, y se desactiva en tercera persona.
- Se añade balanceo de reposo/caminar, transición de cambio de item y gestos breves ligados a minado, colocación, ataque confirmado y comida consumida.
- Las subidas de sus tres capas son transaccionales y conservan el viewmodel anterior si alguna falla.
- La matriz visual final requiere capturas y pruebas en Android físico; el build/CI no sustituye esa validación.

## Candidata 2.3.0 — controles, renderer y progresión
- La quickbar se ajusta al ancho/densidad de pantalla; se reducen fondos y bordes para evitar tapar el mundo.
- El D-pad responde únicamente dentro de las cuatro direcciones visibles; el centro queda para agacharse y los huecos dejan de secuestrar gestos de cámara.
- Se corrige la propiedad de punteros en el HUD Android fallback, la actualización en vivo del diseño zurdo y el botón de chat superpuesto.
- El pase de transparencia ordena triángulos por distancia y conserva un fallback acotado para GPU/memoria móvil.
- Se añade XP/niveles y contadores de logros conectados a eventos de juego, guardados en un sidecar versionado por mundo.
- La pantalla de logros añade progreso de nivel y tarjetas de dos columnas.
- Android versionCode 29 / versionName 2.3.0. Requiere pruebas CI y validación en dispositivos físicos antes de declararse estable.
- Alcance, limitaciones y criterios de aceptación: docs/MINEFADE_2_3_0_FULL_AUDIT.md.

## Actualización 2.2.4 — creación, LAN y personalización
- La creación de mundo se organiza en General, Avanzado y Trucos, usando los campos reales que persiste WorldManager.
- El multijugador coloca Crear y Unirse junto a la salida y filtra las partidas LAN descubiertas por nombre o anfitrión.
- El avatar añade Aleatorio y Restablecer, miniaturas más grandes y un visor 3D compartido por las seis categorías.
## Actualización 2.2.4 — recuperación de agua y lava lejana
- El LOD2 conserva alturas independientes para terreno y fluidos; agua y lava vuelven a dibujarse en la capa transparente.
- Se incorpora una regresión nativa que verifica que un bloque de agua mantiene su superficie en un chunk distante.
- Android versionCode 28 / versionName 2.2.4. La firma persistente y las pruebas físicas siguen pendientes.

## Actualización 2.2.3 — renderizado voxel y fluidez de chunks
- Se corrige la oclusión de caras: solo un cubo opaco completo puede ocultar una cara entera; losas, escaleras, vallas y otras formas parciales dejan visibles las partes no cubiertas.
- La construcción de la malla de un chunk se traslada a una tarea de fondo con snapshots de solo lectura; el resultado se publica únicamente si la revisión del chunk sigue vigente.
- La generación de terreno usa un trabajador concurrente para reducir la competencia por CPU con la malla en móviles.
- Las plantas pequeñas se conservan en el anillo LOD cercano.
- La subida GPU usa buffers de staging y reemplaza juntas las capas opaca/transparente solo cuando ambas subidas se completan; si falla, se mantiene el chunk visible anterior.
- Se dibuja también el mundo cuando el único contenido cargado es transparente.
- Se añaden pruebas nativas para losas junto a cubos y para la ruta asíncrona de meshing.
- Android versionCode 27 / versionName 2.2.3. Sigue pendiente probar el APK en dispositivos físicos y medir FPS/jank reales.

## Actualización 2.2.2 — interfaz, controles, fabricación y LAN
- Se corrige la compilación Android del descubrimiento NSD: Android entrega atributos del servicio como `byte[]`; Minefade los decodifica como UTF-8 con límite de tamaño y validación.
- La fabricación se ejecuta sobre una copia temporal del inventario. Ingredientes y resultado se confirman juntos; si algo falla, el inventario original no cambia.
- Se aprovecha el espacio liberado al consumir ingredientes para guardar el objeto producido.
- Se amplía el recetario con antorchas, cofres, hornos, puertas, escaleras, vallas, losas, trampillas, señales, raíles, placas, botones y palancas.
- Se compacta la barra rápida, mejora el contraste del HUD y crece el área útil de inventario/fabricación.
- Se corrige el texto del inventario para indicar sus 36 espacios reales y se refleja el botón de ataque en el modo zurdo.
- Android versionCode 26 / versionName 2.2.2. La estabilidad aún requiere CI y pruebas físicas.

## Actualización 2.2 — sistema de mods de datos ampliado
- Se incorporan propiedades compatibles para velocidad agachada, velocidad pasiva/hostil, radios de huida y alerta, radio de aparición y límite de entidades.
- Se añade aparición periódica y limitada de fauna pasiva a una distancia configurable del jugador; permanece desactivada en mods antiguos que no indiquen intervalo.
- Se ajustan radio/vida de objetos soltados, cantidad de drops y velocidad de minería en supervivencia.
- Se sincronizan las validaciones Java, C++ y Python y se prueban rangos y valores inválidos.
- Se añade el mod de ejemplo Minefade Aventura Plus en examples/; empieza desactivado y no se instala desde assets.
- Se conserva la compatibilidad de mods de datos antiguos. Estas opciones requieren actualizar el APK a 2.2.0.
- Android versionCode 25 / versionName 2.2.0; la compilación sigue pendiente de CI y pruebas físicas.

## Actualización 2.1 — estabilidad del renderer y del repositorio
- Se limita la cantidad de chunks cuyo mesh se transfiere a GPU por pasada (1/2/3 según calidad), priorizando los más cercanos.
- Se conserva el trabajo de upload pendiente entre frames aunque no haya nuevos meshes CPU que reconstruir.
- Se valida el tamaño de los buffers antes de convertirlo a GLsizeiptr en Android de 32 bits.
- Se restaura viewport, scissor y máscaras de color/profundidad antes de limpiar el frame.
- El HUD de diagnóstico informa chunks pendientes, chunks GPU residentes y subidas de malla pendientes.
- CI valida pull requests, verifica los recursos generados sin commits automáticos y limita el permiso de escritura al borrador de prerelease.
- Android versionCode 24 / versionName 2.1.0; la estabilidad final sigue pendiente de pruebas físicas.

## Base inicial e importación
- Se importó la base de código nativa más completa, con app Android, C++20, Rust, OpenGL ES, RmlUi, catálogo, atlas, sonidos, pruebas y herramientas.
- Se restauró el atlas RGBA original (576×486; SHA de Git coincidente con el archivo fuente).
- Se añadieron documentos de arquitectura, compatibilidad de guardados y renovación del renderer.

## Compilación Android remota
- Se añadió GitHub Actions para probar y compilar APK debug con arm64-v8a y armeabi-v7a en cada actualización de `main`.
- Cada compilación correcta publica un artefacto de 90 días con suma SHA-256.
- Los tags `v*` preparan borradores de prerelease con APK adjunto.
- No se declara una Release estable sin pruebas Android físicas y firma persistente.

## Validación pendiente
- Primera ejecución correcta del pipeline Android.
- Instalación y prueba de mundos en Android.
- Firma de distribución persistente para actualizaciones in-place.
- Renovación del pipeline de meshing/LOD y medición real en dispositivos.
