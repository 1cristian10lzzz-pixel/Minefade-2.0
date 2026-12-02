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
