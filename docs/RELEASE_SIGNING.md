# Publicación Android firmada — Minefade 1.x

## Reglas que no se pueden romper

- `applicationId`: `com.minefade.nativeengine`.
- Aumentar `versionCode` en cada APK distribuida.
- Publicar solo `assembleRelease`, no `assembleDebug`.
- Usar una clave de firma persistente durante toda la línea de actualizaciones.
- Nunca subir el keystore ni sus contraseñas a Git, Issues, logs o artefactos públicos.
- Verificar el certificado SHA-256 de la firma y conservarlo como identidad de publicación.

## Secrets requeridos por el workflow

El pipeline de Minefade 1.x utiliza estos cuatro secretos de Actions:

1. `MINEFADE_RELEASE_KEYSTORE_BASE64`: contenido Base64 del archivo PKCS#12.
2. `MINEFADE_RELEASE_STORE_PASSWORD`: contraseña del almacén.
3. `MINEFADE_RELEASE_KEY_ALIAS`: alias de la clave.
4. `MINEFADE_RELEASE_KEY_PASSWORD`: contraseña de la clave.

Los secretos deben existir en el repositorio Minefade-1.0 antes de que pueda producirse el APK Release. Los valores no se pueden copiar automáticamente desde el repositorio anterior: GitHub no permite leer el valor de un secreto ya guardado. Si se dispone del mismo keystore que se utilizaba para firmar los APK de producción previos, se debe reutilizar; de lo contrario, el propietario debe crear una clave de publicación nueva y guardar una copia segura fuera de GitHub.

## Compatibilidad de actualización

El APK Minefade 1.0.0 build 782 que se usó como baseline está identificado como **debug**. Un APK Release firmado con una clave de producción diferente no se instalará como actualización encima de esa APK debug: Android rechazará el cambio de certificado. La primera APK Release establecerá una nueva identidad estable de publicación; todas las futuras APK Release podrán actualizarla sin desinstalar mientras mantengan applicationId y certificado.

No se afirmará compatibilidad de actualización con la build debug 782 salvo que se demuestre que se está usando exactamente el mismo certificado debug, lo cual no es el objetivo de esta publicación de producción.

## Verificación obligatoria

1. `apksigner verify --verbose --print-certs`.
2. Confirmar que no tiene `android:debuggable=true`.
3. Registrar SHA-256 del APK y SHA-256 del certificado.
4. Instalar la APK en un dispositivo limpio.
5. Instalar la siguiente versión sobre ella sin desinstalar.
6. Verificar inicio, mundo existente, guardado y reapertura.
