# YAMALS 1.0

YAMALS es el único sistema activo de mods de Minefade. Los paquetes se distribuyen como un único ZIP con extensión .mfmod y manifiesto manifest.json.

Consulta la especificación en YAMALS_1.0_SPEC.md. La puerta inicial de validación está en Rust (rust-core/src/mod_package.rs) y se expone a Android mediante NativeBridge.nativeValidateYamals. El importador aún no utiliza esa puerta en el flujo de instalación.

Estado: fundación de formato y validador en desarrollo; el importador Android y el runtime aún deben integrarse.
