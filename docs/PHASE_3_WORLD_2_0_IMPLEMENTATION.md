# Minefade 1.1.5 — Fase 3: mundo, biomas y flora

## Base y compatibilidad
- Base de trabajo: release/1.1.5-repository-refresh, versionCode 54.
- La generación nueva usa la versión 6. Los mundos guardados con versiones 1–5 siguen usando sus algoritmos originales al crear chunks nuevos.
- Los IDs de biomas 0–31 no se renumeran. Se agregan Redwood Forest (32), Autumn Forest (33) y Alpine Grove (34).
- Se conserva el rango previo de 342 bloques fuente y 97 ítems sintéticos (IDs 0–438). Se agregan 45 bloques de madera (439–483) y tres bloques de hierba (484–486).
- El formato MFVOX y sus datos serializados no cambian; solo se conserva/lee la versión de generación ya existente.

## Implementado
- Clasificación climática versionada V6 para secuoya, bosque otoñal y arboleda alpina.
- Reglas de superficie específicas: césped verde de secuoya, hierba otoñal y hierba alpina; nieve alpina por altura y temperatura.
- Árboles con siluetas diferentes: secuoyas altas y estrechas, copas otoñales más amplias y copas alpinas compactas.
- Familias de madera completas: troncos, troncos descortezados, tablones, hojas, brotes, escaleras, losas, vallas, puertas de valla, puertas, trampillas, botones, placas de presión y carteles.
- Recetas para cada pieza de las tres familias; los componentes de construcción requieren mesa de trabajo.
- Modelos de flores deterministas por especie, con tallos finos, tamaños de flor distintos y formas agrupadas/altas en lugar de dos planos genéricos.
- Texturas procedurales: cara superior de hierba con césped, laterales de tierra con borde verde, follaje por grupos con bolsillos oscuros y nervaduras; flores con patrones de pétalos y centro por especie.
- Se sincroniza la ruta de respaldo C++ para que el resultado no dependa de que Rust esté disponible durante una recuperación.

## Fases 1 y 2: correcciones incluidas
- Corregido el error del renderer Rust que calculaba el rango vertical ocupado, pero no restauraba el desplazamiento min_y al convertir la máscara greedy en vértices. El fallo desplazaba geometría de bloques elevados y rompía la prueba de cavidades.
- Se mantienen las comprobaciones de revisiones del chunk y los cuatro vecinos antes de publicar mallas asíncronas.
- Se amplía la cobertura de pruebas de malla vacía, bloques altos, cavidades, IDs de catálogo, recetas y controles/minimapa.

## Pendiente antes de aprobar la fase completa
1. Añadir crecimiento persistente de brotes/saplings, con requisitos de luz/espacio y drops/replantado.
2. Conectar tintes por bioma a hierba, hojas y agua sin duplicar atlas innecesariamente.
3. Completar simulación de fluidos por niveles, fuentes, caída, propagación y guardado; el shader/oleaje visual actual no equivale a simulación.
4. Resolver árboles y estructuras que cruzan límites de chunks con ownership determinista y pruebas de costura; la generación actual puede recortar copas al borde del chunk.
5. Ejecutar pruebas deterministas de todos los biomas, atlas, Rust, C++, Android ARM64/ARMv7, instalación, entrada al mundo, pausa, guardado y reapertura.
6. Capturar y revisar imágenes dentro del juego en Android real; el test automatizado no sustituye la inspección visual.

## Aceptación
No se debe marcar la fase como completa ni publicar APK final hasta que el generador regenere el catálogo/atlas de forma determinista, todos los tests pasen y el APK se instale y supere el recorrido de prueba en Android. Si falla una prueba, se corrige antes de avanzar; no se descarta el APK anterior funcional.
