package com.minefade.nativeengine;

/**
 * Optional JNI adapter for Rust-owned mod and LAN logic.
 * Java keeps Android SAF/NSD and socket lifecycle integration while validation,
 * version ordering and interpolation execute in the Rust core.
 */
final class RustSubsystemBridge {
    private static final boolean AVAILABLE;
    static {
        boolean loaded = false;
        try {
            System.loadLibrary("minefade_native");
            loaded = true;
        } catch (LinkageError | SecurityException ignored) {
            // Keep the menu and legacy compatibility path available on devices
            // where the native engine cannot be loaded.
        }
        AVAILABLE = loaded;
    }

    private RustSubsystemBridge() { }

    static boolean isAvailable() { return AVAILABLE; }

    static Boolean validateModData(byte[] bytes) {
        return AVAILABLE ? nativeValidateModData(bytes) : null;
    }

    static int compareVersions(String left, String right) {
        return AVAILABLE ? nativeCompareVersions(left, right) : -2;
    }

    static boolean validateLanState(int id, float x, float y, float z,
                                    float yaw, float moveX, float moveY) {
        return !AVAILABLE || nativeValidateLanState(id, x, y, z, yaw, moveX, moveY);
    }

    static boolean validateLanBlock(int x, int y, int z, int blockId) {
        return !AVAILABLE || nativeValidateLanBlock(x, y, z, blockId);
    }

    static float[] interpolateLanState(float[] a, float[] b, float alpha) {
        return AVAILABLE ? nativeInterpolateLanState(a, b, alpha) : null;
    }

    private static native boolean nativeValidateModData(byte[] data);
    private static native int nativeCompareVersions(String left, String right);
    private static native boolean nativeValidateLanState(int id, float x, float y, float z,
                                                         float yaw, float moveX, float moveY);
    private static native boolean nativeValidateLanBlock(int x, int y, int z, int blockId);
    private static native float[] nativeInterpolateLanState(float[] a, float[] b, float alpha);
}
