# Minefade — Fase 2, bloque 1: Mods y LAN bajo Rust

## Objetivo de este bloque
Mover lógica determinista y sensible a validación desde Java al núcleo Rust sin romper los formatos de mods ni el protocolo LAN existente. Esta entrega es una migración incremental; no declara retirado Java.

## Implementado

### Mods
- Rust valida el contenido de datos .mfmod con los mismos límites que el lector actual: 32 KiB, 128 líneas, 512 bytes por valor, claves allowlist y ausencia de claves duplicadas.
- Se mantienen los rangos admitidos de spawn, movimiento, entidades, mundo, drops y minería.
- Java consulta Rust al leer un paquete. Si la biblioteca nativa está ausente, conserva el camino anterior; si Rust rechaza el contenido, el paquete no se carga.
- La comparación de versiones de dependencias se ejecuta en Rust y conserva la semántica actual de tres componentes numéricos.

### LAN
- Rust valida estados de jugadores (valores finitos y límites espaciales/movimiento).
- Rust valida ediciones de bloques y sus límites de coordenadas/ID.
- Rust realiza la interpolación de posiciones y la ruta angular más corta para el yaw.
- Java mantiene por ahora las adaptaciones Android necesarias: NSD/mDNS, permisos/multicast lock, ciclo de vida, sockets TCP, callbacks UI y transporte de mensajes.

### Instalación de paquetes MFMod v2/v3 en Rust (validación pendiente)
- Android SAF lee el archivo seleccionado con un límite de 20 MiB y entrega los bytes a Rust.
- Rust abre el ZIP, limita entradas y expansión total, rechaza rutas absolutas/traversal, entradas duplicadas y symlinks.
- Valida manifiestos v2/v3, compatibilidad de versión del motor, SHA-256, lista de archivos, capacidades, dependencias y conflictos.
- Escribe en un directorio temporal, sincroniza los archivos y publica el paquete mediante renombrado atómico.
- Java vuelve a validar el contenido MFMod v3 y sus definiciones antes de mostrarlo al jugador.
- Las implementaciones Java anteriores se conservan como fallback si la biblioteca nativa no está disponible.

### Grafo de dependencias y conflictos (bloque siguiente)
- Rust recibe registros acotados de mods, dependencias y conflictos y calcula un orden topológico determinista.
- Detecta IDs duplicados, dependencias ausentes/desactivadas, versiones mínimas no satisfechas, conflictos declarados y ciclos.
- El administrador Android consulta el grafo Rust antes de activar o desactivar paquetes; si el núcleo nativo no está disponible conserva el control Java anterior.
- MFMod v3 admite ahora el campo opcional `conflicts` (lista de IDs), manteniendo compatibles los manifiestos existentes que no lo incluyen.
- El orden y los indicadores de error se devuelven a través de JNI; no se eliminan las comprobaciones de seguridad del lector actual.

## ABI y compatibilidad
- Las funciones nuevas se exponen mediante la ABI C existente, sin cambiar MINEFADE_CORE_ABI_VERSION.
- Se conserva el protocolo LAN versión 4 y los mensajes HELLO, WELCOME, PLAYER, STATE, BLOCK, CHAT y LEAVE.
- Se conservan los formatos .mfmod, .mfmod2 y .mfmod3, el manifiesto de mundo y las partidas existentes.
- Los importadores Android/SAF y las operaciones atómicas de archivos siguen en Java en este bloque.

## Pruebas Rust añadidas
- Aceptación de un paquete de datos válido.
- Rechazo de claves desconocidas, duplicados, valores no finitos y valores fuera de rango.
- Comparación de versiones compatible con la regla actual de tres componentes.
- Validación de estados LAN y ediciones de bloques.
- Interpolación de posiciones y yaw por el arco angular más corto.

## Pendiente para completar este bloque de fase 2
1. Migrar a Rust el grafo completo de dependencias, conflictos y orden de activación a partir de manifiestos v2/v3.
2. Completar la validación CI de la nueva instalación Rust, migrar también actualización/eliminación y cubrir ZIPs corruptos, duplicados, symlinks y bombas de expansión con pruebas automatizadas.
3. Migrar el transporte TCP, el protocolo de mensajes, la cola de eventos y las sesiones LAN a Rust. Android NSD/mDNS seguirá siendo un adaptador del sistema.
4. Añadir pruebas instrumentadas Android para dos dispositivos/emuladores, reconexión, desconexión, pérdida de paquetes y modificaciones simultáneas.
5. Validar compilación y APK ARM64/ARMv7; probar instalación, arranque y sesiones reales antes de marcar el bloque como terminado.

## Criterio de aceptación
No retirar las implementaciones Java antiguas hasta que las nuevas rutas Rust pasen las pruebas de regresión, mantengan compatibilidad de datos y se haya comprobado una sesión LAN real.