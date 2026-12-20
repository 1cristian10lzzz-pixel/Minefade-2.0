# Minefade Frontier Demo

Fuente de demostración para MFMod v1. Requiere Minefade 1.1.5 y API 1.

Construir desde la raíz del repositorio:

```sh
python3 tools/mfmod.py build examples/frontier_demo --output dist/minefade_frontier_demo.mfmod
python3 tools/mfmod.py validate dist/minefade_frontier_demo.mfmod
```

Incluye la mena de cristal, fragmentos, cristal pulido, receta y un evento `block.break` seguro. Las texturas usan RGBA 16×16 (1024 bytes). No ejecuta scripts ni shaders del mod.
