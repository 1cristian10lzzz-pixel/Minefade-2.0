# Fronteras Salvajes 1.0.0

Paquete de contenido MFMod3 para **Minefade 2.4.6** (compatible con 2.4.6–2.4.99). No modifica el motor ni sustituye el APK: se importa como mod independiente.

## Contenido

- 14 bloques nuevos: basalto y césped cenicientos, menas de cobalto/prisma/escarcha, bloques metálicos y cristalinos, ladrillos y pilares rúnicos, farol y hongo luminoso.
- 14 objetos: recursos, lingotes, núcleo de reliquia, espada, pico, hacha y cuatro piezas de armadura de cobalto.
- 18 recetas, incluyendo fundición, equipo, bloques y farol.
- 2 biomas climáticos: Altiplanos cenicientos y Páramos glaciares.
- 2 estructuras deterministas: una vía antigua en ruinas y un obelisco glacial.
- 1 criatura pasiva: polilla prismática, modelo MAES compacto de 6 huesos, 7 cubos y 3 estados de animación.
- Pantalla RML de guía en español.

## Límites respetados

El formato MFMod3 actual es declarativo y no ejecuta scripts, JAR/DEX ni bibliotecas nativas. Por eso el paquete no intenta añadir shaders, eventos arbitrarios, IA programable, nuevos sonidos ni acciones de objetos que el motor todavía no expone.

- Los biomas personalizados cambian superficie y relleno según temperatura/humedad; no definen todavía vegetación ni distribución de minerales propia.
- Las estructuras aparecen en chunks generados con el mod activo; no se insertan retroactivamente en zonas ya generadas.
- El runtime actual coloca las dos polillas al iniciar el mundo; no hay reglas de aparición por bioma ni tablas de botín personalizadas para esta entidad.
- La armadura añade protección y durabilidad; el formato actual no proporciona un modelo 3D personalizado para estas piezas.
- La guía es estática y usa las acciones seguras de la interfaz. No ejecuta lógica externa.
- Para ver todos los biomas y ruinas desde el principio, crea un mundo nuevo. En mundos existentes, solo los chunks aún no generados pueden recibir generación del mod.

## Rendimiento y recursos

Las texturas de bloques/objetos usan RGBA 16×16 (1024 bytes cada una). La polilla usa un modelo de 2.5 KB, 6 huesos, 7 cubos y 15 keyframes; el paquete mantiene solo dos instancias iniciales de esa criatura. La generación de estructuras usa una tirada determinista por chunk y no añade bucles de actualización por frame.

Estas decisiones siguen las recomendaciones de Android para reducir tamaño de recursos, limitar capas/texturas y mantener cargas sostenibles en móviles. La validación del paquete no sustituye una prueba visual en el ZTE A7050/Mali: esa comprobación física sigue pendiente.

## Instalación

1. Abre Minefade y entra en **Mods**.
2. Selecciona **Importar** y elige el archivo Fronteras_Salvajes_1.0.0.mfmod3.
3. Activa **Fronteras Salvajes** en el gestor de mods.
4. Crea un mundo nuevo o vuelve a cargar el mundo para que el motor reconstruya los registros.

El paquete se instala desactivado por seguridad. No requiere conexión a Internet después de descargarlo.

## Reproducibilidad

El generador tools/build_fronteras_salvajes.py crea el paquete. tools/mfmod3.py validate comprueba el contrato MFMod3 del repositorio y tests/test_fronteras_salvajes_mod.py comprueba referencias, hashes y la estructura binaria MAES.

## Referencias de diseño

- [Minecraft Bedrock Creator Documentation](https://learn.microsoft.com/en-us/minecraft/creator): referencia de organización declarativa de bloques, objetos, recetas, entidades, geometría y animación. El paquete usa el esquema propio de Minefade, no el de Bedrock.
- [Android game optimization](https://developer.android.com/games/optimize): carga de recursos, hilos, límites de texturas/capas, memoria y estabilidad de frames.
- [Android Thermal API](https://developer.android.com/games/optimize/adpf/thermal) y [ADPF](https://developer.android.com/games/optimize/adpf): mantener cargas sostenibles cuando el dispositivo se calienta.
