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
        if (!AVAILABLE) return null;
        try { return nativeValidateModData(bytes); }
        catch (LinkageError error) { return null; }
    }

    static String installModArchive(byte[] archive, String destinationRoot, String engineVersion) {
        if (!AVAILABLE || archive == null || destinationRoot == null || engineVersion == null) return null;
        try { return nativeInstallModArchive(archive, destinationRoot, engineVersion); }
        catch (LinkageError error) { return null; }
    }

    static int[] resolveModGraph(String records, int nodeCount) {
        if (!AVAILABLE || records == null || nodeCount < 0 || nodeCount > 256) return null;
        try { return nativeResolveModGraph(records, nodeCount); }
        catch (LinkageError error) { return null; }
    }

    static int compareVersions(String left, String right) {
        if (!AVAILABLE) return -2;
        try { return nativeCompareVersions(left, right); }
        catch (LinkageError error) { return -2; }
    }

    static boolean validateLanState(int id, float x, float y, float z,
                                    float yaw, float moveX, float moveY) {
        if (!AVAILABLE) return true;
        try { return nativeValidateLanState(id, x, y, z, yaw, moveX, moveY); }
        catch (LinkageError error) { return true; }
    }

    static boolean validateLanBlock(int x, int y, int z, int blockId) {
        if (!AVAILABLE) return true;
        try { return nativeValidateLanBlock(x, y, z, blockId); }
        catch (LinkageError error) { return true; }
    }

    static float[] interpolateLanState(float[] a, float[] b, float alpha) {
        if (!AVAILABLE) return null;
        try { return nativeInterpolateLanState(a, b, alpha); }
        catch (LinkageError error) { return null; }
    }

    private static native boolean nativeValidateModData(byte[] data);
    private static native int nativeCompareVersions(String left, String right);
    private static native int[] nativeResolveModGraph(String records, int nodeCount);
    private static native String nativeInstallModArchive(byte[] archive, String destinationRoot, String engineVersion);
    private static native boolean nativeValidateLanState(int id, float x, float y, float z,
                                                         float yaw, float moveX, float moveY);
    private static native boolean nativeValidateLanBlock(int x, int y, int z, int blockId);
    private static native float[] nativeInterpolateLanState(float[] a, float[] b, float alpha);
}
