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
