#include "minefade_core.h"

#include <jni.h>
#include <cstdint>

extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeValidateLanState(
        JNIEnv*, jclass, jint id, jfloat x, jfloat y, jfloat z,
        jfloat yaw, jfloat move_x, jfloat move_y) {
    return minefade_lan_validate_state(id, x, y, z, yaw, move_x, move_y) != 0
            ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jboolean JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeValidateLanBlock(
        JNIEnv*, jclass, jint x, jint y, jint z, jint block_id) {
    return minefade_lan_validate_block(x, y, z, block_id) != 0
            ? JNI_TRUE : JNI_FALSE;
}

extern "C" JNIEXPORT jfloatArray JNICALL
Java_com_minefade_nativeengine_NativeBridge_nativeInterpolateLanState(
        JNIEnv* env, jclass, jfloatArray a, jfloatArray b, jfloat alpha) {
    if (a == nullptr || b == nullptr || env->GetArrayLength(a) != 6 ||
            env->GetArrayLength(b) != 6) {
        return nullptr;
    }
    jfloat left[6]{};
    jfloat right[6]{};
    jfloat output[6]{};
    env->GetFloatArrayRegion(a, 0, 6, left);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return nullptr;
    }
    env->GetFloatArrayRegion(b, 0, 6, right);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return nullptr;
    }
    minefade_lan_interpolate(left, right, alpha, output);
    jfloatArray result = env->NewFloatArray(6);
    if (result == nullptr) return nullptr;
    env->SetFloatArrayRegion(result, 0, 6, output);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        return nullptr;
    }
    return result;
}
