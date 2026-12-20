# Auditoría del sistema de mods — Minefade 1.0.4

**Base:** `release/1.0.4-world-ui-phase1`  
**Commit inspeccionado:** `688ee09ed39a77ae00d019beef7a83cb92bcb7c3`  
**Alcance:** lectura estática de Java, JNI/C++, Rust, formatos, validadores, registros, pruebas y workflow. Esta auditoría no afirma que todos los tipos de contenido estén probados dentro de un mundo real.

## 1. Conclusión

Minefade ya tiene un sistema de mods propio y bastante más amplio que un simple cargador de ajustes. No debe reemplazarse ni ponerse otro encima. La ruta correcta es **completar y reforzar el sistema existente**:

- Android/Java: selección de archivos, importación, instalación atómica, lista, activación y desactivación.
- Rust: validación de paquetes, integridad, esquemas de contenido y resolución determinista de dependencias.
- JNI/C++: carga de los paquetes habilitados y registro en los sistemas que consume el motor.
- Motor: bloques, objetos, recetas, biomas, estructuras, entidades, drops y recursos.

La brecha principal no es “no hay soporte para mods”; es que el soporte actual tiene contratos repartidos entre varias capas y algunas funciones declaradas todavía necesitan verificación de extremo a extremo, especialmente UI, recursos y objetos personalizados.

## 2. Qué existe en el código de 1.0.4

### Android — `ModManager.java`

- Importa paquetes desde el selector de documentos Android.
- Reconoce paquetes de datos MFMod y conserva compatibilidad con formatos anteriores.
- Valida rutas, límites de tamaño, manifiestos y recursos antes de instalarlos.
- Escribe en una carpeta temporal y después mueve el paquete a su ubicación definitiva.
- Permite activar/desactivar el paquete sin ejecutar JAR, DEX, bibliotecas nativas ni scripts descargados.
- El importador v3 acepta manifiestos con capacidades, dependencias, hashes y ficheros declarados; las definiciones pasan por validación adicional en Rust.

### Rust

- `mod_package.rs`: comprueba ZIP, manifiesto, rutas seguras, enlaces simbólicos, duplicados, límites de expansión, ratios de compresión, tamaños y SHA-256.
- `mod_content.rs`: valida IDs con namespace, límites de cantidad, referencias entre bloques/objetos/recetas/entidades/biomas/estructuras, rangos de estadísticas y recursos.
- `mod_registry.rs`: resuelve dependencias, versiones, conflictos y ciclos en un orden determinista.
- Los eventos declarativos admitidos están limitados; no existe ejecución de código arbitrario de mods.

### C++ — `ModContentRegistry`

El registro actual carga y prepara:

- Bloques con forma, dureza, herramienta, drops y texturas.
- Objetos con icono, tipo, daño, durabilidad, protección y ranura de armadura.
- Recetas y sus ingredientes/salidas.
- Eventos declarativos de rotura de bloque con acciones de drop.
- Biomas por rangos de temperatura/humedad.
- Estructuras compuestas por bloques.
- Entidades con atributos y referencias a modelos/texturas/animaciones.
- Recursos visuales del paquete y documentos de interfaz registrados.

El atlas base conserva sus coordenadas y se amplía por filas para alojar texturas de mods. Los recursos de textura que llegan al atlas C++ deben respetar el formato RGBA 16×16 que espera `RegisterTexture`.

## 3. Problemas y riesgos detectados

### P0 — Contratos de formato repartidos

Java, Rust y C++ validan etapas distintas del paquete. Hay compatibilidad con varios formatos y conversiones históricas; eso facilita conservar mods antiguos, pero aumenta el riesgo de que una capa acepte algo que otra interpreta de manera diferente.

**Mejora:** mantener los formatos ya publicados, pero establecer una única tabla de compatibilidad y pruebas de contrato compartidas. No renombrar ni retirar formatos instalados en esta corrección.

### P0 — Falta una prueba end-to-end de cada capacidad

Que Java acepte `data/items.json` o que Rust valide `data/biomes.json` no demuestra por sí solo que el jugador pueda usar el objeto, fabricar la receta o encontrar el bioma generado.

**Mejora:** cada capacidad debe tener un paquete de prueba que se importe, active, cargue en un mundo, se use y se guarde/reabra. Los errores deben indicar archivo, ID y campo; no limitarse a devolver `null`.

### P1 — Diagnósticos insuficientes en importación

Varias rutas de importación capturan excepciones y devuelven `null`. Es seguro para evitar cierres, pero oculta al usuario la causa real de un rechazo.

**Mejora:** conservar el comportamiento seguro y añadir un resultado estructurado: código de error, ruta, campo, detalle y sugerencia. No mostrar stack traces internos al jugador.

### P1 — Identificadores y guardados

Los IDs de contenido deben seguir siendo estables entre sesiones. Un mod desactivado o ausente no debe provocar que bloques u objetos desconocidos se conviertan silenciosamente en aire.

**Mejora:** guardar el mapa de IDs usados por mundo, versión/hash de cada mod y política de contenido ausente. Si falta un paquete, abrir el mundo en modo protegido o pedir restaurarlo; nunca descartar datos sin confirmación.

### P1 — UI y recursos

El registro conoce documentos UI, pero debe verificarse que el runtime de RmlUi pueda resolver de forma segura sus hojas RCSS, fuentes e imágenes dentro de la raíz del mod. La ruta de recursos debe bloquear `..`, rutas absolutas, symlinks y referencias que salgan del paquete.

**Mejora:** extender el FileInterface existente con raíces confinadas por paquete, namespaces y fallback a la UI base. Las acciones de UI deben ser una lista permitida; un documento de mod no debe poder invocar JNI ni funciones arbitrarias del motor.

### P1 — Conflictos de contenido

La resolución de dependencias existe, pero hay que probar colisiones de IDs, reemplazos de recursos, orden de carga y referencias cruzadas entre paquetes.

**Mejora:** IDs namespaced obligatorios, prioridad explícita y resolución determinista. Rechazar conflictos no declarados en vez de sobrescribir contenido silenciosamente.

### P2 — Rendimiento y estabilidad

No hay evidencia suficiente de límites de tiempo/memoria por paquete durante el uso en dispositivos modestos, ni de que cargar muchos recursos no cause pausas.

**Mejora:** presupuestos de archivos, atlas, memoria y tiempo de carga; caché de recursos; carga fuera del hilo de render y publicación atómica del registro antes de entrar al mundo.

## 4. Investigación de referencia: Diagonal Fences

El mod de referencia conecta cercas situadas en las cuatro diagonales para crear esquinas y trazados oblicuos más naturales. También contempla cercas de otros mods y una exclusión explícita para bloques que no deben conectarse en diagonal. No es solo una textura: requiere geometría, detección de vecinos y coherencia entre cliente/servidor.

**Adaptación nativa propuesta para Minefade:**

1. Mantener `BlockShape::Fence` y el registro de bloques actual.
2. Calcular ocho vecinos de forma determinista al construir la malla del chunk.
3. Añadir segmentos de baranda orientados hacia cada vecino diagonal válido; evitar duplicar segmentos cuando la cerca ya está conectada por un lado cardinal.
4. Hacer que el criterio de conexión use la forma/etiqueta del bloque y no nombres de bloques codificados.
5. Incorporar una propiedad de exclusión equivalente a `non_diagonal_fences` en los datos del bloque o del paquete.
6. Invalidar las mallas de los chunks vecinos cuando una cerca se coloca o rompe en el borde.
7. Probar las 16 combinaciones de vecinos cardinales, las cuatro diagonales, los límites de chunk, las cercas de mods y las exclusiones.

**No se debe copiar el JAR de Diagonal Fences a Minefade.** Sus dependencias Fabric/Forge/NeoForge/Puzzles Lib pertenecen al entorno Java Edition y no forman parte del runtime Android nativo de Minefade.

## 5. Investigación de referencia: Paraglider

El mod de referencia no consiste solo en planear. Su bucle principal incluye:

- Un planeador equipado/en mano que se abre al saltar durante una caída.
- Sustentación y control horizontal con descenso más lento.
- Resistencia consumible mientras se planea.
- Corrientes ascendentes cerca de fuentes de calor/fuego.
- Mejoras de resistencia y salud mediante objetos de progresión y puntos de intercambio.
- Opciones de durabilidad y velocidad horizontal.

**Adaptación nativa propuesta para Minefade:**

1. Añadir el planeador como objeto del registro actual, con icono, receta, durabilidad y estado equipado.
2. Añadir un estado de movimiento `gliding` al jugador, sin cambiar la física normal cuando no se cumplen las condiciones de activación.
3. Activarlo al mantener el objeto y saltar mientras el jugador cae; impedir activación bajo techo, en agua, al estar en el suelo o cuando no hay resistencia.
4. Aplicar una curva física estable: limitar velocidad vertical terminal, convertir parte de la entrada horizontal en avance y conservar control del jugador.
5. Crear una reserva de resistencia con consumo por segundo, recuperación en tierra y reglas configurables. El HUD debe mostrarla sin tapar la barra de salud.
6. Añadir corrientes ascendentes configurables por tipo/estado de bloque; el fuego puede impulsar al jugador, con límite de altura y fuerza para evitar bucles infinitos.
7. Añadir mejoras de salud/resistencia como progresión opcional del juego, no como modificación directa de atributos por un mod sin límites.
8. Sincronizar estado, resistencia y velocidad en LAN para evitar que cada cliente calcule un vuelo distinto.
9. Probar activación, aterrizaje, colisiones, agotamiento, fuego, agua, cambio de dimensión, guardado y multijugador.

**No se debe importar el JAR de Paraglider ni sus dependencias.** Se implementa la misma experiencia de juego mediante los sistemas de jugador, objetos, progresión y HUD ya existentes.

## 6. Orden de implementación recomendado

### Paso A — Reparar CI y mejorar observabilidad
- Corregir el paso de smoke test de Android que falló por sintaxis de shell.
- Evitar el bloqueo de `am start -W`; iniciar la actividad sin espera de primer frame y comprobar después que permanece reanudada.
- Analizar logcat mediante Python, sin condicionales shell frágiles.
- Conservar artefactos de diagnóstico incluso cuando el test falla.

### Paso B — Endurecer el sistema actual
- Unificar los resultados de validación Java/Rust/C++ sin romper los formatos antiguos.
- Mostrar errores de importación útiles.
- Añadir pruebas de paquetes con rutas inseguras, hashes incorrectos, dependencias ausentes, ciclos, IDs duplicados y referencias inexistentes.
- Añadir un manifiesto de mods por mundo y comprobación de compatibilidad LAN.

### Paso C — Diagonal Fences
- Implementar geometría diagonal y reglas de conexión dentro del mesher existente.
- Añadir exclusiones configurables y pruebas de invalidación entre chunks.
- Probar también cercas registradas por mods.

### Paso D — Paraglider
- Integrar el objeto en el registro existente.
- Añadir planeo, resistencia, corrientes ascendentes y HUD.
- Sincronizar LAN y añadir pruebas de regresión de movimiento.

### Paso E — Verificación de entrega
- Comparar los recursos, IDs y archivos de contenido con 1.0.4 antes de generar APK.
- Probar importación/activación/desactivación y mundos anteriores.
- Ejecutar tests Python, Rust y C++, build Release firmada y smoke test Android.
- Entregar el ZIP exacto de GitHub Actions y APK solo después de verificar artefactos, firma, versionCode, ABI y hash.

## 7. Criterio de seguridad

Los mods siguen siendo paquetes de datos. No se habilitará ejecución de scripts arbitrarios, JAR/DEX, JNI, bibliotecas `.so`, acceso libre a archivos ni red desde un mod. La compatibilidad de contenido se ampliará mediante registros y acciones declarativas limitadas. Esta decisión reduce el riesgo de que un paquete importado pueda ejecutar código con los permisos de Minefade.

## 8. Estado de esta revisión

- [x] Inspeccionada la rama 1.0.4 y el flujo rojo.
- [x] Identificado el error de sintaxis del paso final de smoke test.
- [x] Corregido el workflow para iniciar la actividad sin `-W` y analizar el logcat con Python.
- [x] Documentadas las capacidades actuales y las brechas.
- [ ] Reejecutar CI tras la corrección.
- [ ] Implementar y probar conexiones diagonales de cercas.
- [ ] Implementar y probar el planeador y su sistema de resistencia.
- [ ] Generar APK y ZIP firmado tras superar todas las verificaciones.
