# Implementación adicional de las fases 1 y 2 — Minefade 1.1.5

Base de trabajo: rama `work/1.1.5-phase1-mfmod-integrity`, derivada de la línea Minefade 1.1.5.
Android: `versionName 1.1.5`, `versionCode 54`. La línea `main` 1.0.2 no se usa como base.

La versión de motor se declara una sola vez en `app/build.gradle.kts` y se transmite a CMake como `MINEFADE_ENGINE_VERSION`. El verificador Rust de paquetes históricos recibe esa versión por la ABI existente; ya no compara todos los paquetes contra una cadena `1.1.5` escrita manualmente.

## Fase 1 — MFMod único

- El importador canónico `.mfmod` usa el instalador Rust para extraer en `files/mod-staging`, fuera de la carpeta activa `mods/`.
- El árbol instalado se valida con el mismo validador Rust de contenido antes de publicarlo.
- Para actualizar un ID existente, se conserva el directorio previo mediante rename atómico a `files/mod-backups/`, fuera de la carpeta que enumera el runtime.
- Se rechazan descensos de SemVer y sustituciones con la misma versión; los paquetes deben incrementar su versión para actualizarse.
- Se conserva el estado activo/inactivo y se vuelven a comprobar contenido, manifiesto y dependencias Rust antes de finalizar.
- Si la publicación o la validación posterior falla, la nueva carpeta se elimina y se restaura el respaldo. Si la restauración falla, el respaldo permanece intacto y el gestor registra la ruta exacta.
- Los adaptadores históricos `.mfmod2` y `.mfmod3` normalizan al formato canónico v1 y pasan por el mismo commit transaccional; no crean otro cargador.
- Se añaden regresiones para staging, backup, rollback, downgrade y normalización histórica.

Pendiente en fase 1: una prueba instrumentada de actualización fallida sobre dispositivo/mundo real; eliminar el hardcode de 1.1.5 del verificador Rust v3 y enlazar la versión Gradle/CMake como fuente única; completar el CLI de autoría/inspección; y terminar la batería de compatibilidad de mundos antiguos y mods activos.

## Fase 2 — Rig y adjuntos

- Se añade una única tabla `EquipmentRegistry` y el contrato `AttachmentSystem` con sockets estables de mano, cabeza, torso, cinturón, espalda y pies.
- Las cuatro piezas de armadura se adhieren a pivotes animados; una armadura equipada reemplaza la superposición cosmética para evitar dobles mallas.
- Las manos siguen ahora el movimiento de los brazos.
- Las espadas/herramientas seleccionadas se dibujan en la mano derecha de tercera persona; una espada extra de la barra rápida puede mostrarse enfundada en la espalda.
- La vista de primera persona continúa usando el único `FirstPersonRenderer` existente; no se duplicó el viewmodel ni el renderer.
- El avatar local recibe su inventario en el mismo método de construcción de malla.

Pendiente en fase 2: perfiles completos para modelos `.mfmodel`/materiales propios de mods; configuraciones de socket editables desde MFMod; vaina/cinturón por familia de arma; máscara de submallas para evitar todo solapamiento en posturas extremas; caché GPU; transferencia de equipamiento en LAN; y pruebas visuales automatizadas de salto/agachado/ataque. Esta entrega es una primera implementación procedural de sockets y equipo, no la fase 2 completa.

## Menú de pausa

El shell y sus contenedores reciben anchos numéricos calculados en DP, evitando el colapso observado en el emulador. El smoke test usa el centro del mismo espacio táctil efectivo y sigue exigiendo el evento real `resume`; no se sustituye por una segunda pulsación de pausa.

## Validación de release

No marcar como release hasta pasar Python, Rust, C++, Android build, verificación de firma, instalación y apertura/pausa/reanudación/reentrada a mundo en el emulador. El APK candidato anterior no contiene esta revisión y no debe presentarse como el APK actualizado.


## Animaciones MFModel 2.0 (fase 3)

El formato `.mfmodel` 1.0 se mantiene y continúa siendo el valor predeterminado del compilador. La versión 2.0 conserva las secciones binarias 1.0 y añade una extensión final `MF2X`, cubierta por el CRC del archivo. La extensión define modos loop/once/hold, capas base/inferior/superior/aditiva, prioridades, fundidos, máscaras óseas, marcadores temporizados y transiciones dirigidas.

Los metadatos avanzados viven en `animations.json` dentro de `minefade`; cada clip puede incluir `mode`, `layer`, `priority`, `mask`, `blend_in`, `blend_out` y `events` con `time` y `name`. El bloque global acepta `bone_masks` y `transitions`. Se compila mediante `python tools/mfmodelc.py --format-version 2`. El compilador rechaza metadatos v2 si se solicita v1 para no perder datos silenciosamente.

Los marcadores se exponen mediante `AnimationController::CollectEvents`; el consumidor debe guardar un reloj previo por entidad y consumir cada intervalo solo una vez. La definición de un marcador no implica que todos los mods ya conecten automáticamente sonido, partículas o ventanas de impacto; esa integración debe validarse en el juego.


## Fase 2 — máscara de geometría base del jugador

La composición de equipo ahora determina cuatro máscaras de cuerpo a partir de los slots reales de inventario. Con casco, se ocultan pelo/cabello base; con peto, la túnica y la geometría base de ambos brazos se omiten; con leggings, se omiten los pantalones base; con botas, se omite el calzado base. Las manos y la cara permanecen, y el primer-persona sigue usando el `FirstPersonRenderer` existente. Esto evita superponer las capas base que quedan cubiertas por armadura.

Los modelos de armadura y herramientas siguen siendo primitivas procedurales por color de material; no son aún modelos UV/texturizados .mfmodel individuales. La vista en suelo y los perfiles completos de enfundado/desenfundado tampoco están terminados. Las pruebas de esta entrega verifican el contrato de máscaras a nivel de fuente; todavía falta una escena de poses extremas y validación visual real en el emulador con todas las piezas combinadas.


### Fase 3 — consumo de eventos en runtime

Los eventos de MFModel 2.0 ya tienen un consumidor integrado en EntityVisualSystem y Engine. Cada entidad mantiene un reloj local de su estado de animación y un cursor de eventos, ambos de solo ejecución y nunca serializados. Al cambiar de estado se reinicia el reloj del clip y del cursor; al evaluar un fundido se utiliza además el reloj retenido de la pose anterior. El consumidor recorre las pistas activas del estado, recoge los marcadores cruzados y avanza el cursor una sola vez por paso.

Los nombres sound.* permitidos se traducen a las máscaras existentes de SoundEffects.java, sin añadir un segundo mezclador. Los marcadores particle.footstep, particle.dust y particle.impact reutilizan el pool limitado de partículas que ya existe; no abren un pase GPU nuevo. Los eventos desconocidos se ignoran sin ejecutar código del mod. Los marcadores se entregan desde el hilo de actualización, no desde el renderizador. La integración con daño real/ventanas de golpe, muerte de criaturas y loot sigue pendiente.


## Mod de demostración MFMod v1 — Frontier Demo

Se añade `examples/frontier_demo` como fuente original de un paquete canónico `.mfmod` v1. Contiene una mena de cristal con textura RGBA 16×16, dos objetos, una receta de refinado y un evento declarativo `block.break` que puede soltar fragmentos. No utiliza scripts, GLSL, permisos de sistema ni APIs no admitidas. El test de Rust comprueba las referencias del registro; el test de herramientas construye el ZIP y verifica hashes, capacidades y la textura de 1024 bytes. Todavía falta instalarlo y activarlo en la aplicación Android real.


### Fase 3 — sincronización del impacto con la animación

El combate del jugador ya no aplica daño al iniciar el toque. Engine registra un ataque pendiente y consulta `Player::AttackHitWindow()`, que reutiliza el evaluador Rust de poses v2. El daño y el desgaste del objeto se aplican una sola vez al cruzar el umbral de impacto. Si el objetivo deja el alcance durante la preparación, el ataque no aplica daño. El desgaste se conserva solo para el objeto que inició el golpe. La resolución se ejecuta en el hilo de simulación, no en el renderizador.
