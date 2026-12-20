# Minefade 1.1.5 — diseño de controles táctiles y seguridad de mods

## Base y compatibilidad
- Repositorio: Minefade 1.0.
- Base de cambios: `release/1.1.5-user-requested-fixes`.
- Mantener la compatibilidad con mundos y paquetes instalados; no migrar ni borrar datos del jugador.
- Los controles que se muestran son un solo HUD por partida: RmlUi es la implementación normal y la vista Android solo se activa si el HUD nativo no puede cargarse. No se dibujan los dos a la vez.
- Mantener un solo esquema de movimiento: D-pad de cuatro direcciones, salto y agacharse. No reactivar el antiguo selector `control_mode`.

## Controles y posiciones
El jugador podrá abrir **Personalizar controles** desde el menú de pausa. El editor superpone seis zonas arrastrables:
1. Movimiento (incluye las cuatro flechas y agacharse).
2. Salto.
3. Barra rápida de nueve espacios.
4. Barra superior (chat, mapa, inventario, perspectiva y pausa).
5. Minimapa.
6. Indicadores de vida, hambre, nivel y experiencia.

Cada zona se almacena como dos coordenadas normalizadas (x,y) dentro del área útil de la pantalla. La misma disposición se guarda en preferencias Android y se entrega al motor nativo; RmlUi y la vista de recuperación usan esas mismas seis coordenadas. La configuración se conserva al girar la pantalla y al cerrar/reabrir el juego. El editor ofrece guardar, cancelar y restablecer valores predeterminados (incluida la disposición para mano izquierda).

Las dimensiones de las zonas son adaptables: la coordenada se normaliza respecto al espacio disponible después de descontar el tamaño de cada zona. El código limita los valores para que ningún grupo pueda quedar totalmente fuera de pantalla. Durante la edición el juego queda pausado y las zonas se presentan con etiquetas; los botones de la barra superior se arrastran como un grupo, no se separan de la fila.

## Unificación del HUD
- El documento RmlUi de recuperación que no llega a renderizarse se elimina; si el documento principal falla, el motor informa el error y Android activa el único HUD de recuperación.
- No se elimina el HUD Android de recuperación, porque es el único modo jugable cuando RmlUi no se inicializa.
- El HUD Android de recuperación no tiene preferencias de posición separadas: consume el mismo modelo de seis grupos.
- Ambas vistas disparan las acciones existentes del motor; no se duplica lógica de inventario, pausa, mapa o movimiento.

## Sistema de mods: refuerzo sin sustitución
- Conservar los importadores MFMod v1/v2/v3, la conversión a MFMod v1 canónico, los registros y las dependencias existentes.
- Antes de activar paquetes MFMod v3 en C++, revalidar la raíz instalada, el manifiesto, el conjunto exacto de archivos, los límites, las rutas, los enlaces simbólicos y el tamaño/hash SHA-256 de cada archivo. No confiar únicamente en que el paquete se validó al importarse.
- Rechazar silenciosamente no es aceptable: el motor debe indicar el ID del mod y la ruta/razón de integridad cuando un paquete activo está dañado.
- Mantener los límites existentes y el modelo data-only. No ejecutar JAR, DEX, SO, scripts, WASM ni código descargado.
- Añadir una prueba Rust con un paquete MFMod v3 instalado válido, luego alterar un archivo y comprobar que el verificador rechaza el árbol. Añadir una prueba nativa que garantice que el cargador no registra contenido alterado.

## Validación de aceptación
- [ ] El esquema de controles tiene solo seis grupos y un único modo D-pad.
- [ ] Cada grupo puede moverse en el editor y las coordenadas se persisten.
- [ ] RmlUi y Android de recuperación usan los mismos valores guardados.
- [ ] No hay un HUD seguro RmlUi dibujable en paralelo al overlay Android de recuperación.
- [ ] MFMod v3 instalado se vuelve a verificar antes de registrar contenido.
- [ ] Las pruebas Python, Rust y C++ pasan.
- [ ] GitHub Actions genera un APK 1.1.5 de validación y un ZIP de artefactos que lo contiene.
- [ ] El emulador entra al mundo y supera las pruebas de estabilidad disponibles.
- [ ] El ZIP descargado se inspecciona y se confirma que contiene el APK actualizado.
