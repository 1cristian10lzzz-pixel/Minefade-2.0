# Auditoría técnica de Minefade 2.4.5 — renderizador voxel y estabilidad

Fecha: 30-11-2026  
Rama: `main`  
Versión base auditada: 2.4.5 · versionCode 36

La mejora posterior del LOD configurable se registra en el changelog de 2.4.6.

## Alcance y límites de la revisión

Se revisaron las rutas nativas de generación de chunks, construcción de mallas, caché de geometría, subida de buffers GLES, dibujo opaco/transparente, culling, shaders, entidades, carga/guardado del mundo y las pruebas de regresión asociadas. También se revisaron las rutas principales Android, RmlUi, mods y multijugador local.

La revisión del código no equivale a una prueba visual en un teléfono. Los fallos que dependen de GPU, controlador GLES, resolución o interacción real deben confirmarse en dispositivos físicos.

## Cambios aplicados en 2.4.5

### 1. Eliminación del LOD regional que descartaba geometría

Antes, los chunks a partir de cierta distancia se sustituían por una representación de alturas de superficie. Ese algoritmo no podía representar de forma fiel cuevas, túneles, puentes, voladizos, bloques suspendidos, capas inferiores ni estructuras con varios niveles. También trataba los fluidos mediante una segunda altura simplificada.

Se eliminó esa ruta de altura y ahora todos los chunks visibles generan la geometría voxel completa. Se conserva el greedy meshing para unir caras opacas coplanares y reducir vértices.

**Importante:** se mantienen los chunks como unidades de almacenamiento, actualización incremental, culling por frustum y lotes de buffers GPU. Quitar toda división en chunks obligaría a reconstruir/subir una única malla enorme cada vez que cambia un bloque y perjudicaría el rendimiento móvil. Lo que se eliminó es la simplificación visual regional que perdía bloques, no el batching interno.

### 2. Caras de formas especiales

La ruta anterior de formas no cúbicas enviaba cajas con las seis caras siempre activas. Eso podía dibujar caras internas, caras compartidas entre fluidos y superficies superpuestas.

La nueva ruta calcula una máscara de caras para cada caja y consulta el bloque vecino cuando la cara está exactamente en el límite de la celda. Se aplica a losas, escaleras, paneles, vallas, bloques delgados, trampillas, puertas, andamios y fluidos.

- Escaleras: se suprimen la tapa interna de la caja inferior y la base interna de la superior; se crea por separado la huella expuesta.
- Paneles: se eliminan las caras internas de las dos barras que se cruzan.
- Fluidos: ocupan la celda completa y los bloques transparentes idénticos ocultan su cara compartida, evitando dibujar superficies transparentes dentro de la misma masa de agua/lava.
- Plantas cruzadas conservan sus dos caras para ser visibles desde ambos lados.

### 3. Pruebas de regresión añadidas

- Chunks lejanos conservan dos capas sólidas separadas; no se pierde la capa inferior.
- Agua distante sigue teniendo superficie.
- Dos bloques de agua contiguos no dibujan la cara transparente interna.
- Dos cubos contiguos en lados opuestos de un límite de chunk no dibujan la cara compartida; al retirar uno, la cara del vecino vuelve a aparecer.
- Todos los rangos visibles usan geometría de detalle completo.
- Se mantienen las comprobaciones de normales, winding, área de triángulo y referencias del atlas.

## Hallazgos del renderizador que siguen pendientes

### P0 — cobertura parcial entre formas distintas

La oclusión actual reconoce el cubo opaco completo y bloques transparentes idénticos. No existe todavía una máscara de cobertura por subcaras para cada forma parcial. Por ejemplo, una losa puede tapar solo la mitad de la cara de un cubo vecino; para que la textura de la cara restante sea exacta, el mesher debe dividir esa cara en subcuadrantes y emitir solo las partes expuestas. Las escaleras, vallas y paneles necesitan máscaras equivalentes.

Esta es la siguiente corrección geométrica importante. La revisión 2.4.5 elimina caras internas de las formas compuestas y cierra caras compartidas de fluidos, pero no declara resuelta toda la oclusión parcial entre formas distintas.

### P0 — scheduler de mallas

El camino móvil de baja calidad inicia un chunk asíncrono por tick de 1/30 s. Los perfiles equilibrado y alto programan 2 y 3 chunks por tick, respectivamente, y usan el pool acotado de dos workers del mesher. Esto mejora el ritmo de compilación sin trasladar operaciones OpenGL fuera del hilo EGL. El máximo de distancia de visión expuesto por el menú es 3 chunks por lado (49 posiciones visibles), no 8 chunks.

Sigue pendiente una cola persistente de trabajos deduplicada por coordenada/revisión, con prioridad por distancia y dirección de movimiento y cancelación de resultados obsoletos. Los workers deben trabajar únicamente con snapshots inmutables; OpenGL debe seguir ejecutándose en el hilo que posee el contexto EGL.

### P1 — presupuesto de subida GPU

La sincronización actual limita subidas por número de chunks, bytes y tiempo, y conserva la malla anterior si falla una de las dos capas. Es una buena protección contra bloqueos, pero el presupuesto bajo puede retrasar la aparición de chunks después de una carga o edición grande.

Siguiente mejora: medir bytes reales por chunk, registrar fallos por capa, priorizar chunks visibles próximos y evitar que un chunk enorme bloquee indefinidamente a los pequeños. No se debe publicar una capa opaca nueva con una capa transparente antigua.

### P1 — transparencia

La ruta principal ordena triángulos transparentes por distancia hasta un límite de 24.000 triángulos. Si supera ese límite, usa ordenación por chunk, que es más barata pero puede producir errores visuales con vidrio, agua y superficies transparentes que se cruzan.

Siguiente mejora: escenas de prueba repetibles y medición por GPU. OIT puede evaluarse como opción experimental por calidad gráfica, con fallback GLES para teléfonos modestos; no debe activarse sin medir coste y compatibilidad.

### P1 — memoria y streaming del mundo

Los chunks generados se conservan en el mapa del mundo. La caché de mallas fuera del radio se poda, pero la memoria de bloques de esos chunks no se expulsa. Además, el guardado actual rechaza mundos que superan el máximo de 4.096 chunks.

No es seguro borrar chunks solo por alejarse: antes debe existir almacenamiento persistente por región/chunk, escritura atómica, índice de chunks y recarga al volver. Sin eso, una expulsión podría perder construcciones o impedir guardar una partida grande.

### P1 — geometría y conexión de bloques especiales

Varias formas se siguen aproximando con cajas estáticas. Puertas, trampillas, vallas, escaleras y andamios necesitan orientación, conexiones, estados de apertura y perfiles geométricos propios. El renderizado no puede inventar esos estados: primero deben existir en el registro del bloque y guardarse/sincronizarse.

### P2 — entidades e ítems

El motor reconstruye la malla de entidades con frecuencia fija y sube buffers separados. En escenas con muchos mobs, animales y objetos en el suelo, la reconstrucción completa puede consumir CPU y ancho de banda. La mejora recomendada es mantener mallas por entidad o por tipo, marcar solo las transformaciones/materiales modificados e introducir instancing donde los modelos sean compatibles.

### P2 — iluminación, agua y efectos

Las sombras de contacto no equivalen a shadow maps. El agua actual tiene representación y animación visual, pero no un simulador completo de niveles, caudal, dirección, cascadas y propagación. La prioridad es corregir primero geometría, normales, profundidad y transparencia; después añadir efectos escalables por calidad.

## Revisión general del resto del juego

| Área | Estado observado en el código | Siguiente trabajo |
|---|---|---|
| Mundo y terreno | Generación determinista por chunks y generación asíncrona | Cola persistente, guardado por regiones y pruebas de bordes |
| Renderizador voxel | Greedy meshing, caché por revisión, buffers GPU incrementales y culling | Máscaras de oclusión parcial, scheduler multiworker y pruebas de escenas |
| GLES / superficie | Backend GLES3, framebuffer de ventana restaurado en render y recuperación de contexto | Matriz de GPU/controladores y prueba física de pérdida/restauración EGL |
| Transparencias | Ordenación por triángulo con fallback por chunk | Casos de agua/vidrio intersectados y medición de OIT experimental |
| Entidades | Validación de modelos, animación y mallas separadas | Actualización incremental e instancing |
| Inventario y fabricación | Operaciones transaccionales y pruebas de stacks | Pruebas visuales y táctiles de inventario lleno, durabilidad y guardado |
| Mods | Registro de contenido y validación de paquetes; UI RML/RCSS | Pruebas de carga/descarga repetida, dependencias y recursos inválidos |
| UI / HUD | RmlUi y controles Android de respaldo | Matriz física de tamaños, insets, multitáctil y accesibilidad |
| Guardado | Formatos MFVOX antiguos y actuales, migración y escritura temporal | Guardado por regiones antes de expulsar chunks |
| Multijugador local | Descubrimiento LAN y conexión local | Pruebas con dos dispositivos, versiones y contenido de mods diferentes |

## Plan recomendado de trabajo

1. **Fase 1 — exactitud geométrica:** máscaras 2×2/4×4 para oclusión parcial, formas orientables, pruebas de límites X/Z/Y y escenas automatizadas de bloques.
2. **Fase 2 — rendimiento:** scheduler persistente multiworker, cola de subidas, telemetría de tiempos/bytes por chunk, culling de objetos y actualización incremental de entidades.
3. **Fase 3 — mundo grande y calidad:** guardado por regiones, expulsión segura, transparencia mejorada, iluminación y agua con perfiles por GPU.

## Criterios para declarar el renderizador estable

- Cero caras internas entre bloques completos contiguos.
- Ningún bloque/cara se pierde al cruzar un límite de chunk o al modificar un vecino.
- Las caras parcialmente cubiertas se recortan por subcuadrantes, no ocultando una cara completa.
- Cuevas, túneles, voladizos, puentes y capas múltiples conservan su geometría en todo el radio.
- Ningún resultado asíncrono antiguo reemplaza una malla más nueva.
- Opacos y transparentes se publican como una misma revisión.
- Sin errores GLES reproducibles ni pérdida de recursos tras pausar/reanudar.
- Pruebas Python, Rust, C++ y APK ARM64/ARMv7 verdes para el mismo commit.
- Pruebas visuales en teléfonos reales de gama baja, media y alta.

La CI es necesaria, pero no sustituye la comprobación del renderizado en un teléfono físico.


## Minefade 2.4.6 — LOD opcional y rendimiento de chunks

- Ajustes → Vídeo incorpora el interruptor **LOD (nivel de detalle)**, activado por defecto y persistido en preferencias Android.
- LOD 0 mantiene todas las formas; LOD 1 omite únicamente plantas cruzadas en el anillo medio; LOD 2 omite además formas delgadas decorativas en el anillo lejano.
- Los bloques cúbicos sólidos, estructuras, capas subterráneas, cuevas, agua y lava siguen usando geometría voxel exacta en todos los niveles. No se usa heightfield ni reducción de columnas.
- Desactivar LOD fuerza LOD 0 en todos los chunks visibles. La caché detecta el cambio de nivel y reconstruye las mallas que ya no coinciden.
- La compilación de chunks usa 1 trabajo asíncrono por tick en calidad Ahorro y lotes de 2/3 chunks en Equilibrado/Alta, procesados por un máximo de dos workers. La subida GLES sigue en el hilo del contexto.
- Pruebas nativas verifican los tres niveles, las capas de terreno lejanas y la superficie de agua con LOD activo, además del retorno a LOD 0 al apagarlo.
- Pendiente: scheduler persistente con deduplicación/cancelación y cobertura parcial de caras entre formas distintas; esta versión no declara resueltas esas dos áreas.
