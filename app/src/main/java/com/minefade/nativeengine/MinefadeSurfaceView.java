package com.minefade.nativeengine;

import android.content.Context;
import android.content.SharedPreferences;
import android.content.res.AssetManager;
import android.graphics.Bitmap;
import android.opengl.GLES20;
import android.opengl.GLSurfaceView;
import android.util.Log;
import android.util.SparseArray;
import android.view.MotionEvent;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.nio.ByteBuffer;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;
import java.util.concurrent.atomic.AtomicReference;

/** Owns EGL ES 3 and serialises native input/render calls on the GL thread. */
public final class MinefadeSurfaceView extends GLSurfaceView {
    public interface InitializationListener {
        void onEngineProgress(String stage, int completed, int total);
        void onEngineReady();
        void onEngineError(String message);
    }

    private static final String TAG = "Minefade";
    private static final int ATLAS_WIDTH = 576;
    private static final int ATLAS_HEIGHT = 702;
    private static final int ATLAS_TILE_COUNT = 1242;
    private volatile boolean nativeReady;
    private final InitializationListener initializationListener;
    private final SharedPreferences preferences;
    private final Object blockIconLock = new Object();
    private final SparseArray<Bitmap> blockIconCache = new SparseArray<>();
    private volatile byte[] cachedBlockAtlasRgba;

    public MinefadeSurfaceView(Context context, SoundEffects soundEffects, float displayDensity,
                               boolean multiplayerMode, int playerSlot, String storagePath,
                               String modsDirectory, long worldSeed, int gameMode,
                               boolean allowCheats, boolean starterChest, boolean flatWorld, int difficulty, boolean generateStructures,
                               LanMultiplayerService multiplayer, InitializationListener listener) {
        super(context);
        initializationListener = listener;
        preferences = context.getSharedPreferences("minefade_ui", Context.MODE_PRIVATE);
        setEGLContextClientVersion(3);
        setEGLConfigChooser(8, 8, 8, 8, 16, 0);
        setPreserveEGLContextOnPause(true);
        setRenderer(new EngineRenderer(context, soundEffects, displayDensity,
                multiplayerMode, playerSlot, storagePath, modsDirectory, worldSeed,
                gameMode, allowCheats, starterChest, flatWorld, difficulty, generateStructures, multiplayer));
        setRenderMode(GLSurfaceView.RENDERMODE_CONTINUOUSLY);
        setFocusable(true);
        setFocusableInTouchMode(true);
    }

    private void notifyProgress(String stage, int completed, int total) {
        if (initializationListener != null) {
            post(() -> initializationListener.onEngineProgress(stage, completed, total));
        }
    }

    private void notifyReady() {
        if (initializationListener != null) post(initializationListener::onEngineReady);
    }

    private void notifyError(String message) {
        if (initializationListener != null) {
            post(() -> initializationListener.onEngineError(message));
        }
    }

    /** Pause and save on the GL thread; Engine/world state is not thread-safe. */
    public boolean pauseNativeEngine() {
        if (!nativeReady) return true;
        final CountDownLatch completed = new CountDownLatch(1);
        final boolean[] saveSucceeded = {false};
        queueEvent(() -> {
            try {
                saveSucceeded[0] = NativeBridge.nativePause();
            } catch (LinkageError | RuntimeException error) {
                Log.e(TAG, "Could not pause native engine", error);
            } finally {
                completed.countDown();
            }
        });
        try {
            if (!completed.await(5, TimeUnit.SECONDS)) {
                Log.w(TAG, "Timed out waiting for native save on GL thread");
                return false;
            }
            if (!saveSucceeded[0]) {
                Log.e(TAG, "Native engine reported that the world could not be saved");
                return false;
            }
            return true;
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
            Log.w(TAG, "Interrupted while waiting for native pause", interrupted);
            return false;
        }
    }

    /**
     * Capture the last rendered world view before the GL surface is paused.
     * The frame is read on the GL thread, cropped to 16:9 and stored atomically
     * as a small JPEG next to that world's save file.
     */
    public boolean captureWorldPreview(File destination) {
        if (!nativeReady || destination == null) return false;
        final int sourceWidth = getWidth();
        final int sourceHeight = getHeight();
        if (sourceWidth < 2 || sourceHeight < 2) return false;
        final CountDownLatch completed = new CountDownLatch(1);
        final boolean[] saved = {false};
        queueEvent(() -> {
            Bitmap bitmap = null;
            try {
                if (!nativeReady) return;
                NativeBridge.nativeRender();
                GLES20.glFinish();
                ByteBuffer rgba = ByteBuffer.allocateDirect(sourceWidth * sourceHeight * 4);
                GLES20.glReadPixels(0, 0, sourceWidth, sourceHeight,
                        GLES20.GL_RGBA, GLES20.GL_UNSIGNED_BYTE, rgba);
                final int glError = GLES20.glGetError();
                if (glError != GLES20.GL_NO_ERROR) {
                    Log.w(TAG, "World preview readback failed: 0x" + Integer.toHexString(glError));
                    return;
                }

                final int outputWidth = 320;
                final int outputHeight = 180;
                final float targetRatio = outputWidth / (float) outputHeight;
                final float sourceRatio = sourceWidth / (float) sourceHeight;
                final int cropWidth = sourceRatio > targetRatio
                        ? Math.max(2, Math.round(sourceHeight * targetRatio)) : sourceWidth;
                final int cropHeight = sourceRatio > targetRatio
                        ? sourceHeight : Math.max(2, Math.round(sourceWidth / targetRatio));
                final int cropLeft = (sourceWidth - cropWidth) / 2;
                final int cropTop = (sourceHeight - cropHeight) / 2;
                final int[] pixels = new int[outputWidth * outputHeight];
                for (int y = 0; y < outputHeight; y++) {
                    final int sampleY = cropTop + Math.min(cropHeight - 1,
                            (int) ((long) y * cropHeight / outputHeight));
                    final int glY = sourceHeight - 1 - sampleY;
                    for (int x = 0; x < outputWidth; x++) {
                        final int sampleX = cropLeft + Math.min(cropWidth - 1,
                                (int) ((long) x * cropWidth / outputWidth));
                        final int index = (glY * sourceWidth + sampleX) * 4;
                        final int red = rgba.get(index) & 0xff;
                        final int green = rgba.get(index + 1) & 0xff;
                        final int blue = rgba.get(index + 2) & 0xff;
                        pixels[y * outputWidth + x] = 0xff000000 | (red << 16) | (green << 8) | blue;
                    }
                }
                bitmap = Bitmap.createBitmap(pixels, outputWidth, outputHeight, Bitmap.Config.ARGB_8888);
                File parent = destination.getParentFile();
                if (parent == null || (!parent.exists() && !parent.mkdirs())) return;
                File temporary = new File(destination.getAbsolutePath() + ".tmp");
                try (FileOutputStream output = new FileOutputStream(temporary)) {
                    if (!bitmap.compress(Bitmap.CompressFormat.JPEG, 86, output)) return;
                    output.flush();
                    output.getFD().sync();
                }
                if (destination.exists() && !destination.delete()) {
                    temporary.delete();
                    return;
                }
                saved[0] = temporary.renameTo(destination);
                if (!saved[0]) temporary.delete();
            } catch (LinkageError | IOException | RuntimeException error) {
                Log.w(TAG, "Could not save world preview", error);
            } finally {
                if (bitmap != null && !bitmap.isRecycled()) bitmap.recycle();
                completed.countDown();
            }
        });
        try {
            return completed.await(1800, TimeUnit.MILLISECONDS) && saved[0];
        } catch (InterruptedException interrupted) {
            Thread.currentThread().interrupt();
            return false;
        }
    }

    /** Resume on the same GL thread used by render, resize and touch callbacks. */
    public void resumeNativeEngine() {
        if (nativeReady) {
            queueEvent(() -> {
                try {
                    NativeBridge.nativeResume();
                } catch (LinkageError | RuntimeException error) {
                    Log.e(TAG, "Could not resume native engine", error);
                    nativeReady = false;
                    notifyError("No se pudo reanudar el motor gráfico. Vuelve a intentarlo.");
                }
            });
        }
    }

    /** True when the RmlUi HUD rendered successfully; false selects Android touch fallback. */
    public boolean isNativeHudAvailable() {
        if (!nativeReady) return false;
        try {
            return NativeBridge.nativeIsUiReady();
        } catch (LinkageError | RuntimeException error) {
            Log.w(TAG, "Could not query native HUD readiness", error);
            return false;
        }
    }

    public String nativeHudDiagnostic() {
        if (!nativeReady) return "El motor no está listo.";
        try {
            String detail = NativeBridge.nativeGetLastInitError();
            return detail == null ? "" : detail;
        } catch (LinkageError | RuntimeException error) {
            return "No se pudo leer el diagnóstico de RmlUi.";
        }
    }

    /** Forward fallback overlay touches onto the same GL thread as the simulation. */
    public void dispatchFallbackTouch(int action, int pointerId, float x, float y) {
        if (!nativeReady) return;
        queueEvent(() -> {
            if (nativeReady) NativeBridge.nativeTouch(action, pointerId, x, y);
        });
    }

    /** Dispatch emergency UI actions while RmlUi is unavailable. */
    public void dispatchFallbackAction(int action, boolean pressed) {
        if (!nativeReady) return;
        queueEvent(() -> {
            if (nativeReady) NativeBridge.nativeFallbackAction(action, pressed);
        });
    }

    @Override
    public boolean onTouchEvent(MotionEvent event) {
        if (!nativeReady) return true;
        final int action = event.getActionMasked();
        final int actionIndex = event.getActionIndex();
        if (action == MotionEvent.ACTION_MOVE) {
            for (int i = 0; i < event.getPointerCount(); ++i) {
                final int pointerId = event.getPointerId(i);
                final float x = event.getX(i);
                final float y = event.getY(i);
                queueEvent(() -> NativeBridge.nativeTouch(2, pointerId, x, y));
            }
            return true;
        }

        if (action == MotionEvent.ACTION_CANCEL) {
            final int pointerCount = event.getPointerCount();
            final int[] pointerIds = new int[pointerCount];
            final float[] pointerXs = new float[pointerCount];
            final float[] pointerYs = new float[pointerCount];
            for (int i = 0; i < pointerCount; ++i) {
                pointerIds[i] = event.getPointerId(i);
                pointerXs[i] = event.getX(i);
                pointerYs[i] = event.getY(i);
            }
            queueEvent(() -> {
                if (!nativeReady) return;
                for (int i = 0; i < pointerIds.length; ++i) {
                    NativeBridge.nativeTouch(3, pointerIds[i], pointerXs[i], pointerYs[i]);
                }
            });
            return true;
        }

        final int pointerId = event.getPointerId(actionIndex);
        final float x = event.getX(actionIndex);
        final float y = event.getY(actionIndex);
        final int nativeAction;
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN:
                nativeAction = 0;
                break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP:
                nativeAction = 1;
                break;
            case MotionEvent.ACTION_CANCEL:
                nativeAction = 3;
                break;
            default:
                return true;
        }
        queueEvent(() -> {
            if (nativeReady) NativeBridge.nativeTouch(nativeAction, pointerId, x, y);
        });
        return true;
    }

    /** Apply the shared saved HUD layout on the same GL thread that owns RmlUi. */
    public void setHudControlLayout(float[] values) {
        if (!nativeReady || values == null || values.length != HudControlLayout.VALUE_COUNT) return;
        final float[] copy = HudControlLayout.sanitize(values);
        queueEvent(() -> {
            if (nativeReady) NativeBridge.nativeSetHudControlLayout(copy);
        });
    }

    /** Read the real nine-slot quickbar on the GL thread without racing the native inventory. */
    public void requestQuickbarSnapshot(java.util.function.Consumer<String> callback) {
        if (callback == null) return;
        if (!nativeReady) {
            post(() -> callback.accept(""));
            return;
        }
        queueEvent(() -> {
            String snapshot;
            try {
                snapshot = NativeBridge.nativeGetQuickbarSnapshot();
                if (snapshot == null) snapshot = "";
            } catch (LinkageError | RuntimeException error) {
                Log.w(TAG, "Quickbar snapshot unavailable", error);
                snapshot = "";
            }
            final String value = snapshot;
            post(() -> callback.accept(value));
        });
    }

    /** Read the full 36-slot inventory while executing on the native GL thread. */
    public void requestInventorySnapshot(java.util.function.Consumer<String> callback) {
        if (callback == null) return;
        if (!nativeReady) {
            post(() -> callback.accept(""));
            return;
        }
        queueEvent(() -> {
            String snapshot;
            try {
                snapshot = NativeBridge.nativeGetInventorySnapshot();
                if (snapshot == null) snapshot = "";
            } catch (LinkageError | RuntimeException error) {
                Log.w(TAG, "Inventory snapshot unavailable", error);
                snapshot = "";
            }
            final String value = snapshot;
            post(() -> callback.accept(value));
        });
    }

    /** Read compact live survival/HUD state on the simulation thread. */
    public void requestHudSnapshot(java.util.function.Consumer<String> callback) {
        if (callback == null) return;
        if (!nativeReady) {
            post(() -> callback.accept(""));
            return;
        }
        queueEvent(() -> {
            String snapshot;
            try {
                snapshot = NativeBridge.nativeGetHudSnapshot();
                if (snapshot == null) snapshot = "";
            } catch (LinkageError | RuntimeException error) {
                Log.w(TAG, "HUD snapshot unavailable", error);
                snapshot = "";
            }
            final String value = snapshot;
            post(() -> callback.accept(value));
        });
    }

    /** Select or move a real inventory slot; all mutation stays on the GL thread. */
    public void selectInventorySlot(int slot) {
        if (!nativeReady || slot < 0 || slot >= 36) return;
        queueEvent(() -> {
            if (nativeReady) NativeBridge.nativeSelectInventorySlot(slot);
        });
    }

    private void cacheBlockAtlas(byte[] atlas) {
        synchronized (blockIconLock) {
            cachedBlockAtlasRgba = atlas;
            blockIconCache.clear();
        }
    }

    /** Crop a true 16x16 RGBA block icon from the very atlas used by the 3D world. */
    public Bitmap createBlockIcon(int tileIndex) {
        if (tileIndex < 0 || tileIndex >= ATLAS_TILE_COUNT) return null;
        synchronized (blockIconLock) {
            Bitmap cached = blockIconCache.get(tileIndex);
            if (cached != null && !cached.isRecycled()) return cached;
            byte[] atlas = cachedBlockAtlasRgba;
            if (atlas == null || atlas.length < ATLAS_WIDTH * ATLAS_HEIGHT * 4) return null;
            final int tileSize = 16;
            final int cellSize = 18;
            final int columns = 32;
            final int x0 = (tileIndex % columns) * cellSize + 1;
            final int y0 = (tileIndex / columns) * cellSize + 1;
            if (x0 + tileSize > ATLAS_WIDTH || y0 + tileSize > ATLAS_HEIGHT) return null;
            int[] pixels = new int[tileSize * tileSize];
            for (int y = 0; y < tileSize; ++y) {
                for (int x = 0; x < tileSize; ++x) {
                    int offset = ((y0 + y) * ATLAS_WIDTH + x0 + x) * 4;
                    int red = atlas[offset] & 0xff;
                    int green = atlas[offset + 1] & 0xff;
                    int blue = atlas[offset + 2] & 0xff;
                    int alpha = atlas[offset + 3] & 0xff;
                    pixels[y * tileSize + x] = (alpha << 24) | (red << 16) | (green << 8) | blue;
                }
            }
            Bitmap icon = Bitmap.createBitmap(pixels, tileSize, tileSize, Bitmap.Config.ARGB_8888);
            blockIconCache.put(tileIndex, icon);
            return icon;
        }
    }

    /** Read per-world XP and achievement counters without racing the native simulation. */
    public void requestProgressionSnapshot(java.util.function.Consumer<String> callback) {
        if (callback == null) return;
        if (!nativeReady) {
            post(() -> callback.accept(""));
            return;
        }
        queueEvent(() -> {
            String snapshot;
            try {
                snapshot = NativeBridge.nativeGetProgressionSnapshot();
                if (snapshot == null) snapshot = "";
            } catch (LinkageError | RuntimeException error) {
                Log.w(TAG, "Progression snapshot unavailable", error);
                snapshot = "";
            }
            final String value = snapshot;
            post(() -> callback.accept(value));
        });
    }

    /** Run a typed command on the native simulation thread and return its Spanish response. */
    public String executeCommand(String command) {
        if (!nativeReady) return "El mundo no está listo.";
        final CountDownLatch completed = new CountDownLatch(1);
        final AtomicReference<String> result = new AtomicReference<>("No se pudo ejecutar el comando.");
        queueEvent(() -> {
            try {
                String value = NativeBridge.nativeExecuteCommand(command == null ? "" : command);
                result.set(value == null ? "" : value);
            } catch (LinkageError | RuntimeException error) {
                Log.e(TAG, "Native command failed", error);
                result.set("El motor no pudo ejecutar ese comando.");
            } finally {
                completed.countDown();
            }
        });
        try {
            if (!completed.await(5, TimeUnit.SECONDS)) return "El motor está ocupado; vuelve a intentarlo.";
        } catch (InterruptedException error) {
            Thread.currentThread().interrupt();
            return "Se interrumpió la ejecución del comando.";
        }
        return result.get();
    }

    private static byte[] readOptionalSheepModel(AssetManager assets) {
        final int maxBytes = 8 * 1024 * 1024;
        try (InputStream input = assets.open("entities/sheep/sheep.mfmodel");
             ByteArrayOutputStream output = new ByteArrayOutputStream(64 * 1024)) {
            byte[] buffer = new byte[16 * 1024];
            int read;
            while ((read = input.read(buffer)) != -1) {
                if (output.size() + read > maxBytes) {
                    Log.w(TAG, "MAES sheep model exceeds 8 MiB; using the legacy sheep renderer");
                    return new byte[0];
                }
                output.write(buffer, 0, read);
            }
            byte[] result = output.toByteArray();
            if (result.length >= 64) return result;
            Log.w(TAG, "MAES sheep model is empty or truncated; using the legacy sheep renderer");
        } catch (IOException error) {
            // Optional during staged migration: resource/model errors must not block world startup.
            Log.w(TAG, "MAES sheep model is not packaged; using the legacy sheep renderer", error);
        }
        return new byte[0];
    }

    private static byte[] readOptionalSheepTexture(AssetManager assets) {
        final int expectedBytes = 64 * 32 * 4;
        try (InputStream input = assets.open("entities/sheep/sheep.texture.rgba");
             ByteArrayOutputStream output = new ByteArrayOutputStream(expectedBytes)) {
            byte[] buffer = new byte[4096];
            int read;
            while ((read = input.read(buffer)) != -1) {
                if (output.size() + read > expectedBytes) {
                    Log.w(TAG, "MAES sheep texture exceeds its declared dimensions; using baked face-colour fallback");
                    return new byte[0];
                }
                output.write(buffer, 0, read);
            }
            byte[] result = output.toByteArray();
            if (result.length == expectedBytes) return result;
            Log.w(TAG, "MAES sheep texture has invalid size: " + result.length);
        } catch (IOException error) {
            Log.w(TAG, "MAES sheep texture is not packaged; using baked face-colour fallback", error);
        }
        return new byte[0];
    }

    private static byte[] readBlockAtlas(AssetManager assets) {
        final int expected = ATLAS_WIDTH * ATLAS_HEIGHT * 4;
        try (InputStream input = assets.open("textures/block_atlas.rgba");
             ByteArrayOutputStream output = new ByteArrayOutputStream(expected)) {
            byte[] buffer = new byte[16 * 1024];
            int read;
            while ((read = input.read(buffer)) != -1) output.write(buffer, 0, read);
            byte[] result = output.toByteArray();
            if (result.length == expected) return result;
            Log.e(TAG, "Block atlas has an invalid size: " + result.length + "; using fallback atlas");
        } catch (IOException error) {
            Log.e(TAG, "Block atlas load failed; using fallback atlas", error);
        }
        return createFallbackBlockAtlas();
    }

    /**
     * A deterministic emergency atlas. The game can still start if an optional
     * texture asset is absent or damaged; the visible colours make the failure
     * recoverable instead of leaving the player on a black screen.
     */
    private static byte[] createFallbackBlockAtlas() {
        final int width = ATLAS_WIDTH, height = ATLAS_HEIGHT, tile = 16, cell = 18, columns = 32;
        byte[] atlas = new byte[width * height * 4];
        for (int index = 0; index < ATLAS_TILE_COUNT; index++) {
            int block = index / 3;
            int face = index % 3;
            int hue = block % 8;
            int[][] palettes = {
                    {104, 145, 79}, {126, 130, 136}, {145, 103, 68}, {190, 159, 92},
                    {68, 153, 177}, {155, 91, 67}, {105, 101, 157}, {148, 158, 161}
            };
            int[] base = palettes[hue];
            int shade = face == 0 ? 12 : (face == 2 ? -22 : 0);
            int ox = (index % columns) * cell + 1;
            int oy = (index / columns) * cell + 1;
            for (int y = 0; y < tile; y++) {
                for (int x = 0; x < tile; x++) {
                    int grain = ((x * 7 + y * 11 + block * 13) % 13) - 6;
                    int at = ((oy + y) * width + ox + x) * 4;
                    atlas[at] = (byte) clamp(base[0] + shade + grain);
                    atlas[at + 1] = (byte) clamp(base[1] + shade + grain);
                    atlas[at + 2] = (byte) clamp(base[2] + shade + grain);
                    atlas[at + 3] = (byte) 255;
                }
            }
        }
        return atlas;
    }

    private String readNativeInitError() {
        try {
            final String value = NativeBridge.nativeGetLastInitError();
            return value == null || value.trim().isEmpty()
                    ? "El motor devolvió false sin proporcionar una causa adicional." : value;
        } catch (LinkageError | RuntimeException error) {
            return "No se pudo leer el diagnóstico JNI: " + error.getClass().getSimpleName();
        }
    }

    private String buildStartupDiagnostic(String nativeFailure) {
        final String version = GLES20.glGetString(GLES20.GL_VERSION);
        final String renderer = GLES20.glGetString(GLES20.GL_RENDERER);
        final String vendor = GLES20.glGetString(GLES20.GL_VENDOR);
        final String glsl = GLES20.glGetString(GLES20.GL_SHADING_LANGUAGE_VERSION);
        final int[] maxTexture = new int[1];
        GLES20.glGetIntegerv(GLES20.GL_MAX_TEXTURE_SIZE, maxTexture, 0);
        return "Causa detectada: " + nativeFailure
                + "\nOpenGL ES: " + (version != null ? version : "no disponible")
                + "\nGLSL: " + (glsl != null ? glsl : "no disponible")
                + "\nGPU: " + (renderer != null ? renderer : "no identificada")
                + "\nFabricante: " + (vendor != null ? vendor : "no disponible")
                + "\nTextura máxima: " + maxTexture[0] + " px"
                + "\nNo se ha borrado el archivo del mundo.";
    }

    private void recordAchievementEvents(int events) {
        if (events == 0) return;
        SharedPreferences.Editor editor = preferences.edit();
        if ((events & 1) != 0) {
            editor.putInt("achievement_blocks_mined",
                    Math.min(100000, preferences.getInt("achievement_blocks_mined", 0) + 1));
        }
        if ((events & 2) != 0) {
            editor.putInt("achievement_blocks_placed",
                    Math.min(100000, preferences.getInt("achievement_blocks_placed", 0) + 1));
        }
        if ((events & 8) != 0) {
            editor.putInt("achievement_items_collected",
                    Math.min(100000, preferences.getInt("achievement_items_collected", 0) + 1));
        }
        if ((events & 16) != 0) {
            editor.putInt("achievement_jumps",
                    Math.min(100000, preferences.getInt("achievement_jumps", 0) + 1));
        }
        editor.apply();
    }

    private static int clamp(int value) {
        return Math.max(0, Math.min(255, value));
    }

    private final class EngineRenderer implements GLSurfaceView.Renderer {
        private final SoundEffects soundEffects;
        private final float displayDensity;
        private final AssetManager assetManager;
        private final boolean multiplayerMode;
        private final int playerSlot;
        private final String storagePath;
        private final String modsDirectory;
        private final long worldSeed;
        private final int gameMode;
        private final boolean allowCheats;
        private final boolean starterChest;
        private final boolean flatWorld;
        private final int difficulty;
        private final boolean generateStructures;
        private final LanMultiplayerService multiplayer;
        // Retains the session flag across GLSurfaceView surface recreation.
        private boolean nativeSessionInitialised;
        private boolean firstFrameLogged;

        EngineRenderer(Context context, SoundEffects soundEffects, float displayDensity,
                       boolean multiplayerMode, int playerSlot, String storagePath,
                       String modsDirectory, long worldSeed, int gameMode,
                       boolean allowCheats, boolean starterChest, boolean flatWorld,
                       int difficulty, boolean generateStructures,
                       LanMultiplayerService multiplayer) {
            assetManager = context.getAssets();
            this.soundEffects = soundEffects;
            this.displayDensity = displayDensity;
            this.multiplayerMode = multiplayerMode;
            this.playerSlot = Math.max(0, Math.min(31, playerSlot));
            this.storagePath = storagePath;
            this.modsDirectory = modsDirectory;
            this.worldSeed = worldSeed;
            this.gameMode = Math.max(0, Math.min(2, gameMode));
            this.allowCheats = allowCheats;
            this.starterChest = starterChest;
            this.flatWorld = flatWorld;
            this.difficulty = Math.max(0, Math.min(3, difficulty));
            this.generateStructures = generateStructures;
            this.multiplayer = multiplayer;
        }

        @Override
        public void onSurfaceCreated(javax.microedition.khronos.opengles.GL10 gl,
                                     javax.microedition.khronos.egl.EGLConfig config) {
            final boolean restoringSession = nativeSessionInitialised;
            firstFrameLogged = false;
            CrashDiagnostics.mark(getContext(), "GL_SURFACE_CREATED", "restoringSession=" + restoringSession);
            nativeReady = false;
            GLES20.glClearColor(0.035f, 0.055f, 0.08f, 1.0f);
            GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT);
            try {
                CrashDiagnostics.mark(getContext(), "ASSET_LOADING_BEGIN", "block atlas and optional entity assets");
                byte[] atlas = readBlockAtlas(assetManager);
                MinefadeSurfaceView.this.cacheBlockAtlas(atlas);
                byte[] sheepModel = readOptionalSheepModel(assetManager);
                byte[] sheepTexture = readOptionalSheepTexture(assetManager);
                notifyProgress("Recursos y atlas cargados", 1, 3);
                // The first EGL context configures gameplay. Later contexts only rebuild GL resources.
                final float hudScale = preferences.getInt("hud_scale", 100) / 100.0f;
                final float fieldOfView = preferences.getInt("field_of_view", 68);
                if (!restoringSession) {
                    NativeBridge.nativeSetMultiplayerMode(multiplayerMode, playerSlot);
                    NativeBridge.nativeSetStoragePath(storagePath);
                    NativeBridge.nativeSetPlayerIdentity(multiplayer == null
                            ? "local-device" : multiplayer.getLocalPlayerIdentity());
                    NativeBridge.nativeSetWorldOptions(gameMode, allowCheats, starterChest, worldSeed, flatWorld, difficulty, generateStructures);
                    NativeBridge.nativeSetModsDirectory(modsDirectory);
                    int quality = Math.max(0, Math.min(2, preferences.getInt("graphics_quality", 1)));
                    int renderDistance = Math.max(1, Math.min(3,
                            preferences.getInt("render_distance", 1) + 1));
                    boolean waterWaves = preferences.getBoolean("water_waves", true);
                    boolean contactShadows = preferences.getBoolean("contact_shadows", true);
                    boolean lodEnabled = preferences.getBoolean("lod_enabled", true);
                    int legacySensitivity = preferences.getInt("touch_sensitivity", 100);
                    float sensitivityX = preferences.getInt("touch_sensitivity_x", legacySensitivity) / 100.0f;
                    float sensitivityY = preferences.getInt("touch_sensitivity_y", legacySensitivity) / 100.0f;
                    float joystickDeadzone = preferences.getInt("joystick_deadzone", 12) / 100.0f;
                    boolean invertLookY = preferences.getBoolean("invert_look_y", false);
                    boolean leftHanded = preferences.getBoolean("left_handed_controls", false);
                    // Compatibility value for older native builds; the only visible scheme is the D-pad.
                    final int dPadOnlyControlMode = 0;
                    notifyProgress("Opciones del mundo y controles preparados", 2, 3);
                    int minimapShape = Math.max(0, Math.min(1, preferences.getInt("minimap_shape", 0)));
                    NativeBridge.nativeSetMinimapShape(minimapShape);
                    boolean showHudStats = preferences.getBoolean("show_hud_stats", true);
                    NativeBridge.nativeSetGraphicsOptions(quality, renderDistance, waterWaves,
                            fieldOfView, contactShadows, lodEnabled);
                    int fpsChoice = Math.max(0, Math.min(3, preferences.getInt("fps_limit", 1)));
                    int targetFps = fpsChoice == 0 ? 30 : (fpsChoice == 2 ? 120 : (fpsChoice == 3 ? 0 : 60));
                    NativeBridge.nativeSetTargetFps(targetFps);
                    boolean surfaceParticles = preferences.getBoolean("surface_particles", true);
                    int particleQuality = Math.max(0, Math.min(2, preferences.getInt("particle_quality", 1)));
                    NativeBridge.nativeSetParticleOptions(surfaceParticles, particleQuality);
                    NativeBridge.nativeSetShaderOptions(
                            preferences.getBoolean("lava_animations", true),
                            preferences.getBoolean("leaf_wind", true),
                            preferences.getInt("leaf_wind_strength", 4) / 100.0f);
                    NativeBridge.nativeSetLightingOptions(
                            preferences.getInt("lighting_exposure", 100) / 100.0f,
                            Math.max(0, Math.min(2, preferences.getInt("lighting_tone_mapping", 2))));
                    NativeBridge.nativeSetInputOptions(sensitivityX, sensitivityY, joystickDeadzone,
                            invertLookY, leftHanded, dPadOnlyControlMode,
                            preferences.getBoolean("auto_jump", true));
                    NativeBridge.nativeSetHudOptions(showHudStats);
                    int animationQuality = Math.max(0, Math.min(2, preferences.getInt("animation_quality", 2)));
                    boolean worldAnimations = preferences.getBoolean("world_animations", true);
                    NativeBridge.nativeSetAnimationOptions(animationQuality, worldAnimations);
                    int[] avatarChoices = {
                            preferences.getInt("avatar_piel", 0),
                            preferences.getInt("avatar_cabello", 0),
                            preferences.getInt("avatar_ojos", 0),
                            preferences.getInt("avatar_ropa", 0),
                            preferences.getInt("avatar_armadura", 0),
                            preferences.getInt("avatar_accesorios", 0)
                    };
                    NativeBridge.nativeSetAvatarAppearance(avatarChoices);
                }
                CrashDiagnostics.mark(getContext(), restoringSession ? "NATIVE_GL_RESTORE_BEGIN" : "NATIVE_INIT_BEGIN",
                        "atlasBytes=" + atlas.length + ", sheepModelBytes=" + (sheepModel == null ? 0 : sheepModel.length)
                                + ", sheepTextureBytes=" + (sheepTexture == null ? 0 : sheepTexture.length));
                nativeReady = restoringSession
                        ? NativeBridge.nativeRestoreGlContext(displayDensity * hudScale, atlas,
                                ATLAS_WIDTH, ATLAS_HEIGHT, sheepTexture)
                        : NativeBridge.nativeInit(displayDensity * hudScale, atlas,
                                ATLAS_WIDTH, ATLAS_HEIGHT, sheepModel, sheepTexture);
                if (!nativeReady && restoringSession) {
                    final String restoreFailure = readNativeInitError();
                    Log.w(TAG, "GL resource recovery failed; reopening the last saved world: " + restoreFailure);
                    nativeReady = NativeBridge.nativeInit(displayDensity * hudScale, atlas,
                            ATLAS_WIDTH, ATLAS_HEIGHT, sheepModel, sheepTexture);
                }
                if (!nativeReady) {
                    final String firstFailure = readNativeInitError();
                    // Retry once with a smaller workload only for resource-allocation failures.
                    final boolean retryable = firstFailure.contains("memoria")
                            || firstFailure.contains("buffer")
                            || firstFailure.contains("malla")
                            || firstFailure.contains("OUT_OF_MEMORY")
                            || firstFailure.contains("0x0505");
                    if (retryable && !restoringSession) {
                        Log.w(TAG, "Retrying with conservative graphics settings: " + firstFailure);
                        NativeBridge.nativeSetGraphicsOptions(0, 1, false, fieldOfView, false, false);
                        nativeReady = NativeBridge.nativeInit(displayDensity * hudScale, atlas, ATLAS_WIDTH, ATLAS_HEIGHT, sheepModel, sheepTexture);
                        if (nativeReady) {
                            preferences.edit().putInt("graphics_quality", 0)
                                    .putInt("render_distance", 0)
                                    .putBoolean("water_waves", false)
                                    .putBoolean("contact_shadows", false).apply();
                            Log.w(TAG, "World startup recovered with conservative graphics settings");
                        } else {
                            final String secondFailure = readNativeInitError();
                            notifyError(buildStartupDiagnostic(firstFailure + "\nSegundo intento: " + secondFailure));
                        }
                    } else {
                        notifyError(buildStartupDiagnostic(firstFailure));
                    }
                }
                if (!nativeReady && restoringSession) nativeSessionInitialised = false;
                if (nativeReady) {
                    final boolean leftHandedLayout = preferences.getBoolean("left_handed_controls", false);
                    NativeBridge.nativeSetHudControlLayout(
                            HudControlLayout.load(getContext(), leftHandedLayout));
                    nativeSessionInitialised = true;
                    preferences.edit().putBoolean("achievement_world_entered", true).apply();
                    CrashDiagnostics.mark(getContext(), "NATIVE_INIT_SUCCESS", "native engine returned ready");
                    Log.i(TAG, "Native renderer initialised successfully");
                    notifyProgress("Motor nativo y renderizador iniciados", 3, 3);
                    notifyReady();
                }
            } catch (OutOfMemoryError error) {
                nativeReady = false;
                nativeSessionInitialised = false;
                CrashDiagnostics.mark(getContext(), "JAVA_OUT_OF_MEMORY", error.toString());
                Log.e(TAG, "Not enough Java heap to prepare the Minefade world", error);
                notifyError("Memoria insuficiente al preparar el mundo. Cierra otras aplicaciones y vuelve a intentarlo; el mundo guardado no se elimina.");
            } catch (LinkageError | RuntimeException error) {
                nativeReady = false;
                nativeSessionInitialised = false;
                CrashDiagnostics.mark(getContext(), "NATIVE_INIT_EXCEPTION", error.toString());
                Log.e(TAG, "Native engine is unavailable", error);
                notifyError("No se pudo cargar el motor nativo: " + error.getClass().getSimpleName());
            }
        }

        @Override
        public void onSurfaceChanged(javax.microedition.khronos.opengles.GL10 gl, int width, int height) {
            if (!nativeReady) return;
            try {
                CrashDiagnostics.mark(getContext(), "GL_SURFACE_RESIZED", width + "x" + height);
                NativeBridge.nativeResize(width, height);
            } catch (LinkageError | RuntimeException error) {
                nativeReady = false;
                Log.e(TAG, "Native resize failed", error);
                notifyError("Falló la configuración de la pantalla. Vuelve a intentarlo.");
            }
        }

        @Override
        public void onDrawFrame(javax.microedition.khronos.opengles.GL10 gl) {
            if (!nativeReady) {
                // Always paint a known colour while the Java loading/error surface is visible.
                GLES20.glClearColor(0.035f, 0.055f, 0.08f, 1.0f);
                GLES20.glClear(GLES20.GL_COLOR_BUFFER_BIT | GLES20.GL_DEPTH_BUFFER_BIT);
                return;
            }
            try {
                if (multiplayer != null && multiplayer.isConnected()) {
                    int[] incomingEdits = multiplayer.drainRemoteBlockEdits();
                    if (incomingEdits.length > 0) NativeBridge.nativeApplyRemoteBlockEdits(incomingEdits);
                    NativeBridge.nativeSetRemotePlayers(multiplayer.getRemotePlayerSnapshot());
                } else if (multiplayer != null) {
                    NativeBridge.nativeSetRemotePlayers(new float[0]);
                    // Discard edits while the peer is disconnected, preventing an unbounded queue.
                    NativeBridge.nativeConsumeBlockEdits();
                }
                if (!firstFrameLogged) {
                    CrashDiagnostics.mark(getContext(), "FIRST_NATIVE_FRAME_BEGIN", "calling nativeRender on GL thread");
                }
                NativeBridge.nativeRender();
                if (!firstFrameLogged) {
                    firstFrameLogged = true;
                    CrashDiagnostics.mark(getContext(), "FIRST_NATIVE_FRAME_SUCCESS", "nativeRender returned without Java-side error");
                }
                if (NativeBridge.nativeConsumeChatRequest()) {
                    MinefadeSurfaceView.this.post(() -> {
                        if (MinefadeSurfaceView.this.getContext() instanceof MainActivity) {
                            ((MainActivity) MinefadeSurfaceView.this.getContext()).showCommandDialog();
                        }
                    });
                }
                if (NativeBridge.nativeConsumeEngineFailure()) {
                    nativeReady = false;
                    Log.e(TAG, "Native engine reported a recoverable render failure");
                    notifyError("El motor encontró un error al actualizar el mundo.\nLa sesión se detuvo de forma segura para evitar un cierre inesperado. Vuelve al menú e inténtalo otra vez.");
                    return;
                }
                if (multiplayer != null && multiplayer.isConnected()) {
                    multiplayer.publishLocalState(NativeBridge.nativeGetPlayerState());
                    int[] localEdits = NativeBridge.nativeConsumeBlockEdits();
                    if (localEdits.length > 0) multiplayer.publishBlockEdits(localEdits);
                }
                int soundEvents = NativeBridge.nativeConsumeSoundEvents();
                recordAchievementEvents(soundEvents);
                if (soundEffects != null) soundEffects.playEvents(soundEvents);
            } catch (LinkageError | RuntimeException error) {
                nativeReady = false;
                CrashDiagnostics.mark(getContext(), "NATIVE_RENDER_EXCEPTION", error.toString());
                Log.e(TAG, "Native render failed", error);
                notifyError("El renderizador dejó de responder. Vuelve al menú y reintenta.");
            }
        }
    }
}
