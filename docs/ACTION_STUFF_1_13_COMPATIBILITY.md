# Action Stuff 1.13: estudio para sustituir recursos de Minefade

El objetivo NO es que Minefade importe el pack. El objetivo es adaptar sus recursos y sustituir el contenido interno del juego.

El estudio técnico completo, el inventario, los límites del motor, el plan de conversión y el análisis de entrada al mundo están en:
docs/ESTUDIO_MINEFADE_1_1_5_ACTION_STUFF_1_13.md

El registro de cambios exactos está en:
docs/CHANGELOG_MINEFADE_1_1_5_WORK.md

Estado al 2026-12-12:
- Se verificaron 20.569 miembros dentro de los contenedores del pack.
- Se contabilizaron 3.654 clips, 1.052 controladores de animación, 1.352 controladores de renderizado y 4.586 geometrías.
- Minefade tiene 36 archivos de assets y un atlas RGBA de 576 × 702 con 1.242 tiles.
- Se corrigió un regex doblemente escapado en la prueba de coordenadas de pausa.
- Se retiró la utilidad de lectura de contenedores del repositorio porque no es parte del producto deseado.
- La corrección todavía necesita pasar CI y la prueba Android real. No se declara resuelto el cierre al entrar al mundo ni existe APK nuevo validado en esta fase.

Siguiente trabajo: sustituir recursos reales de Minefade en la fase 2, comenzando por atlas y entidades; no construir un importador de packs.
