# Minefade Shader Profile v1

El formato `*.mfshader` v1 es un perfil de ajustes para el shader OpenGL ES integrado de Minefade. No ejecuta código, no carga bibliotecas ni scripts y no reemplaza directamente los programas nativos.

Ejemplo:

```ini
format=1
id=minefade_vibrant
name=Minefade Vibrante
version=1.0
water.waves=true
lava.animation=true
leaves.wind=true
leaves.strength=0.04
```

Claves permitidas: `water.waves`, `lava.animation`, `leaves.wind` y `leaves.strength` (0.00–0.12). El manifiesto requiere `format`, `id`, `name` y `version`. Los archivos están limitados a 64 KiB y 128 líneas.

En v1, el perfil modifica parámetros y efectos del shader integrado: ondas de agua, animación de lava y viento de hojas. Los paquetes que sustituyan programas GLSL completos, materiales y texturas quedan fuera de v1; se incorporarán cuando exista validación de uniforms, versión GLES y recuperación segura por GPU.


## Fase 4 — primer incremento: color lineal y tone mapping

El renderer GLES 3.0 mantiene un solo programa principal y su fallback. Ambos convierten las texturas RGBA8 almacenadas como sRGB a luz lineal antes de aplicar iluminación, realizan la mezcla de niebla en lineal, aplican exposición limitada (0.65–1.50) y permiten tone mapping none/Reinhard/ACES, para finalmente codificar a sRGB. No se cambia el formato de almacenamiento de los atlas ni se activa GL_FRAMEBUFFER_SRGB; la conversión se realiza de manera explícita en el shader para que sea compatible con el camino GLES 3.0 y el fallback.

Los perfiles de datos .mfshader v1 aceptan ahora de forma retrocompatible las claves opcionales `lighting.exposure` y `lighting.tone_mapping`. Los perfiles v1 antiguos conservan valores predeterminados (exposición 1.0 y ACES). No se permite GLSL personalizado. La compilación/ejecución real en distintos controladores GLES y la calibración visual por dispositivo siguen siendo pruebas pendientes.
