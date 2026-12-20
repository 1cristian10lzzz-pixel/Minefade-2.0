# 1.0.4 — seguimiento de funciones y ampliación de mods

Base de auditoría: `d0d48c6daf28eb83eddfbc59a0d4facee765f4fc`  
Corrección de prueba: `b15050ae66c530e1e05d5a4a87cc520ddaeb6880`

## Estado comprobado en el código

### Minimapa

La rama 1.0.4 **sí contiene los controles básicos** en Ajustes rápidos y las acciones conectadas al motor:
- Mostrar/ocultar.
- Alternar cuadrado/circular.
- Mover por cuatro posiciones (esquinas).
- El minimapa usa una muestra de terreno del mundo actual.

La limitación detectada: las variables de visibilidad, forma y posición son estado en memoria del motor. Se inicializan al valor por defecto al iniciar el mundo; no se encontró una persistencia estable de estas tres preferencias entre sesiones. También hay que verificar el comportamiento en el HUD Android de respaldo, no solo en RmlUi. Por eso se considera implementación parcial, no una función totalmente cerrada.

### Entorno

Ya existe un ciclo de tiempo en `EnvironmentSystem`:
- `environment_.Update(...)` avanza el tiempo.
- `SunDirection()` modifica la dirección de iluminación.
- `Daylight()` controla la iluminación diurna/nocturna.
- `SkyColor()` cambia el color de cielo y niebla.
- La lluvia actual es una opción visual `rainEnabled_` con partículas geométricas locales.

Pendiente para completar el entorno:
- Representación visible del disco solar y lunar, con órbitas y fases.
- Nubes con movimiento, capas y densidad variable.
- Estado meteorológico persistente por mundo (despejado, nublado, lluvia, tormenta).
- Tormentas con truenos y rayos visuales; rayos con impacto en el mundo y límites de frecuencia.
- Transición suave de lluvia, niebla y luz según el clima y la hora.
- Sincronización de hora/clima en LAN y guardado compatible con mundos anteriores.

### Carga

La pantalla actual usa un spinner indeterminado y texto de preparación. No representa progreso real de carga. Para cumplir la petición hay que emitir fases desde las tareas reales:
1. Abrir metadatos/guardado.
2. Resolver mods y validar dependencias.
3. Cargar recursos y atlas.
4. Preparar terreno/chunk inicial.
5. Inicializar renderer y HUD.
6. Conectar LAN / esperar sincronización, cuando corresponda.

El porcentaje solo debe avanzar al terminar cada tarea real. No se debe animar un 0–100 ficticio. Las fases largas deben exponer subprogreso (por ejemplo, chunks generados / chunks requeridos). Debe incluir cancelación segura donde sea posible y timeout con diagnóstico.

### Pantalla inicial

La clase `MinefadeHomeScreen` ya usa el título visible `Minefade` sin número de versión. La versión y metadatos de compilación no deben volver a mostrarse en el encabezado. Se conserva la versión en la pantalla de información/diagnóstico y en los metadatos del APK.

## Ampliación segura del sistema de mods existente

No se crea un segundo cargador. Se amplía el contrato actual MFMod y los registros existentes, manteniendo los paquetes ya publicados.

### Capacidades de contenido a completar y añadir

- Bloques: formas, colisión, transparencia, emisión de luz, resistencia, herramienta, drops, sonidos y estados de conexión.
- Objetos: icono, stack, durabilidad, daño, armadura, comida, herramienta, proyectiles declarativos y propiedades de uso.
- Recetas: shaped/shapeless, estaciones, combustible, smelting y recetas de mods.
- Texturas/modelos/sonidos: atlas, modelos declarativos, animaciones de entidades, partículas y audio con límites de memoria.
- Biomas/terreno: clima, temperatura, humedad, superficie/subsuelo, vegetación, distribución de estructuras y listas de spawn.
- Entidades: atributos acotados, comportamiento por estados declarativos, drops, sonidos, animaciones y spawn.
- Estructuras: plantillas con rotación, espejo, reglas de colocación, bioma y frecuencia.
- UI: pantallas RmlUi aisladas, widgets permitidos, estilos y acciones declarativas limitadas.
- Gameplay: eventos declarativos con condiciones y acciones permitidas (bloque colocado/roto, objeto usado, entidad creada/derrotada, jugador entra en bioma, temporizadores); no código arbitrario.
- Compatibilidad: etiquetas/tags, API versionada, dependencias opcionales, conflictos declarados y orden de carga determinista.
- Herramientas: plantillas, validador previo, previsualización, logs por mod y exportación de paquete.

### Seguridad y estabilidad

- Mantener prohibida la ejecución de JAR/DEX, scripts arbitrarios, bibliotecas nativas descargadas y llamadas JNI desde mods.
- Aplicar presupuestos por paquete para cantidad de archivos, bytes descomprimidos, texturas, modelos, sonidos, entidades y tiempo de preparación.
- Resolver todos los conflictos antes de publicar los registros al motor.
- Registrar para cada mundo el ID, versión y hash de los mods activos.
- Si falta un mod requerido, abrir en modo protegido y avisar; no sustituir bloques/objetos desconocidos por aire ni sobrescribir datos del mundo.
- Instalar y activar mediante staging + validación + commit atómico; revertir si falla.
- Añadir pruebas de integración que importen, activen, carguen, usen, guarden y reabran cada capacidad.

## Prioridades de ejecución

1. Contrato único de validación entre Android, Rust y C++ sin retirar formatos antiguos.
2. Diagnósticos de importación/activación con código, archivo, campo y solución sugerida.
3. Pruebas end-to-end reales por capacidad de mod.
4. Manifiesto de dependencias por mundo y modo protegido ante contenido ausente.
5. Presupuestos, caché, carga asíncrona y publicación atómica para evitar pausas y conflictos.

Después:
6. Completar persistencia del minimapa y HUD de respaldo.
7. Progreso de carga basado en fases reales del motor y del multijugador.
8. Sol, luna, nubes y sistema meteorológico completo.
9. Ampliar MFMod gradualmente con pruebas de compatibilidad.

## CI — fallo y reparación

El workflow falló en el test Python `test_emulator_smoke_captures_diagnostics_and_allows_slow_startup`, no en la compilación del motor. La prueba seguía exigiendo las expresiones regex del antiguo shell, pero el workflow ya se había cambiado a un parser Python. Se actualizó la prueba para comprobar el contrato nuevo (lectura de actividad, identificador MainActivity, logcat y artefactos). El test debe volver a ejecutarse en GitHub Actions antes de considerar la corrección validada.

## Criterios para APK

No publicar APK hasta:
- Python, Rust y C++ tests en verde.
- Release ARM64 y ARM32 compilada y firmada con certificado de producción esperado.
- Smoke test Android con actividad reanudada durante la ventana de estabilidad y sin fatal/ANR.
- Verificación de applicationId, versionCode, versionName y hashes.
- Comparación de assets, IDs, formato de guardados y mundos previos.
- Pruebas de minimapa, clima, carga y mods en emulador/dispositivo. La prueba de emulador no sustituye la prueba física.
