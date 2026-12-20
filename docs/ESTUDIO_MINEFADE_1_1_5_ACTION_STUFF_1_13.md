# Estudio técnico: Minefade 1.1.5 + Action Stuff 1.13

Fecha: 2026-12-12
Rama examinada: release/1.1.5-repository-refresh
Objetivo: sustituir y mejorar los recursos internos de Minefade usando el pack suministrado como fuente de trabajo. Minefade NO debe convertirse en un importador de packs ni pedir al jugador que importe Action Stuff.

## 1. Inventario real de Minefade 1.1.5

El árbol app/src/main/assets contiene 36 archivos:
- 20 sonidos WAV.
- 10 archivos JSON de datos de bloques y módulos.
- 5 archivos de recursos de la oveja (definición, geometría, animaciones, controlador y textura).
- 1 atlas de bloques RGBA.

El atlas se declara en MinefadeSurfaceView.java como 576 × 702 píxeles y 1.242 tiles. Se entrega al motor nativo por JNI. El motor usa el atlas para el mundo y los iconos de interfaz.

Las entidades son el área visual más limitada: el contenido base versionado incluye una oveja como modelo esquelético completo. El motor tiene un cargador binario MFModel v1, validador de jerarquía/huesos/cubos/materiales/clips/pistas y evaluador con interpolación lineal, slerp y mezcla de transiciones.

## 2. Inventario real de Action Stuff 1.13

El manifiesto del archivo entregado declara formato 3, versión 1.1.68, motor mínimo 1.26.40 y capacidad PBR. Incluye SP0 Custom Experience, SP1 Vanilla Experience y SP2 Full Experience.

El ZIP contiene 1.146 entradas. Dentro de los contenedores brarchive se verificaron 20.569 miembros:

| Tipo | Cantidad |
|---|---:|
| PNG | 9.761 |
| JSON | 9.629 |
| OGG | 958 |
| TGA | 217 |
| MATERIAL | 3 |
| LANG | 1 |

Distribución por subpack:

| Subpack | JSON | PNG | TGA | MATERIAL |
|---|---:|---:|---:|---:|
| SP0 | 1.957 | 2 | 0 | 0 |
| SP1 | 1.034 | 441 | 19 | 0 |
| SP2 | 2.153 | 6.360 | 126 | 1 |

También hay recursos compartidos: 958 sonidos OGG, 693 modelos JSON, 2.958 texturas PNG, 1.409 JSON de textura y 72 TGA, además de controladores, partículas, UI y materiales.

Conteo de definiciones JSON en el conjunto del pack:
- 3.654 clips de animación.
- 1.052 definiciones de controladores de animación.
- 1.352 controladores de renderizado.
- 4.586 geometrías.

Son definiciones encontradas, no una promesa de que cada recurso se pueda ejecutar sin adaptación en Minefade.

## 3. Qué contiene realmente el pack y qué exige al motor

Las animaciones incluyen canales de rotación, posición y escala; claves Catmull-Rom con valores pre/post; duración variable, bucles y mantener el último fotograma; expresiones con query, variable, Math, condiciones y temporizadores; controladores con estados, transiciones condicionales, on_entry, mezcla y selección dinámica.

Las entidades enlazan geometrías, texturas, animaciones y render controllers por identificadores. Parte de los nombres está ofuscada, pero los JSON mantienen las relaciones entre recursos. No basta con copiar PNG y JSON: deben conservarse las referencias y la lógica de cada entidad.

El pack también incluye materiales PBR, partículas, sonidos, UI, texturas animadas y efectos. El renderer actual de Minefade es OpenGL ES 3 y su atlas de bloques usa tiles fijos; no implementa automáticamente todos los materiales, expresiones ni controladores Bedrock.

## 4. Diferencias que impiden una sustitución directa

1. El pack declara como mínimo Bedrock 1.26.40; Minefade 1.1.5 tiene un motor propio y no es el runtime de Bedrock.
2. tools/mfmodelc.py admite un subconjunto de geometría/animación Bedrock y genera MFModel v1; no representa toda la semántica del pack.
3. El evaluador de Minefade trabaja con pistas y estados simples. No ejecuta expresiones arbitrarias Bedrock ni todos sus controladores.
4. El renderer de Minefade parte de un atlas RGBA fijo. Para sustituirlo se deben actualizar a la vez el atlas, el mapa de tiles/índices, las definiciones de bloques y los iconos/UI que dependan de esos índices.
5. Los OGG del pack no se pueden renombrar sin más a WAV: deben convertirse a un formato compatible o integrarse mediante un decodificador OGG.
6. PBR, materiales, partículas, flipbooks y UI requieren sistemas equivalentes en Minefade.

## 5. Diseño de sustitución para Minefade

La sustitución se hará dentro del contenido incluido en el APK y de los sistemas nativos del juego. No habrá pantalla de importar pack, gestor de pack necesario para Action Stuff ni lector brarchive en producción.

Orden de conversión:
1. Texturas de bloques: construir tabla explícita block id -> tile y regenerar atlas y manifiesto de tiles. Mantener UV, transparencia, caras y animaciones coherentes. Verificar que no cambian los IDs de guardado.
2. Modelos y texturas de entidades: resolver las parejas geometry/texture desde minecraft:client_entity y reemplazar los modelos nativos. Validar escala, pivotes, UV y sombras.
3. Animaciones: ampliar el modelo nativo para curvas/interpolación y canales necesarios; trasladar evaluación determinista al núcleo Rust con ABI C pequeña, o mantener puente C++ solo donde el renderer lo requiera. No evaluar expresiones arbitrarias como código: implementar operaciones necesarias mediante intérprete limitado y seguro.
4. Controladores: convertir estados, condiciones y mezclas a una máquina de estados propia, con variables y consultas tipadas. Definir locomoción, idle, ataque, uso, daño, muerte y acciones específicas.
5. Sonidos: asignar eventos y convertir OGG a formato compatible si hace falta.
6. Efectos: implementar partículas y texturas animadas de alto impacto; PBR y UI avanzada después de medir renderer y memoria en Android.

Los recursos se cargarán bajo demanda, con límites de memoria, validación en build y fallback si falta un recurso. No se deben cargar los 20.569 miembros a la vez.

## 6. Investigación del cierre al entrar a un mundo

Ruta actual observada:
1. MainActivity.startWorld() marca el mundo y crea MinefadeSurfaceView.
2. MinefadeSurfaceView.EngineRenderer.onSurfaceCreated() configura EGL/GLES y lee atlas/modelo/textura.
3. NativeBridge.nativeInit() copia los bytes y llama a Engine::Initialise().
4. Engine::Initialise() carga o crea el mundo, genera el chunk de aparición, solicita chunks cercanos, resuelve posición segura, compila shaders, construye y sube la malla inicial, prepara UI y guarda el mundo.
5. La aplicación informa WORLD_ENTRY_READY cuando el motor notifica que está listo.

El smoke test intenta crear un mundo desechable, entrar, comprobar shader y malla, pausar/reanudar y volver a entrar al mundo guardado. Debe completarse con ejecución real en emulador y dispositivo ARM.

### Error reproducible detectado y corregido en esta fase

El workflow #621 ejecutó pruebas Python: 319 aprobadas y 1 fallida. No fue un crash del motor: el test de coordenadas de pausa fallaba porque el patrón regex estaba doblemente escapado y no encontraba los números de los bounds de UIAutomator.

Se corrigió tests/emulator_world_entry_smoke.py para usar el patrón numérico correcto. La prueba valida que los taps usan los límites lógicos de la ventana Android y no el ancho del framebuffer.

Esto corrige el fallo del test que bloqueaba CI, pero no declara solucionado el cierre real al entrar al mundo. Hay que ejecutar el workflow corregido y pasar la prueba Android de entrada/reentrada.

## 7. Hallazgos y controles preventivos

- No cambiar IDs de bloques ni formato de guardado al sustituir el atlas.
- Verificar que todo material/textura referenciado existe antes de compilar.
- Rechazar geometrías con jerarquías inválidas, referencias fuera de rango, UV fuera de atlas o claves no finitas.
- Limitar huesos, vértices, clips, claves, dimensiones de texturas y memoria GPU.
- Probar mundo nuevo y guardado antiguo tras cambios en generación, recursos o renderer.
- Capturar logcat, tombstones, errores GLES, shader logs y memoria en cada smoke test.
- Probar pausa/reanudación de Activity y recreación de EGL.
- Conservar atlas anterior como fallback hasta validar el nuevo en Android ARM.

## 8. División del trabajo

Fase 1 — Estudio, diagnóstico y base estable: inventariar recursos reales, mapear sistemas, definir sustitución y corregir fallos reproducibles de CI. Esta documentación y el arreglo regex pertenecen a esta fase.

Fase 2 — Sustitución de recursos: reemplazar atlas/texturas de bloques, modelos de entidades, animaciones, sonidos y efectos por recursos adaptados al motor. Integrados en el juego, no como pack importable.

Fase 3 — Estabilidad, rendimiento y APK: corregir fallos restantes de entrada/reentrada, optimizar carga/renderizado, ejecutar pruebas Python/Rust/C++, probar emulador y ARM, compilar, firmar y verificar APK instalable.

## 9. Alcance y permisos

Action Stuff es un pack de terceros de Oreville Studios. Los archivos se usan como entrada de trabajo para el APK solicitado. Antes de publicar o redistribuir recursos extraídos en un repositorio público, debe comprobarse que la licencia lo permite. El código del motor, la conversión y los recursos originales de Minefade pueden mantenerse en el repositorio sin publicar copias no autorizadas del pack.


## 10. Evidencia histórica del fallo de entrada y corrección ya presente

La revisión de los workflows anteriores encontró un fallo real y concreto en el arranque nativo:

- El log de inicialización de RmlUi tenía un formato con dos marcadores %s, pero solo recibía un argumento.
- El commit 004ca5685899eb9b4b0b94eff56b45f4820c755e eliminó el marcador sobrante.
- El workflow #615 construyó el APK, ejecutó pruebas Python y Rust/C++, instaló Minefade en el emulador y alcanzó los registros Initial mesh upload complete, World ready y WORLD_ENTRY_READY.
- Ese workflow no falló al entrar al mundo: falló después, durante la comprobación de interacción del botón de pausa, porque no apareció el evento HUD action received: pause.

Por tanto, el defecto de formato de log que podía provocar un fallo nativo de inicialización ya está corregido en el código de la rama. La evidencia #615 confirma que el motor pudo crear y mostrar un mundo en el emulador. Falta validar de nuevo con el estado actual, superar la prueba de pausa/reanudación y probar la reentrada en un mundo guardado.

Se añadió tests/test_native_startup_regressions.py para impedir que vuelva a introducirse el marcador de formato sobrante en el log de RmlUi.


## 11. Perfil de recursos elegido para la sustitución

La base visual principal será SP2 Full Experience, porque contiene el conjunto más completo de recursos del pack. SP1 Vanilla Experience se conservará como referencia comparativa para identificar qué elementos son animaciones/efectos añadidos sobre texturas de estilo vanilla. SP0 solo se usará cuando aporte variantes o comportamiento que no esté en SP2.

La conversión cubrirá todas las categorías que tengan equivalente o que podamos implementar en Minefade: atlas y texturas, geometrías, animaciones, controladores, sonidos, partículas, materiales y elementos visuales de interfaz. Se resolverán primero las referencias usadas por entidades/bloques y después los recursos compartidos; no se copiarán indiscriminadamente archivos huérfanos o duplicados al APK.
