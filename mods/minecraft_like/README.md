# Minefade Minecraft Like 1.0.0

Paquete de contenido **MFMod v3** para Minefade Android 2.4.6. Se instala como un único archivo `.mfmod3` desde MODS y queda desactivado inicialmente.

## Contenido
- 16 bloques voxel: variantes de granito, diorita, andesita, pizarra profunda, menas, mármol, ladrillos musgosos, losas, escaleras, paneles, rejas, farol y planta.
- 10 objetos: cobre, estaño, acero, espada, pico, cuatro piezas de armadura y farol.
- 10 recetas de horno y mesa de fabricación.
- 3 perfiles de bioma, 3 plantillas de estructura.
- Guía RML/RCSS accesible desde Pausa → Interfaces de mods.
- Texturas pixel-art RGBA 16×16 deterministas.

## Construcción
```bash
python3 mods/minecraft_like/generate_assets.py
python3 tools/mfmod3.py create mods/minecraft_like dist/Minefade_Minecraft_Like.mfmod3 --engine-min 2.4.0 --engine-max 2.4.99
python3 tools/mfmod3.py validate dist/Minefade_Minecraft_Like.mfmod3
```

## Límites conocidos
El paquete solo usa capacidades declarativas que reconoce MFMod v3. Las definiciones de bioma/estructura se registran en el motor; su aparición efectiva depende de los puntos de integración de generación del mundo presentes en la compilación concreta. No añade código nativo, scripts ni reemplaza las pantallas base. No se declara compatibilidad universal hasta importar el paquete y probar bloques, recetas, guardado y generación en Android físico.
