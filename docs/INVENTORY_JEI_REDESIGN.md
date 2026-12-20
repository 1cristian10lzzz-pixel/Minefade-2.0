# Rediseño de inventario, catálogo y fabricación — Minefade 1.x

## Diagnóstico del inventario actual

La implementación heredada no es un inventario terminado: sus estilos CSS están duplicados y sobrescritos varias veces; hay reglas de anchura incompatibles (48 dp, 36 dp y porcentajes) y paneles con dos columnas que reducen el área de la cuadrícula. El resultado impide una cuadrícula predecible de nueve columnas, obliga a leer texto minúsculo dentro de cada casilla y mezcla inventario, materiales y acciones en una misma pantalla. Cambiar colores o redondear bordes no resuelve estos problemas estructurales.

La fabricación también está incompleta: las tarjetas muestran principalmente nombre y salida, no un desglose fiable de ingredientes con icono y cantidad; el botón «Buscar» delega en el chat en vez de ofrecer una búsqueda directa; los filtros son botones rígidos y no hay un estado visual de receta fabricable/no fabricable consistente.

## Referencia funcional: JEI

Se adopta como referencia de comportamiento, no como código ni como arte:
- Índice automático de objetos y recetas registrados por el juego y por los mods.
- Navegación bidireccional: recetas que producen un objeto y recetas que lo consumen.
- Catálogo junto al inventario, con búsqueda rápida y filtros por categoría/mod/tag.
- Búsqueda compuesta, exclusiones, términos exactos y búsqueda por identificador o descripción.
- Favoritos/marcadores para recetas y objetos frecuentes.
- Paginación o desplazamiento estable para catálogos grandes.
- Vista de receta con ingredientes, cantidades, salida y navegación hacia usos.
- Transferencia asistida de ingredientes a la cuadrícula de fabricación, limitada por el inventario real y sin crear objetos.
- Ocultar elementos irrelevantes y conservar el historial de búsquedas.

JEI actual documenta las acciones de recetas/usos, overlay de catálogo, búsqueda por prefijos, marcadores, paginación y botón [+] para transferir ingredientes. Minefade implementará equivalentes táctiles propios y no replicará la interfaz de escritorio literalmente.

## Diseño de inventario móvil

### Estructura

1. Cabecera de textura pixel-art con título «INVENTARIO», botón de cerrar y pestañas «Objetos», «Recetas» y «Favoritos».
2. Zona compacta del personaje con avatar 3D, cuatro espacios de armadura y accesos a equipo; no reservar media pantalla para una lista de materiales redundante.
3. Cuadrícula principal de **9 columnas exactas**. En supervivencia: 27 espacios de mochila más 9 de barra rápida, 36 en total, presentados como cuatro filas de nueve. La barra rápida conserva el mismo orden y selección del HUD.
4. Panel de objeto seleccionado con nombre, icono grande, cantidad, durabilidad, descripción y acciones contextuales.
5. Catálogo JEI táctil accesible desde pestaña propia, para no comprimir las 9 columnas del inventario. Muestra objetos en cuadrícula, no una lista de texto minúscula.

### Comportamiento de casillas

- Cada casilla muestra icono pixelado, cantidad en esquina inferior derecha y durabilidad cuando corresponda.
- Estados distintos: normal, vacío, seleccionado, origen de arrastre, destino válido, destino inválido y objeto bloqueado.
- Toque selecciona; segundo toque mueve/combina; arrastrar permite mover pilas; mantener pulsado abre acciones contextuales.
- Reglas de apilamiento y límites del inventario se validan en el motor, nunca solo en la UI.
- La cuadrícula usa tamaño adaptativo por densidad, pero conserva siempre nueve columnas; en pantallas muy estrechas reduce el tamaño de las casillas antes de cambiar el número de columnas.
- Todos los 36 espacios deben estar visibles en una pantalla de teléfono estándar sin scroll vertical del inventario; el área de personaje se compacta para lograrlo.

## Catálogo de objetos y recetas inspirado en JEI

### Catálogo

- Índice desde el registro real de objetos/bloques, entidades y contenido de mods, no desde una lista paralela escrita a mano.
- Filtros de categorías: bloques, materiales, herramientas, armas, armaduras, comida, mecanismos, decoración, objetos de mods.
- Buscar por nombre localizado, alias, identificador, categoría, etiqueta y texto descriptivo.
- Sintaxis inicial: texto normal, `@categoria`, `#etiqueta`, `-excluir`, comillas para frase exacta y `a|b` para alternativas.
- Favoritos persistentes y búsquedas recientes.
- Paginación virtualizada: renderizar solo celdas visibles para no cargar cientos o miles de nodos RML a la vez.

### Vista de recetas

- Entrada desde una mesa de fabricación o desde «Recetas» en el inventario.
- En el inventario se permite consultar recetas/usos; fabricar exige una mesa abierta cuando la receta lo requiera.
- Dos tarjetas por fila en móvil, con icono y nombre de la salida, estado de disponibilidad y resumen de ingredientes.
- Al tocar una receta se abre un detalle con iconos de todos los ingredientes, cantidades exactas, flecha y salida/cantidad producida.
- Tocar un ingrediente abre «Usos de este objeto»; tocar la salida abre «Cómo fabricarlo».
- Receta fabricable: borde y texto verde suave, etiqueta «LISTA» y botón activo.
- Receta no fabricable: borde y texto ámbar/gris, ingredientes faltantes resaltados y botón desactivado. No ocultar la receta.
- «Fabricar» consume exactamente los ingredientes indicados y actualiza inventario y mundo en una única operación atómica.
- El botón «Completar ingredientes» puede mover pilas disponibles a la cuadrícula, pero nunca crea materiales ni consume nada hasta confirmar.
- Búsqueda de recetas en el encabezado, filtros en chips desplazables y «Solo fabricables» junto al botón de cerrar.
- Cerrar la mesa devuelve al mundo; cerrar el inventario devuelve al mundo. No debe haber panel negro intermedio.

## Dirección artística: sin paneles negros

- Sustituir paneles negros/azul-negros por una familia coherente de superficies: madera cálida, piedra clara, metal envejecido y acentos de cobre/verde.
- Texturas pixel-art diseñadas a escala 1x/2x, bordes de 1–2 píxeles, esquinas cuadradas, sombras discretas y paleta limitada.
- Nueve-slice/paneles escalables para que el pixel art no se deforme al cambiar resolución.
- Contraste AA aproximado para textos de interfaz, tipografía legible y nombres completos en panel de selección.
- Evitar fondos translúcidos oscuros que conviertan la pantalla en una mancha negra; usar una placa de fondo opaca con textura de baja frecuencia.
- Mantener iconografía y espaciado coherentes en pausa, ajustes, muerte, cofres, chat, selección de mundo y menú inicial.
- Menú inicial: fondo de escena del mundo con cámara lenta, cielo/iluminación mejorados, paneles de navegación de madera/piedra, jerarquía clara y carga diferida para no penalizar dispositivos modestos.

## Arquitectura necesaria

- Un único modelo de datos para inventario, catálogo y recetas.
- `ItemCatalog`: identificador estable, nombre localizado, icono, categoría, etiquetas y metadatos.
- `RecipeIndex`: receta, estación requerida, ingredientes/cantidades, salida/cantidad, categoría y regla de disponibilidad.
- Consultas de recetas y usos generadas desde el mismo índice.
- Búsqueda y filtrado fuera del hilo de render; RML recibe solo las celdas visibles.
- Eventos UI explícitos: `inventory.open`, `catalog.search`, `recipe.open`, `recipe.show_uses`, `recipe.transfer`, `recipe.craft`, `workbench.close`.
- Estado de UI separado del estado de juego; la interfaz nunca inventa inventario ni determina por sí sola el resultado del crafteo.
- El registro de mods contribuye al índice con validación y límites para evitar recetas inválidas o duplicadas.

## Pruebas de aceptación

1. Verificar visualmente 9 columnas × 4 filas y que los 36 espacios se muestran en Android 12, 320 dp de ancho y orientación horizontal.
2. Abrir inventario, cambiar pestañas, buscar, filtrar, marcar favoritos y cerrar sin pantalla negra.
3. Tocar una receta fabricable y otra no fabricable; comprobar ingredientes, cantidades, estado y salida.
4. Abrir una mesa de trabajo, fabricar, cerrar y volver al mismo mundo sin cerrar la aplicación.
5. Probar recetas añadidas por mods y consultas de usos entre objetos vanilla y de mods.
6. Comprobar que ninguna operación de UI duplica, elimina o crea objetos indebidamente.
7. Medir memoria y tiempo de render con catálogos grandes; virtualizar celdas y no recrear toda la interfaz en cada frame.
8. Capturas de regresión de inventario, fabricación, pausa, cofres, muerte, ajustes y menú inicial.

## Fuentes

- JEI / mezz, controles y funcionamiento: https://www.curseforge.com/minecraft/mc-mods/jei
- JEI, descripción del índice de objetos/recetas y búsqueda: https://jei-mod.com/about/
- JEI, versiones y archivos recientes: https://www.curseforge.com/minecraft/mc-mods/jei/files/all
- EMI/JEI/REI, ejemplo de catálogo no intrusivo y búsqueda bajo demanda: https://www.curseforge.com/minecraft/mc-mods/distraction-free-recipes

Se toman conceptos de interacción y arquitectura; no se copian código, texturas, iconos ni recursos protegidos.


## Implementación añadida en la rama 1.0.4

- El catálogo de recetas también se muestra en el panel de inventario.
- Las recetas tienen marcadores de favorito y un filtro de favoritos.
- Los favoritos se guardan en un sidecar por mundo (`.favorites`) y no modifican el formato MFVOX.
- El botón de transferencia retira ingredientes de la mochila mediante una copia transaccional del inventario y los coloca en nueve casillas reales del taller. La receta solo fabrica si la cuadrícula coincide exactamente con sus ingredientes.
- Los controles de favorito/preparación detienen la propagación del clic para evitar fabricar accidentalmente al pulsarlos.

La validación visual final debe comprobar que el catálogo y las 36 casillas caben correctamente en teléfonos estrechos y que la persistencia de favoritos funciona al reabrir el mundo.
