#include "engine/Engine.h"
#include "minefade_core.h"

#include <jni.h>
#include <android/log.h>

#include <string>
#include <vector>
#include <cstdint>
#include <exception>
#include <new>
#include <atomic>

namespace {
constexpr const char* kTag = "MinefadeNativeJNI";
std::atomic_bool gEngineFailure{false};
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeInit(JNIEnv* env, jclass, jfloat density,
                                                           jbyteArray atlas, jint width, jint height,
                                                           jbyteArray sheepModel,
                                                           jbyteArray sheepTexture) {
    auto& engine = minefade::GetEngine();
    if (atlas == nullptr || width <= 0 || height <= 0) {
        engine.SetLastInitError("El atlas de bloques llegó vacío o con dimensiones no válidas desde Android.");
        return JNI_FALSE;
    }
    const jsize length = env->GetArrayLength(atlas);
    if (length <= 0) {
        engine.SetLastInitError("Android entregó un atlas de bloques de cero bytes.");
        return JNI_FALSE;
    }
    gEngineFailure.store(false, std::memory_order_release);
    try {
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(length));
        env->GetByteArrayRegion(atlas, 0, length, reinterpret_cast<jbyte*>(pixels.data()));
        if (env->ExceptionCheck()) {
            env->ExceptionDescribe();
            env->ExceptionClear();
            engine.SetLastInitError("JNI no pudo copiar los píxeles del atlas desde la memoria Java.");
            engine.Shutdown();
            return JNI_FALSE;
        }
        std::vector<std::uint8_t> sheepModelBytes;
        if (sheepModel != nullptr) {
            const jsize modelLength = env->GetArrayLength(sheepModel);
            if (modelLength > 0 && modelLength <= 8 * 1024 * 1024) {
                sheepModelBytes.resize(static_cast<std::size_t>(modelLength));
                env->GetByteArrayRegion(sheepModel, 0, modelLength,
                    reinterpret_cast<jbyte*>(sheepModelBytes.data()));
                if (env->ExceptionCheck()) {
                    env->ExceptionDescribe();
                    env->ExceptionClear();
                    sheepModelBytes.clear();
                    __android_log_print(ANDROID_LOG_WARN, kTag,
                        "Optional MAES sheep model could not be copied; legacy model remains active");
                }
            } else if (modelLength > 8 * 1024 * 1024) {
                __android_log_print(ANDROID_LOG_WARN, kTag,
                    "Optional MAES sheep model exceeds 8 MiB; legacy model remains active");
            }
        }
        std::vector<std::uint8_t> sheepTextureBytes;
        if (sheepTexture != nullptr) {
            const jsize textureLength = env->GetArrayLength(sheepTexture);
            constexpr jsize expectedTextureBytes = 64 * 32 * 4;
            if (textureLength == expectedTextureBytes) {
                sheepTextureBytes.resize(static_cast<std::size_t>(textureLength));
                env->GetByteArrayRegion(sheepTexture, 0, textureLength,
                    reinterpret_cast<jbyte*>(sheepTextureBytes.data()));
                if (env->ExceptionCheck()) {
                    env->ExceptionDescribe();
                    env->ExceptionClear();
                    sheepTextureBytes.clear();
                    __android_log_print(ANDROID_LOG_WARN, kTag,
                        "Optional MAES sheep texture could not be copied; baked face colours remain active");
                }
            } else if (textureLength != 0) {
                __android_log_print(ANDROID_LOG_WARN, kTag,
                    "Optional MAES sheep texture has invalid byte count: %d", textureLength);
            }
        }
        const bool result = engine.Initialise(static_cast<float>(density), pixels.data(), pixels.size(),
                                               static_cast<int>(width), static_cast<int>(height),
                                               sheepModelBytes.empty() ? nullptr : sheepModelBytes.data(),
                                               sheepModelBytes.size(),
                                               sheepTextureBytes.empty() ? nullptr : sheepTextureBytes.data(),
                                               sheepTextureBytes.size());
        __android_log_print(result ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, kTag,
                            "Engine initialisation %s", result ? "succeeded" : "failed");
        return result ? JNI_TRUE : JNI_FALSE;
    } catch (const std::bad_alloc&) {
        engine.SetLastInitError("Memoria de CPU insuficiente para preparar el mundo. Se puede reintentar con carga gráfica reducida.");
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Engine initialisation failed: CPU memory exhausted");
    } catch (const std::exception& error) {
        const std::string detail = std::string("Excepción C++ durante el arranque: ") + error.what();
        engine.SetLastInitError(detail);
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Engine initialisation threw: %s", error.what());
    } catch (...) {
        engine.SetLastInitError("Excepción C++ desconocida durante el arranque del motor.");
        __android_log_print(ANDROID_LOG_ERROR, kTag,
                            "Engine initialisation threw an unknown native exception");
    }
    // Never allow a C++ exception to cross the JNI boundary or leave a half-built
    // GL world around for the Retry button to inherit.
    engine.Shutdown();
    return JNI_FALSE;
}


extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeRestoreGlContext(
        JNIEnv* env, jclass, jfloat density, jbyteArray atlas,
        jint width, jint height, jbyteArray sheepTexture) {
    auto& engine = minefade::GetEngine();
    if (atlas == nullptr || width <= 0 || height <= 0) {
        engine.SetLastInitError("Android no entregó un atlas válido para restaurar OpenGL.");
        return JNI_FALSE;
    }
    try {
        const jsize length = env->GetArrayLength(atlas);
        if (length <= 0) {
            engine.SetLastInitError("El atlas recibido para restaurar OpenGL está vacío.");
            return JNI_FALSE;
        }
        std::vector<std::uint8_t> pixels(static_cast<std::size_t>(length));
        env->GetByteArrayRegion(atlas, 0, length,
            reinterpret_cast<jbyte*>(pixels.data()));
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            engine.SetLastInitError("JNI no pudo copiar el atlas al restaurar OpenGL.");
            return JNI_FALSE;
        }
        std::vector<std::uint8_t> sheepTextureBytes;
        if (sheepTexture != nullptr) {
            const jsize textureLength = env->GetArrayLength(sheepTexture);
            constexpr jsize expected = 64 * 32 * 4;
            if (textureLength == expected) {
                sheepTextureBytes.resize(static_cast<std::size_t>(textureLength));
                env->GetByteArrayRegion(sheepTexture, 0, textureLength,
                    reinterpret_cast<jbyte*>(sheepTextureBytes.data()));
                if (env->ExceptionCheck()) {
                    env->ExceptionClear();
                    sheepTextureBytes.clear();
                }
            }
        }
        const bool restored = engine.RestoreGlContext(
            static_cast<float>(density), pixels.data(), pixels.size(),
            static_cast<int>(width), static_cast<int>(height),
            sheepTextureBytes.empty() ? nullptr : sheepTextureBytes.data(),
            sheepTextureBytes.size());
        __android_log_print(restored ? ANDROID_LOG_INFO : ANDROID_LOG_ERROR, kTag,
            "OpenGL context restore %s", restored ? "succeeded" : "failed");
        return restored ? JNI_TRUE : JNI_FALSE;
    } catch (const std::bad_alloc&) {
        engine.SetLastInitError("No hay memoria suficiente para restaurar los recursos gráficos.");
    } catch (const std::exception& error) {
        engine.SetLastInitError(std::string("Excepción al restaurar OpenGL: ") + error.what());
    } catch (...) {
        engine.SetLastInitError("Error desconocido al restaurar el contexto OpenGL.");
    }
    return JNI_FALSE;
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeGetLastInitError(JNIEnv* env, jclass) {
    const std::string message = minefade::GetEngine().LastInitError();
    return env->NewStringUTF(message.c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeIsUiReady(JNIEnv*, jclass) {
    return minefade::GetEngine().IsUiReady() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeFallbackAction(JNIEnv*, jclass,
                                                                   jint action, jboolean pressed) {
    minefade::GetEngine().FallbackAction(static_cast<int>(action), pressed == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeResize(JNIEnv*, jclass, jint width, jint height) {
    minefade::GetEngine().Resize(static_cast<int>(width), static_cast<int>(height));
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeRender(JNIEnv*, jclass) {
    if (gEngineFailure.load(std::memory_order_acquire)) return;
    auto& engine = minefade::GetEngine();
    try {
        engine.Render();
    } catch (const std::exception& error) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Render failed: %s", error.what());
        gEngineFailure.store(true, std::memory_order_release);
        engine.Shutdown();
    } catch (...) {
        __android_log_print(ANDROID_LOG_ERROR, kTag, "Render failed with an unknown native exception");
        gEngineFailure.store(true, std::memory_order_release);
        engine.Shutdown();
    }
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeConsumeEngineFailure(JNIEnv*, jclass) {
    return gEngineFailure.exchange(false, std::memory_order_acq_rel) ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeConsumeChatRequest(JNIEnv*, jclass) {
    return minefade::GetEngine().ConsumeChatRequest() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeTouch(JNIEnv*, jclass, jint action, jint pointerId,
                                                         jfloat x, jfloat y) {
    minefade::GetEngine().Touch(static_cast<int>(action), static_cast<int>(pointerId),
                                static_cast<float>(x), static_cast<float>(y));
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativePause(JNIEnv*, jclass) {
    return minefade::GetEngine().Pause() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeResume(JNIEnv*, jclass) {
    minefade::GetEngine().Resume();
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetPlayerIdentity(JNIEnv* env, jclass, jstring identity) {
    if (identity == nullptr) return;
    const char* chars = env->GetStringUTFChars(identity, nullptr);
    if (chars == nullptr) return;
    minefade::GetEngine().SetPlayerIdentity(chars);
    env->ReleaseStringUTFChars(identity, chars);
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeCanModifyBlockForIdentity(
        JNIEnv* env, jclass, jstring identity, jint x, jint z) {
    if (identity == nullptr) return JNI_FALSE;
    const char* chars = env->GetStringUTFChars(identity, nullptr);
    if (chars == nullptr) return JNI_FALSE;
    const bool allowed = minefade::GetEngine().CanRemoteModifyBlockForIdentity(chars,
        static_cast<int>(x), static_cast<int>(z));
    env->ReleaseStringUTFChars(identity, chars);
    return allowed ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetStoragePath(JNIEnv* env, jclass, jstring path) {
    if (path == nullptr) return;
    const char* chars = env->GetStringUTFChars(path, nullptr);
    if (chars == nullptr) return;
    minefade::GetEngine().SetStoragePath(chars);
    env->ReleaseStringUTFChars(path, chars);
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetWorldOptions(
        JNIEnv*, jclass, jint gameMode, jboolean allowCheats, jboolean starterChest, jlong seed,
        jboolean flatWorld, jint difficulty, jboolean generateStructures) {
    minefade::GetEngine().SetWorldOptions(static_cast<int>(gameMode),
        allowCheats == JNI_TRUE, starterChest == JNI_TRUE, static_cast<std::uint32_t>(seed),
        flatWorld == JNI_TRUE, static_cast<int>(difficulty), generateStructures == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetModsDirectory(JNIEnv* env, jclass, jstring path) {
    if (path == nullptr) return;
    const char* chars = env->GetStringUTFChars(path, nullptr);
    if (chars == nullptr) return;
    minefade::GetEngine().SetModsDirectory(chars);
    env->ReleaseStringUTFChars(path, chars);
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeGetQuickbarSnapshot(JNIEnv* env, jclass) {
    const std::string snapshot = minefade::GetEngine().QuickbarSnapshot();
    return env->NewStringUTF(snapshot.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeGetProgressionSnapshot(JNIEnv* env, jclass) {
    const std::string snapshot = minefade::GetEngine().ProgressionSnapshot();
    return env->NewStringUTF(snapshot.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeGetInventorySnapshot(JNIEnv* env, jclass) {
    const std::string snapshot = minefade::GetEngine().InventorySnapshot();
    return env->NewStringUTF(snapshot.c_str());
}

extern "C" JNIEXPORT jstring JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeGetHudSnapshot(JNIEnv* env, jclass) {
    const std::string snapshot = minefade::GetEngine().HudSnapshot();
    return env->NewStringUTF(snapshot.c_str());
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSelectInventorySlot(JNIEnv*, jclass, jint slot) {
    minefade::GetEngine().SelectInventorySlot(static_cast<int>(slot));
}


extern "C" JNIEXPORT jstring JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeExecuteCommand(JNIEnv* env, jclass, jstring command) {
    if (command == nullptr) return env->NewStringUTF("Comando vacío.");
    const char* chars = env->GetStringUTFChars(command, nullptr);
    if (chars == nullptr) return env->NewStringUTF("No se pudo leer el comando.");
    const std::string result = minefade::GetEngine().ExecuteCommand(chars);
    env->ReleaseStringUTFChars(command, chars);
    return env->NewStringUTF(result.c_str());
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeConsumeExitRequest(JNIEnv*, jclass) {
    return minefade::GetEngine().ConsumeExitRequest() ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeConsumeSoundEvents(JNIEnv*, jclass) {
    return static_cast<jint>(minefade::GetEngine().ConsumeSoundEvents());
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetMultiplayerMode(JNIEnv*, jclass, jboolean enabled, jint slot) {
    minefade::GetEngine().SetMultiplayerMode(enabled == JNI_TRUE, static_cast<int>(slot));
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetGraphicsOptions(
        JNIEnv*, jclass, jint quality, jint renderDistanceChunks, jboolean waterWaves,
        jfloat fieldOfView, jboolean contactShadows, jboolean lodEnabled) {
    minefade::GetEngine().SetGraphicsOptions(static_cast<int>(quality),
        static_cast<int>(renderDistanceChunks), waterWaves == JNI_TRUE,
        static_cast<float>(fieldOfView), contactShadows == JNI_TRUE,
        lodEnabled == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetHudOptions(JNIEnv*, jclass, jboolean showStats) {
    minefade::GetEngine().SetHudOptions(showStats == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetShaderOptions(
        JNIEnv*, jclass, jboolean lavaAnimations, jboolean leafWind, jfloat leafWindStrength) {
    minefade::GetEngine().SetShaderOptions(lavaAnimations == JNI_TRUE,
        leafWind == JNI_TRUE, static_cast<float>(leafWindStrength));
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetInputOptions(
        JNIEnv*, jclass, jfloat sensitivityX, jfloat sensitivityY, jfloat joystickDeadzone,
        jboolean invertLookY, jboolean leftHanded, jint controlMode, jboolean autoJump) {
    minefade::GetEngine().SetInputOptions(static_cast<float>(sensitivityX),
        static_cast<float>(sensitivityY), static_cast<float>(joystickDeadzone),
        invertLookY == JNI_TRUE, leftHanded == JNI_TRUE, static_cast<int>(controlMode), autoJump == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetMinimapShape(JNIEnv*, jclass, jint shape) {
    minefade::GetEngine().SetMinimapShape(static_cast<int>(shape));
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetAnimationOptions(
        JNIEnv*, jclass, jint quality, jboolean enabled) {
    minefade::GetEngine().SetAnimationOptions(static_cast<int>(quality), enabled == JNI_TRUE);
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetAvatarAppearance(
        JNIEnv* env, jclass, jintArray choices) {
    if (choices == nullptr || env->GetArrayLength(choices) < 6) return;
    jint values[6]{};
    env->GetIntArrayRegion(choices,0,6,values);
    if(env->ExceptionCheck()) { env->ExceptionClear(); return; }
    int nativeValues[6]{};
    for(int i=0;i<6;++i) nativeValues[i]=static_cast<int>(values[i]);
    minefade::GetEngine().SetAvatarAppearance(nativeValues,6u);
}

extern "C" JNIEXPORT jfloatArray JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeGetPlayerState(JNIEnv* env, jclass) {
    float state[6]{};
    minefade::GetEngine().GetPlayerState(state);
    jfloatArray result = env->NewFloatArray(6);
    if (result != nullptr) env->SetFloatArrayRegion(result, 0, 6, state);
    return result;
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeSetRemotePlayers(JNIEnv* env, jclass, jfloatArray values) {
    if (values == nullptr) return;
    const jsize length = env->GetArrayLength(values);
    if (length < 6) return;
    std::vector<jfloat> data(static_cast<std::size_t>(length));
    env->GetFloatArrayRegion(values, 0, length, data.data());
    if (env->ExceptionCheck()) { env->ExceptionClear(); return; }
    minefade::GetEngine().SetRemotePlayers(data.data(), data.size());
}

extern "C" JNIEXPORT jintArray JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeConsumeBlockEdits(JNIEnv* env, jclass) {
    const std::vector<int> edits = minefade::GetEngine().ConsumeLocalBlockEdits();
    if (edits.empty()) return env->NewIntArray(0);
    jintArray result = env->NewIntArray(static_cast<jsize>(edits.size()));
    if (result != nullptr) env->SetIntArrayRegion(result, 0, static_cast<jsize>(edits.size()),
                                                   reinterpret_cast<const jint*>(edits.data()));
    return result;
}

extern "C" JNIEXPORT void JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeApplyRemoteBlockEdits(JNIEnv* env, jclass, jintArray values) {
    if (values == nullptr) return;
    const jsize length = env->GetArrayLength(values);
    if (length < 4) return;
    std::vector<jint> edits(static_cast<std::size_t>(length));
    env->GetIntArrayRegion(values, 0, length, edits.data());
    if (env->ExceptionCheck()) { env->ExceptionClear(); return; }
    minefade::GetEngine().ApplyRemoteBlockEdits(reinterpret_cast<const int*>(edits.data()), edits.size());
}


extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_RustSubsystemBridge_nativeValidateModData(
        JNIEnv* env, jclass, jbyteArray data) {
    if (data == nullptr) return JNI_FALSE;
    const jsize length = env->GetArrayLength(data);
    if (length <= 0 || length > 32 * 1024) return JNI_FALSE;
    std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
    env->GetByteArrayRegion(data, 0, length, reinterpret_cast<jbyte*>(bytes.data()));
    if (env->ExceptionCheck()) { env->ExceptionClear(); return JNI_FALSE; }
    return minefade_mod_validate(bytes.data(), bytes.size()) != 0 ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jint JNICALL
Java_com_minefade_nativeengine_RustSubsystemBridge_nativeCompareVersions(
        JNIEnv* env, jclass, jstring left, jstring right) {
    if (left == nullptr || right == nullptr) return -2;
    const char* a = env->GetStringUTFChars(left, nullptr);
    const char* b = env->GetStringUTFChars(right, nullptr);
    if (a == nullptr || b == nullptr) {
        if (a != nullptr) env->ReleaseStringUTFChars(left, a);
        if (b != nullptr) env->ReleaseStringUTFChars(right, b);
        return -2;
    }
    const jint result = static_cast<jint>(minefade_mod_compare_versions(a, b));
    env->ReleaseStringUTFChars(left, a);
    env->ReleaseStringUTFChars(right, b);
    return result;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_RustSubsystemBridge_nativeValidateLanState(
        JNIEnv*, jclass, jint id, jfloat x, jfloat y, jfloat z, jfloat yaw,
        jfloat moveX, jfloat moveY) {
    return minefade_lan_validate_state(id, x, y, z, yaw, moveX, moveY) != 0 ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_RustSubsystemBridge_nativeValidateLanBlock(
        JNIEnv*, jclass, jint x, jint y, jint z, jint blockId) {
    return minefade_lan_validate_block(x, y, z, blockId) != 0 ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jfloatArray JNICALL
Java_com_minefade_nativeengine_RustSubsystemBridge_nativeInterpolateLanState(
        JNIEnv* env, jclass, jfloatArray first, jfloatArray second, jfloat alpha) {
    if (first == nullptr || second == nullptr ||
        env->GetArrayLength(first) < 6 || env->GetArrayLength(second) < 6) return nullptr;
    jfloat a[6]{}, b[6]{}, output[6]{};
    env->GetFloatArrayRegion(first, 0, 6, a);
    env->GetFloatArrayRegion(second, 0, 6, b);
    if (env->ExceptionCheck()) { env->ExceptionClear(); return nullptr; }
    minefade_lan_interpolate(a, b, alpha, output);
    jfloatArray result = env->NewFloatArray(6);
    if (result == nullptr) return nullptr;
    env->SetFloatArrayRegion(result, 0, 6, output);
    if (env->ExceptionCheck()) { env->ExceptionClear(); return nullptr; }
    return result;
}


extern "C" JNIEXPORT jintArray JNICALL
Java_com_minefade_nativeengine_RustSubsystemBridge_nativeResolveModGraph(
        JNIEnv* env, jclass, jstring records, jint nodeCount) {
    if (records == nullptr || nodeCount < 0 || nodeCount > 256) return nullptr;
    const jsize inputLength = env->GetStringUTFLength(records);
    if (inputLength < 0 || inputLength > 128 * 1024) return nullptr;
    const char* input = env->GetStringUTFChars(records, nullptr);
    if (input == nullptr) return nullptr;

    std::vector<jint> result(static_cast<std::size_t>(1 + nodeCount * 2), 0);
    if (nodeCount == 0) {
        env->ReleaseStringUTFChars(records, input);
        jintArray empty = env->NewIntArray(1);
        if (empty != nullptr) env->SetIntArrayRegion(empty, 0, 1, result.data());
        return empty;
    }

    try {
        std::vector<std::int32_t> order(static_cast<std::size_t>(nodeCount), -1);
        std::vector<std::uint32_t> issues(static_cast<std::size_t>(nodeCount), 0u);
        const std::int32_t count = minefade_mod_resolve_graph(
            reinterpret_cast<const std::uint8_t*>(input),
            static_cast<std::size_t>(inputLength),
            order.data(), static_cast<std::uint32_t>(order.size()),
            issues.data(), static_cast<std::uint32_t>(issues.size()));
        result[0] = static_cast<jint>(count);
        if (count >= 0) {
            for (jint i = 0; i < count && i < nodeCount; ++i)
                result[static_cast<std::size_t>(1 + i)] = static_cast<jint>(order[static_cast<std::size_t>(i)]);
            for (jint i = 0; i < nodeCount; ++i)
                result[static_cast<std::size_t>(1 + nodeCount + i)] = static_cast<jint>(issues[static_cast<std::size_t>(i)]);
        }
    } catch (...) {
        result[0] = -1;
    }
    env->ReleaseStringUTFChars(records, input);
    jintArray output = env->NewIntArray(static_cast<jsize>(result.size()));
    if (output == nullptr) return nullptr;
    env->SetIntArrayRegion(output, 0, static_cast<jsize>(result.size()), result.data());
    if (env->ExceptionCheck()) { env->ExceptionClear(); return nullptr; }
    return output;
}


extern "C" JNIEXPORT jstring JNICALL
Java_com_minefade_nativeengine_RustSubsystemBridge_nativeInstallModArchive(
        JNIEnv* env, jclass, jbyteArray archive, jstring destinationRoot, jstring engineVersion) {
    if (archive == nullptr || destinationRoot == nullptr || engineVersion == nullptr) return nullptr;
    const jsize length = env->GetArrayLength(archive);
    if (length <= 0 || length > 20 * 1024 * 1024) return nullptr;
    const char* root = env->GetStringUTFChars(destinationRoot, nullptr);
    const char* version = env->GetStringUTFChars(engineVersion, nullptr);
    if (root == nullptr || version == nullptr) {
        if (root != nullptr) env->ReleaseStringUTFChars(destinationRoot, root);
        if (version != nullptr) env->ReleaseStringUTFChars(engineVersion, version);
        return nullptr;
    }
    try {
        std::vector<std::uint8_t> bytes(static_cast<std::size_t>(length));
        env->GetByteArrayRegion(archive, 0, length, reinterpret_cast<jbyte*>(bytes.data()));
        if (env->ExceptionCheck()) {
            env->ExceptionClear();
            env->ReleaseStringUTFChars(destinationRoot, root);
            env->ReleaseStringUTFChars(engineVersion, version);
            return nullptr;
        }
        char id[66]{};
        const std::int32_t status = minefade_mod_install_archive(
            bytes.data(), bytes.size(), root, version, id, sizeof(id));
        env->ReleaseStringUTFChars(destinationRoot, root);
        env->ReleaseStringUTFChars(engineVersion, version);
        if (status < 0 || id[0] == '\0') return nullptr;
        const std::string result = (status == 1 ? "=" : "") + std::string(id);
        return env->NewStringUTF(result.c_str());
    } catch (...) {
        env->ReleaseStringUTFChars(destinationRoot, root);
        env->ReleaseStringUTFChars(engineVersion, version);
        return nullptr;
    }
}
