#include "minefade_core.h"

#include <jni.h>
#include <algorithm>
#include <cstdint>
#include <string>
#include <new>
#include <vector>

namespace {
constexpr std::size_t kMaxPackageBytes = 128u * 1024u * 1024u;
constexpr std::size_t kErrorCapacity = 512u;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeValidateModPackage(
        JNIEnv* env, jclass, jbyteArray package_bytes) {
    if (package_bytes == nullptr) {
        return env->NewStringUTF("No se recibió ningún paquete MFMod.");
    }

    const jsize java_length = env->GetArrayLength(package_bytes);
    if (java_length <= 0 || static_cast<std::size_t>(java_length) > kMaxPackageBytes) {
        return env->NewStringUTF("El paquete está vacío o supera el límite de 128 MiB.");
    }

    try {
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(java_length));
        env->GetByteArrayRegion(package_bytes, 0, java_length,
                                reinterpret_cast<jbyte*>(bytes.data()));
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            return env->NewStringUTF("No se pudieron leer los bytes del paquete desde Android.");
        }

        std::vector<std::uint8_t> error(kErrorCapacity, 0);
        const std::uint32_t result = minefade_mod_validate_v1(
                bytes.data(), bytes.size(), error.data(), error.size());
        if (result == 0) {
            return env->NewStringUTF("");
        }
        if (result == 2) {
            return env->NewStringUTF("Argumentos no válidos al validar MFMod v1.");
        }
        const auto terminator = std::find(error.begin(), error.end(), 0);
        const std::string message(error.begin(), terminator);
        return env->NewStringUTF(message.empty()
                ? "El paquete no cumple el formato MFMod v1."
                : message.c_str());
    } catch (const std::bad_alloc&) {
        return env->NewStringUTF("Memoria insuficiente para validar el paquete.");
    } catch (...) {
        return env->NewStringUTF("Error inesperado al validar el paquete MFMod.");
    }
}



extern "C" JNIEXPORT jstring JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeValidateModContent(
        JNIEnv* env, jclass, jstring mod_id, jbyteArray content_json) {
    if (mod_id == nullptr || content_json == nullptr)
        return env->NewStringUTF("Faltan el namespace o las definiciones del mod.");
    const jsize id_length = env->GetStringUTFLength(mod_id);
    const jsize input_length = env->GetArrayLength(content_json);
    constexpr jsize kMaxInput = 4 * 1024 * 1024;
    constexpr std::size_t kOutputCapacity = 4096u;
    if (id_length <= 0 || id_length > 64 || input_length <= 0 || input_length > kMaxInput)
        return env->NewStringUTF("Namespace o tamaño de definiciones fuera del límite.");
    const char* id_chars = env->GetStringUTFChars(mod_id, nullptr);
    if (id_chars == nullptr) return env->NewStringUTF("No se pudo leer el namespace.");
    try {
        std::vector<std::uint8_t> input(static_cast<std::size_t>(input_length));
        std::vector<std::uint8_t> output(kOutputCapacity, 0);
        env->GetByteArrayRegion(content_json, 0, input_length,
                                reinterpret_cast<jbyte*>(input.data()));
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            env->ReleaseStringUTFChars(mod_id, id_chars);
            return env->NewStringUTF("No se pudieron leer las definiciones.");
        }
        const std::uint32_t status = minefade_mod_validate_content_v1(
            reinterpret_cast<const std::uint8_t*>(id_chars),
            static_cast<std::size_t>(id_length), input.data(), input.size(),
            output.data(), output.size());
        env->ReleaseStringUTFChars(mod_id, id_chars);
        if (status == 0) return env->NewStringUTF("");
        if (status == 2) return env->NewStringUTF("Argumentos inválidos al validar el contenido.");
        if (status == 3) return env->NewStringUTF("El informe de validación supera el límite.");
        return env->NewStringUTF(reinterpret_cast<const char*>(output.data()));
    } catch (const std::bad_alloc&) {
        env->ReleaseStringUTFChars(mod_id, id_chars);
        return env->NewStringUTF("Memoria insuficiente para validar el contenido.");
    } catch (...) {
        env->ReleaseStringUTFChars(mod_id, id_chars);
        return env->NewStringUTF("Error inesperado al validar el contenido.");
    }
}


extern "C" JNIEXPORT jstring JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeResolveModLoadOrder(
        JNIEnv* env, jclass, jbyteArray descriptors_json) {
    if (descriptors_json == nullptr) {
        return env->NewStringUTF("No se recibió la lista de dependencias.");
    }
    const jsize length = env->GetArrayLength(descriptors_json);
    constexpr jsize kMaxInput = 1024 * 1024;
    constexpr std::size_t kOutputCapacity = 64u * 1024u;
    if (length <= 0 || length > kMaxInput) {
        return env->NewStringUTF("La lista de dependencias está vacía o supera 1 MiB.");
    }
    try {
        std::vector<std::uint8_t> input(static_cast<std::size_t>(length));
        env->GetByteArrayRegion(descriptors_json, 0, length,
                                reinterpret_cast<jbyte*>(input.data()));
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            return env->NewStringUTF("No se pudo leer la lista de dependencias.");
        }
        std::vector<std::uint8_t> output(kOutputCapacity, 0);
        const std::uint32_t result = minefade_mod_resolve_v1(
                input.data(), input.size(), output.data(), output.size());
        if (result == 0) {
            return env->NewStringUTF(reinterpret_cast<const char*>(output.data()));
        }
        if (result == 3) {
            return env->NewStringUTF("La lista resuelta supera el límite de salida.");
        }
        const auto terminator = std::find(output.begin(), output.end(), 0);
        const std::string message(output.begin(), terminator);
        return env->NewStringUTF(message.empty()
                ? "No se pudieron resolver las dependencias MFMod v1."
                : message.c_str());
    } catch (const std::bad_alloc&) {
        return env->NewStringUTF("Memoria insuficiente para resolver dependencias.");
    } catch (...) {
        return env->NewStringUTF("Error inesperado al resolver dependencias MFMod.");
    }
}


extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeModDependsOn(
        JNIEnv* env, jclass, jbyteArray descriptors_json,
        jstring candidate_id, jstring dependency_id) {
    if (descriptors_json == nullptr || candidate_id == nullptr || dependency_id == nullptr) {
        return JNI_FALSE;
    }
    const jsize input_length = env->GetArrayLength(descriptors_json);
    const jsize candidate_length = env->GetStringUTFLength(candidate_id);
    const jsize dependency_length = env->GetStringUTFLength(dependency_id);
    constexpr jsize kMaxInput = 1024 * 1024;
    if (input_length <= 0 || input_length > kMaxInput ||
        candidate_length <= 0 || candidate_length > 64 ||
        dependency_length <= 0 || dependency_length > 64) return JNI_FALSE;

    const char* candidate_chars = env->GetStringUTFChars(candidate_id, nullptr);
    if (candidate_chars == nullptr) return JNI_FALSE;
    const char* dependency_chars = env->GetStringUTFChars(dependency_id, nullptr);
    if (dependency_chars == nullptr) {
        env->ReleaseStringUTFChars(candidate_id, candidate_chars);
        return JNI_FALSE;
    }

    jboolean result = JNI_FALSE;
    try {
        std::vector<std::uint8_t> input(static_cast<std::size_t>(input_length));
        env->GetByteArrayRegion(descriptors_json, 0, input_length,
                                reinterpret_cast<jbyte*>(input.data()));
        if (!env->ExceptionCheck()) {
            const std::uint8_t resolved = minefade_mod_has_dependency_v1(
                    input.data(), input.size(),
                    reinterpret_cast<const std::uint8_t*>(candidate_chars),
                    static_cast<std::size_t>(candidate_length),
                    reinterpret_cast<const std::uint8_t*>(dependency_chars),
                    static_cast<std::size_t>(dependency_length));
            result = resolved != 0 ? JNI_TRUE : JNI_FALSE;
        } else {
            env->ExceptionClear();
        }
    } catch (...) {
        if (env->ExceptionCheck()) env->ExceptionClear();
        result = JNI_FALSE;
    }

    env->ReleaseStringUTFChars(candidate_id, candidate_chars);
    env->ReleaseStringUTFChars(dependency_id, dependency_chars);
    return result;
}


extern "C" JNIEXPORT jstring JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeInstallModPackage(
        JNIEnv* env, jclass, jbyteArray package_bytes, jstring mods_root) {
    if (package_bytes == nullptr || mods_root == nullptr)
        return env->NewStringUTF("Falta el paquete o la carpeta de mods.");
    const jsize package_length = env->GetArrayLength(package_bytes);
    const jsize root_length = env->GetStringUTFLength(mods_root);
    if (package_length <= 0 || static_cast<std::size_t>(package_length) > kMaxPackageBytes ||
        root_length <= 0 || root_length > 4096)
        return env->NewStringUTF("Paquete o ruta de instalación fuera de los límites.");
    const char* root_chars = env->GetStringUTFChars(mods_root, nullptr);
    if (root_chars == nullptr) return env->NewStringUTF("No se pudo leer la carpeta de mods.");
    try {
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(package_length));
        std::vector<std::uint8_t> error(kErrorCapacity, 0);
        env->GetByteArrayRegion(package_bytes, 0, package_length,
                                reinterpret_cast<jbyte*>(bytes.data()));
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            env->ReleaseStringUTFChars(mods_root, root_chars);
            return env->NewStringUTF("No se pudo leer el paquete desde Android.");
        }
        const std::uint32_t status = minefade_mod_install_v1(
            bytes.data(), bytes.size(),
            reinterpret_cast<const std::uint8_t*>(root_chars),
            static_cast<std::size_t>(root_length), error.data(), error.size());
        env->ReleaseStringUTFChars(mods_root, root_chars);
        if (status == 0) return env->NewStringUTF("");
        if (status == 2) return env->NewStringUTF("Argumentos inválidos para instalar MFMod v1.");
        const auto end = std::find(error.begin(), error.end(), 0);
        const std::string message(error.begin(), end);
        return env->NewStringUTF(message.empty()
            ? "No se pudo instalar el paquete MFMod v1." : message.c_str());
    } catch (const std::bad_alloc&) {
        env->ReleaseStringUTFChars(mods_root, root_chars);
        return env->NewStringUTF("Memoria insuficiente al instalar el mod.");
    } catch (...) {
        env->ReleaseStringUTFChars(mods_root, root_chars);
        return env->NewStringUTF("Error inesperado al instalar MFMod v1.");
    }
}
