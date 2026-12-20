# Minefade 1.0.8 — recuperación de mundos y plan técnico de tres fases

## Estado real y diagnóstico

La compilación 1.0.7 pasó las pruebas Python, Rust/C++ y firma del APK. Sin embargo, su prueba Android no llegó a ejecutar la instalación ni la creación del mundo: el emulador tardó aproximadamente 589 segundos en arrancar y ADB terminó con `Broken pipe` / código 224. Por tanto, 1.0.7 no demostró que el cierre al entrar a un mundo estuviera corregido.

El código revisado muestra dos caminos de inicio:

- Mundo nuevo: se crea un directorio con `world.json`; el motor genera el chunk inicial, construye su malla y guarda el primer estado en `world.mfworld`.
- Mundo existente: se lee el contenedor MFVOX, se restauran posición/inventario y sidecars, se resuelve una posición segura y se reconstruye la malla inicial.

La ruta nativa ya captura excepciones C++ normales y `std::bad_alloc`, pero una terminación por señal nativa, OOM del proceso o fallo de driver no puede convertirse en una excepción C++ recuperable. Además, la inicialización no dejaba suficientes marcas de etapa para saber si un fallo ocurre al cargar datos, resolver el spawn, construir la malla o subir buffers.

## Cambios realizados para 1.0.8

1. El inicio multijugador genera sincrónicamente solo el chunk del spawn; el anillo circundante se deja al scheduler asíncrono. Antes se generaban nueve chunks durante la inicialización EGL.
2. Se añadieron registros nativos antes/después de cargar el mundo y al construir/subir la primera malla, con conteo de chunks y memoria de bloques.
3. Se amplió el tiempo de espera de inicialización Android de 18 a 45 segundos para dispositivos lentos.
4. La preparación Java de la superficie ahora captura `OutOfMemoryError` y muestra un diagnóstico en vez de dejar que esa excepción cierre la Activity.
5. La validación del emulador cambia a una imagen x86_64 API 34, GPU software explícita y timeout de arranque ampliado. La prueba debe ejecutar creación, entrada, guardado, regreso al menú y reapertura.
6. Se incrementó el versionado Android a 1.0.8 / versionCode 46. El identificador de aplicación y la clave de firma se mantienen.

Estos cambios son medidas de estabilización y diagnóstico; todavía no prueban el dispositivo físico del usuario. La causa exacta del cierre no se declarará resuelta hasta disponer de una prueba Android que complete la entrada a mundo y de un logcat sin crash/ANR.

---

## Fase 1 — Inicio, mundos y persistencia a prueba de fallos

**Objetivo:** que crear, abrir, guardar, cerrar y reabrir un mundo sea fiable incluso en dispositivos Android con memoria limitada. Esta fase tiene prioridad absoluta: no se añade contenido nuevo que pueda ocultar el fallo base.

### 1.1 Reproducción y diagnóstico del cierre
- Probar instalación limpia, primera ejecución, creación de mundo, entrada y reapertura.
- Repetir con un mundo vacío, mundo con chunks, mundo grande, mundo antiguo y mundo con mods habilitados.
- Capturar logcat desde antes de abrir el mundo; clasificar `FATAL EXCEPTION`, `Fatal signal`, tombstone, LMK/OOM, ANR, EGL y errores JNI.
- Registrar etapa de inicio, ABI, Android, renderer GLES, memoria disponible, tamaño del save y número de chunks.
- Consultar en el siguiente arranque el motivo de salida anterior de Android (`ApplicationExitInfo`) para diferenciar crash nativo, OOM, ANR y cierre normal.

### 1.2 Secuencia de inicio segura
- Separar preparación de recursos, carga del save, generación inicial, spawn, mesh CPU, upload GPU y activación de UI.
- Mantener OpenGL exclusivamente en el hilo EGL.
- No publicar la sesión como lista hasta que exista un chunk inicial visible y el jugador tenga una posición válida.
- Añadir timeout por etapa, cancelación y liberación idempotente de recursos parciales.
- Capturar `bad_alloc`, excepciones C++, errores JNI, `OutOfMemoryError` y errores EGL; para señales nativas, conservar tombstone/logcat y ofrecer recuperación al siguiente arranque.
- Reintentar con configuración gráfica mínima solo cuando el error sea de memoria/buffers, sin cambiar silenciosamente la configuración guardada del usuario.

### 1.3 Guardado sin corrupción ni pérdida
- Mantener MFVOX001–004 legibles y preservar el archivo original durante migraciones.
- Guardar en temporal, flush/fsync, validar tamaño/hash y renombrar atómicamente; conservar backup si el reemplazo falla.
- No borrar ni sobrescribir un mundo ilegible sin crear primero una copia recuperable.
- Validar inventario, posición, sidecars, contenedores, spawn, mods usados y límites antes de aplicar datos.
- Guardar automáticamente al entrar, al pausar, al salir y en checkpoints; no bloquear la salida si el save no se ha confirmado.
- Añadir recuperación de `.tmp`, `.bak` y archivos incompletos tras cierre forzado.
- Probar disco lleno, falta de permisos, archivo truncado, checksum incorrecto y apagado durante el guardado.

### 1.4 Pruebas de aceptación obligatorias
- 20 ciclos seguidos: crear → entrar → jugar → pausar → guardar → volver → reabrir.
- 10 cierres forzados durante distintos puntos de carga/guardado; el mundo debe abrirse o recuperar una copia.
- Mundo antiguo: bloques, inventario, posición y sidecars idénticos tras migrar.
- Mundo nuevo: primer save válido y reentrada idéntica.
- Cero crash nativo, Java fatal o ANR en pruebas de emulador y dispositivo ARM.
- No se entrega APK como corregido si solo pasa la compilación o se abre el menú.

**Cierre de fase:** las pruebas anteriores pasan en CI y al menos un dispositivo Android ARM real; no se pierde contenido de versiones anteriores.

---

## Fase 2 — Renderer 2.0, terreno y rendimiento

**Objetivo:** eliminar caras fantasma/faltantes, estabilizar la exploración y mantener memoria/CPU/GPU acotadas. No se cambia el formato de mundos sin migración verificada.

### 2.1 Geometría correcta
- Dividir cada chunk 16×16×96 en secciones 16×16×16.
- Crear snapshots inmutables con halo de vecinos y revisiones de sección/borde.
- Implementar un oráculo de caras visibles que compare el mesher simple con el greedy mesher.
- Cubrir las seis direcciones, coordenadas negativas, esquinas, cavidades, túneles, bloques parciales y límites entre chunks.
- Separar reglas de emisión de cara, oclusión y capa/material.
- Mantener SOLID, CUTOUT, TRANSLUCENT y FLUID en pases independientes.
- Tratar slabs, escaleras, vallas, puertas, trampillas, hojas, cristal y agua según cobertura real de cara; ante datos incompletos, no ocultar la cara.
- Publicar malla vacía como resultado válido para que romper el último bloque elimine geometría vieja.
- Invalidar las secciones vecinas cuando una edición toca un borde y nunca reutilizar una malla de una revisión anterior.

### 2.2 Scheduler y streaming
- Pool Rust persistente y acotado; nada de crear un hilo por chunk.
- Prioridad por distancia, dirección de movimiento y visibilidad.
- Deduplicación, cancelación por epoch y rechazo de resultados obsoletos.
- Límites de trabajos pendientes, memoria de snapshots y tiempo por frame.
- Cola CPU→GPU con backpressure; upload exclusivamente en EGL.
- Si una carga GPU falla, mantener la malla anterior y reprogramar la sección dirty.
- Streaming gradual: primero spawn, luego anillo cercano, después chunks visibles y por último distancia.
- No generar nueve o más chunks completos durante el primer frame en teléfonos de poca memoria.

### 2.3 Persistencia regional y memoria
- Crear almacenamiento regional con índice, checksums, journal/copy-on-write y recuperación.
- Cargar chunks bajo demanda; cache LRU con presupuesto de RAM.
- Guardar cambios antes de expulsar un chunk; nunca eliminar datos dirty no persistidos.
- Compatibilidad de lectura con MFVOX001–004 y migración reversible.
- Probar mundos cercanos al límite actual de 4096 chunks y viajes largos.
- Mantener las partes ya guardadas exactamente iguales: la generación nueva solo afecta chunks que todavía no existen.

### 2.4 Rendimiento y calidad visual
- Medir p50/p95/p99 de generación, meshing, upload y frame time.
- Perfetto/AGI y métricas de memoria nativa, Java y GPU.
- Perfil específico ARM64 en GPU Mali y Adreno; no inferir rendimiento móvil desde x86_64.
- Reutilizar arenas/buffers GPU, reducir allocations y evitar copias innecesarias.
- Ajuste dinámico de distancia/LOD con histéresis y presupuesto térmico.
- Agua y transparencias con orden correcto, sin z-fighting ni caras internas.
- Iluminación/AO, sombras de contacto, niebla, viento y animaciones bajo presupuestos separados.
- Herramientas de diagnóstico para mostrar chunk, sección, revisión, estado dirty y causa de descarte.

**Cierre de fase:** oráculo geométrico sin diferencias, sin mallas obsoletas visibles, memoria acotada durante exploración prolongada y métricas comparables contra la versión base.

---

## Fase 3 — Juego completo, contenido, mods y migración a Rust

**Objetivo:** convertir Minefade en un juego completo y ampliable, manteniendo la compatibilidad y sin ejecutar código arbitrario de mods.

### 3.1 Núcleo Rust
- Migrar gradualmente simulación, inventario, reglas de bloques, entidades, IA, física, recetas, generación de mundo, validación, serialización y scheduler.
- Definir ABI C estable y versionada; contratos con tamaños/alineación comprobados.
- Mantener Java/Kotlin solo como adaptador Android: Activity, permisos, SAF, ciclo de vida, audio/plataforma y controles nativos.
- Mantener C++/GLES como backend gráfico hasta que exista una abstracción Rust probada; no reescribir la API OpenGL solo por eliminar Java.
- No borrar la implementación antigua hasta que la sustituta tenga pruebas equivalentes y haya superado una versión completa.

### 3.2 Mundo y generación
- Biomas con temperatura, humedad, altura, vegetación y transición natural.
- Cuevas, minerales, estructuras, ríos, lagos y distribución por semilla determinista.
- Coordenadas negativas y bordes de región reproducibles.
- Dimensiones y ambientes con reglas propias.
- generationVersion explícita; los mundos existentes conservan sus voxels y solo las zonas no generadas usan el generador actualizado.
- Pruebas golden seeds y comparación de saves antes/después.

### 3.3 Bloques, objetos y supervivencia
- Registro unificado de bloques/ítems con forma, colisión, orientación, sonido, luz, drops, receta y persistencia.
- Herramientas, durabilidad, armaduras, encantamientos/efectos y estaciones de trabajo coherentes.
- Inventario, cofres, crafting, hornos y contenedores con transferencias transaccionales.
- Hambre, salud, daño, muerte, respawn, experiencia y progresión guardados.
- Entidades pasivas/hostiles con límites, pathfinding presupuestado y recuperación de atascos.

### 3.4 Sistema de mods existente
- Mejorar el MFMod v1 actual; no crear otro loader.
- Dependencias, opcionales, recommends/suggests, conflictos, provides, scopes y rangos SemVer.
- Diagnóstico de cadena de dependencias y compatibilidad por mundo.
- Hooks/eventos tipados y declarativos en Rust, permisos/capacidades y límites de recursos.
- Instalación transaccional, rollback, lockfile y huella de contenido.
- Mantener importación de formatos históricos como import-only.
- No ejecutar JAR/DEX/SO/APK arbitrarios ni código descargado dentro del proceso del juego.

### 3.5 LAN y contenido
- Sesión autoritativa, descubrimiento, handshake de versión/ABI/mods, snapshot inicial y deltas.
- Streaming de chunks, entidades, inventario, bloques, chat y reconexión.
- Rechazar paquetes incompatibles o excesivos y recuperar al desconectar.
- Contenido de ejemplo para validar bloques, recetas, entidades, biomas, estructuras, sonidos y UI declarativa.

### 3.6 Interfaz y experiencia
- Menús de mundos con estados claros de carga, recuperación y error.
- HUD adaptable a pantallas pequeñas, escalado, controles configurables y accesibilidad.
- Pausa funcional, inventario, crafting, opciones y confirmaciones.
- Previews de mundos sin bloquear la carga.
- Todas las acciones deben tener respuesta visible y pruebas de interacción.

**Cierre de fase:** juego estable con progresión y contenido persistente, mods de ejemplo end-to-end, LAN probado entre dos dispositivos y APK firmado actualizable.

---

## Regla de entrega para cada actualización

1. Comparar el árbol de archivos contra la versión anterior: no eliminar contenido sin una razón documentada.
2. Ejecutar tests Python, Rust y C++.
3. Compilar APK Release ARM64/ARMv7 y validar package, versionCode, versionName y certificado.
4. Instalar el APK en Android y probar creación/entrada/reentrada de mundo.
5. Adjuntar logcat y diagnóstico si falla; no ocultar una prueba fallida.
6. Descargar y entregar el ZIP de GitHub Actions de esa compilación.
7. No llamar a una versión “corregida” hasta que el test de mundo pase.

