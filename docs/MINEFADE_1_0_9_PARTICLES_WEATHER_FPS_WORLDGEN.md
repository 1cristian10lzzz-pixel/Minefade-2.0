# Minefade 1.0.9 — partículas, clima, iconos, FPS y generación v4

## Alcance de esta actualización

Esta actualización extiende el motor y la generación de Minefade 1.x sobre el mismo repositorio principal. No introduce otro sistema de mundos ni un segundo cargador de mods.

### Cambios conectados al código

- Límite de FPS seleccionable en los ajustes de vídeo: 30, 60, 120 o ilimitado. El límite es un máximo, no una garantía: el dispositivo y la pantalla pueden ofrecer una frecuencia real menor.
- Partículas de pasos por familia de material: arena/grava; tierra/hierba/barro/arcilla; piedra/grava/piedras ígneas; pizarra profunda/basalto/piedra negra; nieve/hielo; madera.
- Más partículas al correr que al caminar. La calidad de partículas es configurable y el pool tiene un límite duro de 192 elementos.
- Salpicadura azul al entrar en agua con velocidad de caída y partículas cálidas separadas al entrar en lava.
- Las partículas se añaden al pase de entidades existente, sin crear un nuevo pase de dibujo ni una textura adicional.
- Sol con varios discos de halo, transición cálida de horizonte y respuesta a cobertura nubosa; nubes con capas y sombreado; lluvia oblicua afectada por viento y con intensidad de tormenta.
- Versión 4 del generador de terreno y cuevas en Rust. Los generadores 1, 2 y 3 se conservan para que los chunks pendientes de mundos antiguos sigan usando las reglas que les corresponden. El contenedor de mundo permanece MFVOX004.
- Sprites del ZIP del usuario incorporados a 53 IDs de herramientas y piezas de armadura que ya existían. El generador del atlas valida checksum, transparencia y dimensiones; no se agregan nuevos IDs, materiales, recetas, estadísticas o equipos.

### Estado de integración de las imágenes

- **Integrado en el atlas fuente:** sprites de pico, hacha, pala, espada, azada y piezas de armadura para los materiales que tienen una definición existente correspondiente.
- **No se asignaron automáticamente las celdas de minerales sin etiquetas legibles.** La cuadrícula de minerales no contiene nombres de archivo ni una relación fiable celda→material; asignarlas por posición podría poner, por ejemplo, un icono de oro en el hierro. Los minerales existentes conservan su sprite actual hasta mapear cada celda con certeza.
- Las capturas de inventario/crafting, minimapa, muerte, chat y catálogo de mods quedan como referencias de diseño para el siguiente trabajo de interfaz. No se declara que sus pantallas hayan sido sustituidas en esta actualización.
- La generación de los PNG/RGBA/registro del atlas se realiza en CI desde los archivos fuente comprometidos y se comprueba comparando los hashes de dos ejecuciones consecutivas. Para una compilación manual hay que ejecutar `python3 tools/generate_block_catalog.py` antes de Gradle.

## Compatibilidad de mundos

La versión de generación se separa del formato de guardado:

- MFVOX001–004 siguen siendo formatos de mundo legibles por las rutas de compatibilidad existentes.
- MFVOX004 sigue siendo el formato de escritura de esta rama.
- Al cargar un mundo, los bloques de chunks ya guardados no se vuelven a generar. La versión del generador se usa solamente para terreno que aún no exista.
- El generador v4 cambia muestras de altura/relieve y umbrales de carvers/cuevas, mientras mantiene v1–v3 disponibles.
- No se debe convertir un mundo existente por regeneración completa. Una actualización nunca debe sustituir bloques, inventarios, construcciones o chunks ya persistidos.

La compatibilidad necesita aún superar pruebas C++/Rust y una reentrada de mundo en Android con el APK final.

## Plan restante en tres fases

### Fase 1 — estabilidad, guardado y recuperación

1. Cerrar el problema de cierre al crear, entrar y reabrir mundos con pruebas de Android reales.
2. Añadir detección de cierre anterior por ApplicationExitInfo y diagnóstico de crash nativo/ANR/OOM.
3. Verificar la entrada con ajustes mínimos y con el modo seguro.
4. Probar guardado atómico, backup, checksum y recuperación de temporales.
5. Cubrir MFVOX001–004, sidecars, inventario, posición, spawn y mods.
6. Ejecutar ciclos repetidos de crear→jugar→guardar→salir→reabrir.
7. Conservar el árbol anterior sin archivos retirados no justificados.

### Fase 2 — renderer, worldgen y experiencia visual

1. Comparar la malla greedy con un oráculo de caras visibles en las seis direcciones.
2. Añadir pruebas para slabs, escaleras, paneles, vallas, cristales, agua y límites de sección.
3. Dividir chunks en secciones 16×16×16 con halo versionado.
4. Descartar resultados de meshing obsoletos mediante epoch/revision.
5. Acotar la generación, snapshots, mallas y cola CPU→GPU.
6. Persistir regiones antes de expulsar chunks de RAM.
7. Comparar el generador v4 con golden seeds, coordenadas negativas y bordes entre chunks.
8. Completar ríos, costas y transiciones de bioma solo con determinismo y propiedad de estructura entre chunks.
9. Terminar el clima con acumulación de gotas, salpicaduras de impacto, niebla/visibilidad de tormenta y presupuestos por calidad.
10. Ajustar partículas, FPS y distancia para Mali/Adreno; medir p50/p95/p99, memoria y temperatura.
11. Usar las capturas de inventario, crafting, minimapa, muerte y chat para mejorar las interfaces existentes sin rehacerlas de forma aislada.

### Fase 3 — sistema de mods y contenido extensible

El siguiente bloque conserva el alcance de la guía adjunta *Guía de mejora del sistema de mods de Minefade 1.0*:

**Base y seguridad**
- Mantener un único runtime canónico MFMod v1 y los formatos históricos como import-only.
- Mantener el validador Rust como autoridad para rutas, hashes, tamaños, esquema, dependencias y compatibilidad.
- Separar IDs y registries de bloques, ítems, entidades, biomas, estructuras y recursos.
- Añadir dependencias transitivas, `recommends`/`suggests`, `provides` y conflictos suaves/duros.
- Mejorar instalación transaccional, cuarentena, rollback y perfil/lockfile de mods por mundo.
- Aislar fallos de runtime de un mod para no cerrar todo el juego.
- No ejecutar JAR/DEX/APK/SO arbitrarios de paquetes descargados.

**API de contenido**
- Eventos tipados y validación por esquema.
- Tags, mapas de propiedades y blockstates.
- Componentes de ítems, recetas y tablas de loot.
- APIs de entidades, biomas, estructuras, sonidos, UI declarativa y partículas personalizadas.
- Presupuestos de recursos y límites de lectura/escritura por chunk para worldgen de mods.
- Planificación determinista de estructuras mediante bounding boxes y fragmentos por chunk.

**Multijugador y herramientas**
- Sincronización de huella de mods, versión y perfil del mundo en LAN.
- Diagnóstico de dependencias incompatibles antes de unirse.
- Importación/exportación de modpacks con lockfile reproducible.
- Herramientas de creador, validación y profiling.

La guía recomienda explícitamente este orden por fases; las funciones enumeradas arriba que todavía no estén conectadas al motor son trabajo pendiente, no capacidades ya disponibles.

## Puertas de calidad antes de publicar el APK

1. Generación de assets repetible y verificada.
2. Todas las pruebas Python, Rust y C++ en verde.
3. Compilación Release ARM64 y ARMv7.
4. Verificación con apksigner de la clave persistente, applicationId, versionCode 47 y versionName 1.0.9.
5. Instalar, crear mundo, entrar, guardar, salir y reabrir en emulador Android.
6. Probar al menos un dispositivo ARM real antes de declarar resuelto el cierre reportado.
7. Comparar archivos de la rama con la base y confirmar que no se retiró contenido anterior.
8. Entregar el ZIP real del artefacto GitHub Actions con APK, informe de firma y SHA-256.

Una compilación correcta sin prueba de entrada al mundo no cierra la incidencia de cierre al crear/abrir mundos.
