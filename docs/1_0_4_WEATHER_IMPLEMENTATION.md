# Entorno atmosférico de Minefade 1.0.4

El sistema atmosférico añade objetos celestes, nubosidad animada y estados meteorológicos deterministas de bajo coste.

- Sol y luna: geometría billboard orientada a cámara, ligada al ciclo temporal ya existente.
- Nubes: bancos en capas que se desplazan suavemente y aumentan su densidad con la cobertura.
- Clima: despejado, nublado, lluvia y tormenta; las transiciones usan un generador propio para no alterar la generación del terreno ni las entidades.
- Tormenta: rayos visuales temporales y destello ambiental. La lluvia manual existente sigue funcionando como opción de depuración/usuario.
- Rendimiento: número de nubes reducido en calidad baja; no se crean texturas nuevas ni recursos GL por frame. La geometría se incorpora al buffer de entidades existente.

La implementación es una primera integración visual. El impacto de rayos sobre bloques/entidades, audio de trueno, persistencia meteorológica por mundo y sincronización LAN quedan como pasos posteriores y no se declaran implementados.
