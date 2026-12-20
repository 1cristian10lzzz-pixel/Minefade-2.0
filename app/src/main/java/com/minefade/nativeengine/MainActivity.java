package com.minefade.nativeengine;

import android.app.Activity;
import android.app.ActivityManager;
import android.app.ApplicationExitInfo;
import android.content.ClipData;
import android.content.ClipboardManager;
import android.content.Intent;
import android.net.Uri;
import android.app.AlertDialog;
import android.text.InputType;
import android.widget.EditText;
import android.os.Bundle;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.graphics.Color;
import android.graphics.Typeface;
import android.text.SpannableStringBuilder;
import android.text.Spanned;
import android.text.style.ForegroundColorSpan;
import android.content.res.ColorStateList;
import android.graphics.Bitmap;
import android.graphics.drawable.BitmapDrawable;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.view.Window;
import android.view.WindowManager;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.ProgressBar;
import android.widget.ScrollView;
import android.widget.Button;
import android.widget.TextView;
import android.widget.Toast;

/**
 * Activity lifecycle and native engine host.
 *
 * The home screen is shown before loading any native library or creating EGL.
 * This prevents a missing GL resource/library from presenting as a blank screen.
 */
public final class MainActivity extends Activity {
    private static final long ENGINE_TIMEOUT_MS = 45000L;

    private FrameLayout root;
    private MinefadeHomeScreen homeScreen;
    private MinefadeSurfaceView surfaceView;
    private SoundEffects soundEffects;
    private LanMultiplayerService lanMultiplayer;
    private FrameLayout loadingOverlay;
    private ProgressBar loadingProgress;
    private TextView loadingProgressLabel;
    private FrameLayout gameContainer;
    private FrameLayout fallbackOverlay;
    private View fallbackPad;
    private View fallbackQuickbarContainer;
    private View fallbackTopbar;
    private View fallbackMinimapContainer;
    private View fallbackVitalsContainer;
    private HudControlLayoutEditor hudLayoutEditor;
    private final TextView[] fallbackQuickbarSlots = new TextView[9];
    private final View[] fallbackQuickbarViews = new View[9];
    private final View[] fallbackMovementViews = new View[4];
    private final java.util.HashMap<Integer, FallbackPointerState> fallbackPointers = new java.util.HashMap<>();
    private View fallbackCrouchView;
    private View fallbackJumpView;
    private View fallbackInventoryView;
    private View fallbackPerspectiveView;
    private View fallbackPauseView;
    private TextView fallbackStatsLabel;
    private TextView fallbackMinimapLabel;
    private TextView fallbackMinimapCoords;
    private TextView fallbackTargetLabel;
    private TextView fallbackLevelLabel;
    private TextView fallbackArmorLabel;
    private ProgressBar fallbackHealthBar;
    private ProgressBar fallbackHungerBar;
    private ProgressBar fallbackXpBar;
    private final java.util.ArrayList<String> chatMessages = new java.util.ArrayList<>();
    private TextView activeChatHistory;
    private TextView commandButton;
    private ScrollView activeChatScroll;
    private final Runnable progressionRefresh = new Runnable() {
        @Override public void run() {
            if (!activityResumed || !engineReady || surfaceView == null) return;
            surfaceView.requestProgressionSnapshot(MainActivity.this::updateProgressionPreferences);
            mainHandler.postDelayed(this, 1000L);
        }
    };
    private final Runnable fallbackQuickbarRefresh = new Runnable() {
        @Override public void run() {
            if (fallbackOverlay == null || surfaceView == null || !engineReady) return;
            surfaceView.requestQuickbarSnapshot(MainActivity.this::updateFallbackQuickbar);
            mainHandler.postDelayed(this, 650L);
        }
    };
    private final Runnable fallbackHudRefresh = new Runnable() {
        @Override public void run() {
            if (fallbackOverlay == null || surfaceView == null || !engineReady) return;
            surfaceView.requestHudSnapshot(MainActivity.this::updateFallbackHudSnapshot);
            mainHandler.postDelayed(this, 250L);
        }
    };
    private static final class FallbackPointerState {
        int holdAction = -1;
        int clickTag = 0;
        View target;
        boolean camera;
        float lastX;
        float lastY;
    }

    private static final int FALLBACK_TAG_INVENTORY = -101;
    private static final int FALLBACK_TAG_PAUSE = -102;
    private static final int FALLBACK_TAG_PERSPECTIVE = -103;
    private static final int FALLBACK_TAG_MINIMAP = -104;
    private static final int FALLBACK_TAG_CHAT = -105;
    private static final int FALLBACK_TAG_QUICKBAR_BASE = -200;

    private String previousExitDiagnostic;
    private WorldManager.WorldInfo requestedWorld;
    private WorldManager.WorldInfo pendingWorldExport;
    private WorldManager worldManager;
    private final Handler mainHandler = new Handler(Looper.getMainLooper());
    private boolean engineReady;
    private boolean activityResumed;
    private boolean saveFailurePending;
    private boolean requestedMultiplayer;
    private int requestedPlayerSlot;
    private final Runnable exitPoll = new Runnable() {
        @Override public void run() {
            if (surfaceView == null || isFinishing()) return;
            try {
                if (NativeBridge.nativeConsumeExitRequest()) {
                    // Save & Exit returns to the in-app world selector. Do not
                    // finish the Activity: that would close Minefade completely.
                    showHome();
                    return;
                }
                if (NativeBridge.nativeConsumeHudLayoutEditRequest()) {
                    showHudLayoutEditor();
                }
            } catch (LinkageError | RuntimeException error) {
                android.util.Log.e("Minefade", "Exit polling failed", error);
            }
            mainHandler.postDelayed(this, 200L);
        }
    };
    private final Runnable engineTimeout = () -> {
        if (!engineReady && surfaceView != null) {
            showEngineError("No se pudo completar el arranque del mundo.",
                    "Android no terminó de crear la superficie gráfica dentro del tiempo esperado. Comprueba que el dispositivo admite OpenGL ES 3.0 y que hay memoria disponible. Puedes reintentar; tus mundos no se eliminan.");
        }
    };

    private static final class TombstoneProtoReader {
        private final byte[] data;
        private final int limit;
        private int position;

        TombstoneProtoReader(byte[] data) {
            this(data, 0, data.length);
        }

        private TombstoneProtoReader(byte[] data, int start, int end) {
            this.data = data;
            this.position = start;
            this.limit = end;
        }

        boolean hasRemaining() { return position < limit; }

        int readTag() {
            if (!hasRemaining()) return 0;
            long tag = readVarint();
            if (tag == 0L || tag > Integer.MAX_VALUE) {
                throw new IllegalArgumentException("Invalid tombstone protobuf tag");
            }
            return (int) tag;
        }

        long readVarint() {
            long value = 0L;
            for (int shift = 0; shift < 64; shift += 7) {
                if (position >= limit) throw new IllegalArgumentException("Truncated protobuf varint");
                int next = data[position++] & 0xff;
                value |= ((long) (next & 0x7f)) << shift;
                if ((next & 0x80) == 0) return value;
            }
            throw new IllegalArgumentException("Oversized protobuf varint");
        }

        private int readLength() {
            long length = readVarint();
            if (length < 0L || length > (long) (limit - position)) {
                throw new IllegalArgumentException("Invalid protobuf field length");
            }
            return (int) length;
        }

        String readString() {
            int length = readLength();
            String value = new String(data, position, length,
                    java.nio.charset.StandardCharsets.UTF_8);
            position += length;
            return value;
        }

        TombstoneProtoReader readMessage() {
            int length = readLength();
            int start = position;
            position += length;
            return new TombstoneProtoReader(data, start, start + length);
        }

        void skipField(int tag) {
            final int wireType = tag & 7;
            final int fieldNumber = tag >>> 3;
            switch (wireType) {
                case 0: readVarint(); return;
                case 1:
                    if (limit - position < 8) throw new IllegalArgumentException("Truncated fixed64");
                    position += 8; return;
                case 2:
                    int length = readLength();
                    position += length; return;
                case 3:
                    // Tolerate deprecated protobuf groups used by OEM extensions.
                    while (hasRemaining()) {
                        int nestedTag = readTag();
                        if ((nestedTag & 7) == 4) {
                            if ((nestedTag >>> 3) != fieldNumber) {
                                throw new IllegalArgumentException("Mismatched protobuf end-group");
                            }
                            return;
                        }
                        skipField(nestedTag);
                    }
                    throw new IllegalArgumentException("Unterminated protobuf group");
                case 4: return;
                case 5:
                    if (limit - position < 4) throw new IllegalArgumentException("Truncated fixed32");
                    position += 4; return;
                default: throw new IllegalArgumentException("Unsupported protobuf wire type");
            }
        }
    }

    private static String parseTombstoneSignal(TombstoneProtoReader reader) {
        int number = 0;
        int code = 0;
        String name = "";
        String codeName = "";
        boolean hasFaultAddress = false;
        long faultAddress = 0L;
        while (reader.hasRemaining()) {
            int tag = reader.readTag();
            int field = tag >>> 3;
            int wire = tag & 7;
            if (field == 1 && wire == 0) number = (int) reader.readVarint();
            else if (field == 2 && wire == 2) name = reader.readString();
            else if (field == 3 && wire == 0) code = (int) reader.readVarint();
            else if (field == 4 && wire == 2) codeName = reader.readString();
            else if (field == 8 && wire == 0) hasFaultAddress = reader.readVarint() != 0L;
            else if (field == 9 && wire == 0) faultAddress = reader.readVarint();
            else reader.skipField(tag);
        }
        if (name.isEmpty()) name = "señal " + number;
        return name + " (" + number + "), código " + code
                + (codeName.isEmpty() ? "" : " / " + codeName)
                + (hasFaultAddress ? ", dirección de fallo 0x" + Long.toHexString(faultAddress) : "");
    }

    private static String parseTombstoneFrame(TombstoneProtoReader reader, int index) {
        String function = "";
        String file = "";
        long pc = 0L;
        long sp = 0L;
        long relativePc = 0L;
        long offset = 0L;
        String buildId = "";
        while (reader.hasRemaining()) {
            int tag = reader.readTag();
            int field = tag >>> 3;
            int wire = tag & 7;
            if (field == 1 && wire == 0) relativePc = reader.readVarint();
            else if (field == 2 && wire == 0) pc = reader.readVarint();
            else if (field == 3 && wire == 0) sp = reader.readVarint();
            else if (field == 4 && wire == 2) function = reader.readString();
            else if (field == 5 && wire == 0) offset = reader.readVarint();
            else if (field == 6 && wire == 2) file = reader.readString();
            else if (field == 8 && wire == 2) buildId = reader.readString();
            else reader.skipField(tag);
        }
        if (function.isEmpty() && file.isEmpty()) return "";
        StringBuilder frame = new StringBuilder();
        frame.append("  #").append(index).append(' ');
        frame.append(function.isEmpty() ? file : function);
        if (offset != 0L) frame.append("+0x").append(Long.toHexString(offset));
        if (!file.isEmpty() && !file.equals(function)) frame.append(" (").append(file).append(')');
        if (pc != 0L) frame.append(" [pc=0x").append(Long.toHexString(pc)).append(']');
        if (sp != 0L) frame.append(" [sp=0x").append(Long.toHexString(sp)).append(']');
        if (relativePc != 0L) frame.append(" [rel_pc=0x").append(Long.toHexString(relativePc)).append(']');
        if (!buildId.isEmpty()) frame.append(" [build-id=").append(buildId).append(']');
        return frame.toString();
    }

    private static String parseTombstoneRegister(TombstoneProtoReader reader) {
        String name = "";
        long value = 0L;
        while (reader.hasRemaining()) {
            int tag = reader.readTag();
            int field = tag >>> 3;
            int wire = tag & 7;
            if (field == 1 && wire == 2) name = reader.readString();
            else if (field == 2 && wire == 0) value = reader.readVarint();
            else reader.skipField(tag);
        }
        return name.isEmpty() ? "" : "  " + name + "=0x" + Long.toHexString(value) + "\n";
    }

    private static String parseTombstoneThread(TombstoneProtoReader reader, boolean signalThread) {
        int tid = 0;
        String name = "";
        java.util.ArrayList<String> registers = new java.util.ArrayList<>();
        java.util.ArrayList<String> frames = new java.util.ArrayList<>();
        java.util.ArrayList<String> notes = new java.util.ArrayList<>();
        while (reader.hasRemaining()) {
            int tag = reader.readTag();
            int field = tag >>> 3;
            int wire = tag & 7;
            if (field == 1 && wire == 0) tid = (int) reader.readVarint();
            else if (field == 2 && wire == 2) name = reader.readString();
            else if (field == 3 && wire == 2) {
                String register = parseTombstoneRegister(reader.readMessage());
                if (!register.isEmpty()) registers.add(register);
            } else if (field == 4 && wire == 2) {
                String frame = parseTombstoneFrame(reader.readMessage(), frames.size());
                if (!frame.isEmpty()) frames.add(frame);
            } else if (field == 7 && wire == 2) notes.add(reader.readString());
            else if (field == 9 && wire == 2) notes.add("ELF no legible: " + reader.readString());
            else reader.skipField(tag);
        }
        // Keep the crashing thread even when Android could not recover its registers
        // or unwind its stack. Without this, the report showed the crashing TID in
        // the header but silently omitted the only thread needed for symbolication.
        if (frames.isEmpty() && registers.isEmpty() && !signalThread) return "";
        StringBuilder result = new StringBuilder();
        result.append("Hilo ").append(tid);
        if (signalThread) result.append(" [HILO QUE RECIBIÓ LA SEÑAL]");
        if (!name.isEmpty()) result.append(" (").append(name).append(')');
        result.append(":\n");
        for (String register : registers) result.append(register);
        if (frames.isEmpty() && registers.isEmpty()) {
            result.append("  Nota: Android identificó este hilo como receptor de la señal, pero no incluyó registros ni marcos de pila.\n");
        }
        for (String note : notes) result.append("  Nota: ").append(note).append('\n');
        for (String frame : frames) result.append(frame).append('\n');
        return result.toString();
    }

    private static String parseTombstoneMapping(TombstoneProtoReader reader) {
        long begin = 0L;
        long end = 0L;
        long offset = 0L;
        String name = "";
        String buildId = "";
        while (reader.hasRemaining()) {
            int tag = reader.readTag();
            int field = tag >>> 3;
            int wire = tag & 7;
            if (field == 1 && wire == 0) begin = reader.readVarint();
            else if (field == 2 && wire == 0) end = reader.readVarint();
            else if (field == 3 && wire == 0) offset = reader.readVarint();
            else if (field == 7 && wire == 2) name = reader.readString();
            else if (field == 8 && wire == 2) buildId = reader.readString();
            else reader.skipField(tag);
        }
        if (name.isEmpty()) return "";
        if (!(name.contains("libminefade_native") || name.contains("libGLES")
                || name.contains("libEGL") || name.contains("libvulkan")
                || name.contains("libhwui") || name.contains("libutils")
                || name.contains("libbinder") || name.contains("liblog")
                || name.endsWith("/libc.so") || name.contains("libandroid_runtime")
                || name.contains("/libart.so"))) return "";
        return "  " + name + " [0x" + Long.toHexString(begin) + "-0x"
                + Long.toHexString(end) + ", offset=0x" + Long.toHexString(offset)
                + (buildId.isEmpty() ? "" : ", build-id=" + buildId) + "]";
    }

    private static String parseTombstoneCause(TombstoneProtoReader reader) {
        String message = "";
        while (reader.hasRemaining()) {
            int tag = reader.readTag();
            int field = tag >>> 3;
            int wire = tag & 7;
            if (field == 1 && wire == 2) message = reader.readString();
            else reader.skipField(tag);
        }
        return message;
    }

    private static int parseTombstoneProto(TombstoneProtoReader reader, StringBuilder output) {
        int recognized = 0;
        int architecture = -1;
        long pid = 0L;
        long tid = 0L;
        String fingerprint = "";
        String timestamp = "";
        String abortMessage = "";
        String signal = "";
        java.util.ArrayList<String> commands = new java.util.ArrayList<>();
        java.util.ArrayList<String> causes = new java.util.ArrayList<>();
        java.util.ArrayList<String> threads = new java.util.ArrayList<>();
        java.util.ArrayList<String> mappings = new java.util.ArrayList<>();
        while (reader.hasRemaining()) {
            int tag = reader.readTag();
            int field = tag >>> 3;
            int wire = tag & 7;
            if (field == 1 && wire == 0) { architecture = (int) reader.readVarint(); recognized++; }
            else if (field == 2 && wire == 2) { fingerprint = reader.readString(); recognized++; }
            else if (field == 3 && wire == 2) { reader.readString(); recognized++; }
            else if (field == 4 && wire == 2) { timestamp = reader.readString(); recognized++; }
            else if (field == 5 && wire == 0) { pid = reader.readVarint(); recognized++; }
            else if (field == 6 && wire == 0) { tid = reader.readVarint(); recognized++; }
            else if (field == 9 && wire == 2) { commands.add(reader.readString()); recognized++; }
            else if (field == 10 && wire == 2) { signal = parseTombstoneSignal(reader.readMessage()); recognized++; }
            else if (field == 14 && wire == 2) { abortMessage = reader.readString(); recognized++; }
            else if (field == 15 && wire == 2) {
                String cause = parseTombstoneCause(reader.readMessage());
                if (!cause.isEmpty()) causes.add(cause);
                recognized++;
            } else if (field == 16 && wire == 2) {
                TombstoneProtoReader entry = reader.readMessage();
                long threadMapId = 0L;
                while (entry.hasRemaining()) {
                    int entryTag = entry.readTag();
                    int entryField = entryTag >>> 3;
                    int entryWire = entryTag & 7;
                    if (entryField == 1 && entryWire == 0) threadMapId = entry.readVarint();
                    else if (entryField == 2 && entryWire == 2) {
                        String thread = parseTombstoneThread(entry.readMessage(), threadMapId == tid);
                        if (!thread.isEmpty()) threads.add(thread);
                    } else entry.skipField(entryTag);
                }
                recognized++;
            } else if (field == 17 && wire == 2) {
                String mapping = parseTombstoneMapping(reader.readMessage());
                if (!mapping.isEmpty() && mappings.size() < 16) mappings.add(mapping);
                recognized++;
            } else reader.skipField(tag);
        }
        if (recognized == 0) return 0;
        output.append("Tombstone Android nativo\n");
        if (architecture >= 0) {
            String[] names = {"ARM32", "ARM64", "x86", "x86_64", "RISC-V 64"};
            output.append("ABI: ").append(architecture < names.length ? names[architecture] : "desconocida").append('\n');
        }
        if (!timestamp.isEmpty()) output.append("Hora del tombstone: ").append(timestamp).append('\n');
        if (pid != 0L) output.append("PID: ").append(pid).append('\n');
        if (tid != 0L) output.append("TID que recibió la señal: ").append(tid).append('\n');
        if (!fingerprint.isEmpty()) output.append("Android build: ").append(fingerprint).append('\n');
        if (!signal.isEmpty()) output.append("Señal: ").append(signal).append('\n');
        if (!abortMessage.isEmpty()) output.append("Abort message: ").append(abortMessage).append('\n');
        for (String command : commands) output.append("Proceso: ").append(command).append('\n');
        for (String cause : causes) output.append("Causa: ").append(cause).append('\n');
        for (String thread : threads) output.append(thread);
        if (!mappings.isEmpty()) {
            output.append("Mapeos relevantes para símbolos:\n");
            for (String mapping : mappings) output.append(mapping).append('\n');
        }
        return recognized;
    }

    private static String decodeNativeTrace(byte[] bytes) {
        if (bytes == null || bytes.length == 0) return "";
        StringBuilder decoded = new StringBuilder();
        try {
            if (parseTombstoneProto(new TombstoneProtoReader(bytes), decoded) > 0) {
                return decoded.toString();
            }
        } catch (RuntimeException ignored) {
            // Some Android releases wrap the tombstone bytes in a header message.
        }
        try {
            TombstoneProtoReader wrapper = new TombstoneProtoReader(bytes);
            while (wrapper.hasRemaining()) {
                int tag = wrapper.readTag();
                int field = tag >>> 3;
                int wire = tag & 7;
                if (field == 1 && wire == 2) {
                    StringBuilder inner = new StringBuilder();
                    if (parseTombstoneProto(wrapper.readMessage(), inner) > 0) return inner.toString();
                } else wrapper.skipField(tag);
            }
        } catch (RuntimeException ignored) {
            // Fall through to the readable-text compatibility path.
        }
        String text = new String(bytes, java.nio.charset.StandardCharsets.UTF_8);
        // Tombstone protobuf is binary and may decode to mostly printable Unicode.
        // Never treat a protobuf header as UTF-8 just because replacement glyphs are printable.
        boolean readable = bytes.length > 0 && bytes[0] != 0x08 && bytes[0] != 0x0a;
        for (int i = 0; readable && i < text.length(); i++) {
            char ch = text.charAt(i);
            if (ch == '\u0000' || ch == '\ufffd'
                    || (ch < 0x20 && ch != '\n' && ch != '\r' && ch != '\t')) readable = false;
        }
        if (readable) return text;
        StringBuilder headerHex = new StringBuilder();
        final char[] hexDigits = "0123456789ABCDEF".toCharArray();
        for (int i = 0; i < Math.min(bytes.length, 48); i++) {
            int value = bytes[i] & 0xff;
            if (i > 0) headerHex.append(' ');
            headerHex.append(hexDigits[value >>> 4]).append(hexDigits[value & 0x0f]);
        }
        return "Android entregó un tombstone protobuf de " + bytes.length
                + " bytes, pero su esquema no pudo decodificarse en este dispositivo."
                + "\nCabecera hexadecimal: " + headerHex;
    }

    private void logPreviousProcessExit() {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R) return;
        ActivityManager manager = (ActivityManager) getSystemService(ACTIVITY_SERVICE);
        if (manager == null) return;
        try {
            java.util.List<ApplicationExitInfo> exits =
                    manager.getHistoricalProcessExitReasons(getPackageName(), 0, 8);
            ApplicationExitInfo latestFailure = null;
            for (ApplicationExitInfo exit : exits) {
                final int reason = exit.getReason();
                final boolean reportable = reason == ApplicationExitInfo.REASON_CRASH
                        || reason == ApplicationExitInfo.REASON_CRASH_NATIVE
                        || reason == ApplicationExitInfo.REASON_ANR
                        || reason == ApplicationExitInfo.REASON_LOW_MEMORY
                        || reason == ApplicationExitInfo.REASON_SIGNALED
                        || reason == ApplicationExitInfo.REASON_EXCESSIVE_RESOURCE_USAGE;
                if (reportable && (latestFailure == null
                        || exit.getTimestamp() > latestFailure.getTimestamp())) {
                    latestFailure = exit;
                }
            }
            if (latestFailure == null) return;

            StringBuilder diagnostic = new StringBuilder(1024);
            diagnostic.append("La ejecución anterior terminó de forma inesperada.\n")
                    .append("Motivo Android: ").append(latestFailure.getReason()).append("\n")
                    .append("Código de salida: ").append(latestFailure.getStatus()).append("\n")
                    .append("Descripción: ").append(latestFailure.getDescription()).append("\n")
                    .append("Fecha (ms): ").append(latestFailure.getTimestamp())
                    .append("\nEtiqueta: MinefadeCrashReport");

            // Include the OS tombstone/ANR trace in the same text the user copies.
            // The previous report showed only signal 11 and hid the native stack
            // that identifies the exact library and instruction that failed.
            String nativeTrace = "";
            try (java.io.InputStream trace = latestFailure.getTraceInputStream()) {
                if (trace != null) {
                    java.io.ByteArrayOutputStream captured = new java.io.ByteArrayOutputStream();
                    byte[] buffer = new byte[8192];
                    int total = 0;
                    int read;
                    // Tombstones contain every thread and may exceed 64 KiB on Android 12.
                    // Truncating the protobuf makes the parser fall back to unreadable binary text.
                    final int maxTraceBytes = 4 * 1024 * 1024;
                    while (total < maxTraceBytes && (read = trace.read(buffer, 0,
                            Math.min(buffer.length, maxTraceBytes - total))) > 0) {
                        captured.write(buffer, 0, read);
                        total += read;
                    }
                    nativeTrace = decodeNativeTrace(captured.toByteArray());
                    if (total >= maxTraceBytes) {
                        nativeTrace += "\n[La traza alcanzó el límite de 4 MiB y puede estar incompleta.]";
                    }
                }
            } catch (Exception traceError) {
                android.util.Log.w("MinefadeCrashReport",
                        "Previous exit trace unavailable", traceError);
            }
            if (!nativeTrace.trim().isEmpty()) {
                diagnostic.append("\n\n----- TRAZA NATIVA / ANR -----\n").append(nativeTrace);
            } else {
                diagnostic.append("\n\nAndroid no proporcionó una traza para este cierre.");
            }
            diagnostic.append("\\n\\n----- ETAPAS INTERNAS DE MINEFADE -----\\n")
                    .append(CrashDiagnostics.report(this));
            previousExitDiagnostic = diagnostic.toString();
            android.util.Log.e("MinefadeCrashReport", previousExitDiagnostic);
        } catch (RuntimeException error) {
            android.util.Log.w("MinefadeCrashReport",
                    "Could not read Android process exit history", error);
        }
    }

    @Override
    protected void onCreate(Bundle savedInstanceState) {
        super.onCreate(savedInstanceState);
        logPreviousProcessExit();
        requestWindowFeature(Window.FEATURE_NO_TITLE);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        getWindow().setBackgroundDrawable(new GradientDrawable(
                GradientDrawable.Orientation.TL_BR,
                new int[]{0xff211a16, 0xff33271e, 0xff211a16}));
        getWindow().setStatusBarColor(0xff211a16);
        getWindow().setNavigationBarColor(0xff191411);
        applyImmersiveMode();

        root = new FrameLayout(this);
        root.setBackgroundColor(0xff211a16);
        setContentView(root);
        soundEffects = new SoundEffects(this);
        worldManager = new WorldManager(this);
        lanMultiplayer = new LanMultiplayerService(this);

        // Deliberately do not touch NativeBridge here. The menu must still work
        // if the native library is missing on a device or an ABI is unsupported.
        showHome();
        if (previousExitDiagnostic != null) {
            new AlertDialog.Builder(this)
                    .setTitle("Diagnóstico del cierre anterior")
                    .setMessage(previousExitDiagnostic + "\n\nCopia este texto y envíalo para identificar el fallo.")
                    .setNegativeButton("COPIAR", (dialog, which) -> {
                        ClipboardManager clipboard = (ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
                        if (clipboard != null) {
                            clipboard.setPrimaryClip(ClipData.newPlainText(
                                    "Minefade crash diagnostic", previousExitDiagnostic));
                            Toast.makeText(this, "Diagnóstico copiado", Toast.LENGTH_SHORT).show();
                        }
                    })
                    .setPositiveButton("CERRAR", null)
                    .show();
        }
    }

    private void applyImmersiveMode() {
        getWindow().getDecorView().setSystemUiVisibility(
                View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY |
                View.SYSTEM_UI_FLAG_FULLSCREEN |
                View.SYSTEM_UI_FLAG_HIDE_NAVIGATION |
                View.SYSTEM_UI_FLAG_LAYOUT_STABLE |
                View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN |
                View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION);
    }

    private void saveCurrentWorldPreview() {
        if (surfaceView == null || requestedWorld == null || !engineReady) return;
        java.io.File worldFile = new java.io.File(requestedWorld.getPath());
        java.io.File worldDirectory = worldFile.getParentFile();
        if (worldDirectory == null) return;
        java.io.File preview = new java.io.File(worldDirectory, "world-preview.jpg");
        if (!surfaceView.captureWorldPreview(preview)) {
            android.util.Log.w("Minefade", "World thumbnail was not updated for " + requestedWorld.name);
        }
    }

    private void showHome() {
        mainHandler.removeCallbacks(progressionRefresh);
        mainHandler.removeCallbacks(engineTimeout);
        mainHandler.removeCallbacks(exitPoll);
        mainHandler.removeCallbacks(fallbackQuickbarRefresh);
        mainHandler.removeCallbacks(fallbackHudRefresh);
        clearFallbackPointerStates();
        if (surfaceView != null) {
            saveCurrentWorldPreview();
            try {
                if (!surfaceView.pauseNativeEngine()) {
                    surfaceView.resumeNativeEngine();
                    if (engineReady) mainHandler.post(exitPoll);
                    Toast.makeText(this,
                            "No se pudo confirmar el guardado. La partida sigue abierta; libera espacio e inténtalo otra vez.",
                            Toast.LENGTH_LONG).show();
                    return;
                }
                surfaceView.onPause();
            } catch (RuntimeException error) {
                android.util.Log.w("Minefade", "Could not pause surface while returning home", error);
                surfaceView.resumeNativeEngine();
                if (engineReady) mainHandler.post(exitPoll);
                Toast.makeText(this, "No se pudo guardar la partida. No se cerró el mundo.", Toast.LENGTH_LONG).show();
                return;
            }
        }
        engineReady = false;
        loadingOverlay = null;
        loadingProgress = null;
        loadingProgressLabel = null;
        surfaceView = null;
        gameContainer = null;
        fallbackOverlay = null;
        fallbackStatsLabel = null;
        fallbackMinimapLabel = null;
        fallbackMinimapCoords = null;
        commandButton = null;
        activeChatHistory = null;
        activeChatScroll = null;
        java.util.Arrays.fill(fallbackQuickbarSlots, null);
        root.removeAllViews();

        if (lanMultiplayer != null) {
            lanMultiplayer.close();
            lanMultiplayer = new LanMultiplayerService(this);
        }
        homeScreen = new MinefadeHomeScreen(this, new MinefadeHomeScreen.Listener() {
            @Override public void onPlay() {
                java.util.List<WorldManager.WorldInfo> worlds = worldManager.listWorlds();
                if (worlds.isEmpty()) {
                    WorldManager.WorldInfo created = worldManager.createWorld("Mi mundo", System.currentTimeMillis(),
                            WorldManager.SURVIVAL, false, true);
                    if (created != null) startWorld(created);
                } else startWorld(worlds.get(0));
            }
            @Override public void onPlayWorld(WorldManager.WorldInfo world) { startWorld(world); }
            @Override public void onExportWorld(WorldManager.WorldInfo world) { beginWorldExport(world); }
            @Override public void onCreateWorld(WorldManager.WorldInfo world) { startWorld(world); }
            @Override public void onHostWorldMultiplayer(WorldManager.WorldInfo world) { startLanHost(world); }
            @Override public void onImportMod() { pickModFile(); }
            @Override public void onImportShader() { pickShaderFile(); }
            @Override public void onHostMultiplayer() { startLanHost(); }
            @Override public void onSearchMultiplayer() { searchLanGames(); }
            @Override public void onJoinMultiplayer(LanMultiplayerService.GameInfo game) { joinLanGame(game); }
        }, this::playMenuClick);
        root.addView(homeScreen, new FrameLayout.LayoutParams(
                FrameLayout.LayoutParams.MATCH_PARENT, FrameLayout.LayoutParams.MATCH_PARENT));
        applyImmersiveMode();
    }

    private void playMenuClick() {
        if (soundEffects != null) soundEffects.playMenuClick();
    }

    private void startGame() {
        startGame(false, 0);
    }

    private void startWorld(WorldManager.WorldInfo world) {
        if (world == null) return;
        worldManager.markPlayed(world);
        String compatibility = new ModManager(this).pinOrCompareWorldMods(world.getPath());
        if (compatibility != null && !compatibility.isEmpty()) {
            Toast.makeText(this, compatibility, Toast.LENGTH_LONG).show();
        }
        if (world.multiplayerEnabled) startLanHost(world);
        else startGame(false, 0, world);
    }

    private void startGame(boolean multiplayer, int playerSlot) {
        startGame(multiplayer, playerSlot, null);
    }

    private void startGame(boolean multiplayer, int playerSlot, WorldManager.WorldInfo world) {
        CrashDiagnostics.mark(this, "WORLD_START_REQUESTED",
                world == null ? "new/default world session" : "world=" + world.name
                        + ", multiplayer=" + multiplayer);
        if (soundEffects != null) soundEffects.reloadModSoundOverrides();
        mainHandler.removeCallbacks(progressionRefresh);
        mainHandler.removeCallbacks(engineTimeout);
        mainHandler.removeCallbacks(exitPoll);
        if (surfaceView != null) {
            saveCurrentWorldPreview();
            try {
                if (!surfaceView.pauseNativeEngine()) {
                    surfaceView.resumeNativeEngine();
                    if (engineReady) mainHandler.post(exitPoll);
                    Toast.makeText(this,
                            "No se pudo guardar el mundo actual. No se cambiará de partida para proteger tus datos.",
                            Toast.LENGTH_LONG).show();
                    return;
                }
                surfaceView.onPause();
            } catch (RuntimeException error) {
                android.util.Log.e("Minefade", "World transition aborted because the current save could not be confirmed", error);
                surfaceView.resumeNativeEngine();
                if (engineReady) mainHandler.post(exitPoll);
                Toast.makeText(this, "No se pudo guardar la partida actual. Inténtalo otra vez.", Toast.LENGTH_LONG).show();
                return;
            }
        }
        root.removeAllViews();
        homeScreen = null;
        surfaceView = null;
        loadingOverlay = null;
        fallbackOverlay = null;
        engineReady = false;

        showLoading("PREPARANDO MINEFADE", "Comprobando el motor gráfico y los recursos…");

        requestedMultiplayer = multiplayer;
        requestedPlayerSlot = Math.max(0, Math.min(31, playerSlot));
        requestedWorld = world;

        // Native setup now happens on the GLSurfaceView thread immediately before
        // nativeInit. This keeps all Engine/JNI state changes serialised with GL.
        String worldPath = world == null ? getFilesDir().getAbsolutePath() : world.getPath();
        long worldSeed = world == null ? 0x4D464445L : world.seed;
        int gameMode = world == null ? WorldManager.SURVIVAL : world.gameMode;
        boolean allowCheats = world != null && world.allowCheats;
        boolean starterChest = world != null && world.starterChest;
        boolean flatWorld = world != null && world.flatWorld;
        int difficulty = world == null ? 2 : world.difficulty;
        boolean generateStructures = world == null || world.generateStructures;
        String modsPath = new java.io.File(getFilesDir(), "mods").getAbsolutePath();
        surfaceView = new MinefadeSurfaceView(this, soundEffects,
                getResources().getDisplayMetrics().density,
                multiplayer, requestedPlayerSlot, worldPath, modsPath, worldSeed,
                gameMode, allowCheats, starterChest, flatWorld, difficulty, generateStructures,
                multiplayer ? lanMultiplayer : null,
                new MinefadeSurfaceView.InitializationListener() {
                    @Override public void onEngineProgress(String stage, int completed, int total) {
                        updateLoadingProgress(stage, completed, total);
                    }

                    @Override public void onEngineReady() {
                        updateLoadingProgress("Mundo listo", 3, 3);
                        engineReady = true;
                        if (gameContainer != null) {
                            gameContainer.setContentDescription("Minefade: partida lista");
                            gameContainer.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
                        }
                        CrashDiagnostics.mark(MainActivity.this, "WORLD_ENTRY_READY",
                                "native renderer and gameplay reported ready");
                        android.util.Log.i("MinefadeWorldEntry", "WORLD_ENTRY_READY");
                        mainHandler.removeCallbacks(engineTimeout);
                        mainHandler.postDelayed(exitPoll, 200L);
                        mainHandler.removeCallbacks(progressionRefresh);
                        mainHandler.post(progressionRefresh);
                        hideLoadingOverlay();
                        if (surfaceView != null && !surfaceView.isNativeHudAvailable()) {
                            android.util.Log.e("Minefade", "RmlUi unavailable; installing Android touch fallback: "
                                    + surfaceView.nativeHudDiagnostic());
                            // The fallback overlay owns the single CHAT entry in its top bar.
                            if (commandButton != null) commandButton.setVisibility(View.GONE);
                            showFallbackTouchControls();
                            String hudDiagnostic = surfaceView.nativeHudDiagnostic();
                            if (hudDiagnostic == null) hudDiagnostic = "";
                            hudDiagnostic = hudDiagnostic.replace('\n', ' ');
                            if (hudDiagnostic.length() > 150)
                                hudDiagnostic = hudDiagnostic.substring(0, 150) + "…";
                            Toast.makeText(MainActivity.this,
                                    "HUD Android completo activado. " + hudDiagnostic,
                                    Toast.LENGTH_LONG).show();
                        } else if (commandButton != null) {
                            commandButton.setVisibility(View.GONE);
                        }
                    }

                    @Override public void onEngineError(String message) {
                        engineReady = false;
                        if (gameContainer != null) {
                            gameContainer.setContentDescription("Minefade: error al cargar la partida");
                            gameContainer.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
                        }
                        CrashDiagnostics.mark(MainActivity.this, "WORLD_ENTRY_ERROR", message);
                        android.util.Log.e("MinefadeWorldEntry", "WORLD_ENTRY_ERROR: " + message);
                        showEngineError("No se pudo iniciar el mundo.", message);
                    }
                });
        gameContainer = new FrameLayout(this);
        gameContainer.setContentDescription("Minefade: cargando partida");
        gameContainer.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_YES);
        gameContainer.addView(surfaceView, new FrameLayout.LayoutParams(-1, -1));
        // Compact icon-only chat entry: keep the real command dialog available
        // without the oversized text banner covering the world view.
        commandButton = statusButton("✉", false);
        commandButton.setTextSize(17);
        commandButton.setVisibility(View.GONE);
        FrameLayout.LayoutParams commandParams = new FrameLayout.LayoutParams(dp(38), dp(38),
                Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        commandParams.topMargin = dp(8);
        gameContainer.addView(commandButton, commandParams);
        commandButton.setContentDescription("Abrir chat y comandos");
        commandButton.setOnClickListener(v -> showCommandDialog());
        root.addView(gameContainer, new FrameLayout.LayoutParams(-1, -1));
        // The GL view is created lazily after Activity.onResume(). Activate it now:
        // otherwise GLSurfaceView remains paused and onSurfaceCreated() never runs.
        if (activityResumed) {
            surfaceView.onResume();
            android.util.Log.i("Minefade", "Activated newly-created GL surface");
        }
        if (loadingOverlay != null) root.bringChildToFront(loadingOverlay);
        mainHandler.postDelayed(engineTimeout, ENGINE_TIMEOUT_MS);
        applyImmersiveMode();
    }

    /**
     * Emergency Android-native controls used only when the RmlUi HUD could not
     * initialise. The world stays open and continues to receive touches on the
     * GL thread; this is a recovery path, not a replacement for the normal HUD.
     */
    private void showFallbackTouchControls() {
        if (gameContainer == null || surfaceView == null || fallbackOverlay != null) return;
        boolean leftHanded = getSharedPreferences("minefade_ui", MODE_PRIVATE)
                .getBoolean("left_handed_controls", false);
        fallbackPointers.clear();
        FrameLayout overlay = new FrameLayout(this);
        overlay.setClipChildren(false);
        overlay.setClipToPadding(false);
        overlay.setBackgroundColor(Color.TRANSPARENT);
        overlay.setClickable(true);
        overlay.setFocusable(false);
        if (commandButton != null) commandButton.setVisibility(View.GONE);

        // RmlUi safe-document fallback must keep the requested FPS counter and live minimap.
        LinearLayout fallbackTelemetry = new LinearLayout(this);
        fallbackTelemetry.setOrientation(LinearLayout.VERTICAL);
        fallbackTelemetry.setGravity(Gravity.CENTER_HORIZONTAL);
        fallbackTelemetry.setPadding(dp(4), dp(4), dp(4), dp(4));
        GradientDrawable telemetryBackground = new GradientDrawable();
        telemetryBackground.setColor(0xe6221d18);
        telemetryBackground.setStroke(dp(1), 0xffb89b72);
        telemetryBackground.setCornerRadius(dp(3));
        fallbackTelemetry.setBackground(telemetryBackground);
        fallbackStatsLabel = statusText("FPS --", 9, 0xffffe7bd, true);
        fallbackStatsLabel.setGravity(Gravity.CENTER);
        fallbackStatsLabel.setPadding(dp(3), dp(2), dp(3), dp(2));
        fallbackStatsLabel.setVisibility(getSharedPreferences("minefade_ui", MODE_PRIVATE)
                .getBoolean("show_hud_stats", true) ? View.VISIBLE : View.GONE);
        fallbackTelemetry.addView(fallbackStatsLabel, new LinearLayout.LayoutParams(-1, dp(20)));
        fallbackMinimapLabel = statusText(".......\n.......\n.......\n...@...\n.......\n.......\n.......", 8, 0xff9bc982, true);
        fallbackMinimapLabel.setTypeface(Typeface.MONOSPACE);
        fallbackMinimapLabel.setGravity(Gravity.CENTER);
        fallbackMinimapLabel.setIncludeFontPadding(false);
        fallbackMinimapLabel.setLineSpacing(0f, 0.9f);
        fallbackMinimapLabel.setPadding(dp(4), dp(3), dp(4), dp(3));
        fallbackMinimapLabel.setBackgroundColor(0xff211d1a);
        fallbackMinimapLabel.setTag(FALLBACK_TAG_MINIMAP);
        fallbackTelemetry.addView(fallbackMinimapLabel, new LinearLayout.LayoutParams(-1, -2));
        fallbackMinimapCoords = statusText("X 0 · Z 0", 7, 0xffffe7bd, true);
        fallbackMinimapCoords.setGravity(Gravity.CENTER);
        fallbackTelemetry.addView(fallbackMinimapCoords, new LinearLayout.LayoutParams(-1, dp(14)));
        fallbackMinimapContainer = fallbackTelemetry;
        FrameLayout.LayoutParams telemetryParams = new FrameLayout.LayoutParams(dp(92), -2,
                Gravity.TOP | Gravity.LEFT);
        overlay.addView(fallbackTelemetry, telemetryParams);

        // Centre reticle and targeted-block label are also present when RmlUi is unavailable.
        TextView crosshair = statusText("+", 25, Color.WHITE, true);
        crosshair.setGravity(Gravity.CENTER);
        crosshair.setShadowLayer(dp(3), 0f, dp(1), Color.BLACK);
        crosshair.setClickable(false);
        FrameLayout.LayoutParams crosshairParams = new FrameLayout.LayoutParams(dp(28), dp(28),
                Gravity.CENTER);
        overlay.addView(crosshair, crosshairParams);
        fallbackTargetLabel = statusText("", 11, Color.WHITE, true);
        fallbackTargetLabel.setGravity(Gravity.CENTER);
        fallbackTargetLabel.setPadding(dp(7), dp(4), dp(7), dp(4));
        fallbackTargetLabel.setBackground(new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                new int[]{0xe51a2a38, 0xd9111b25}));
        fallbackTargetLabel.setVisibility(View.GONE);
        fallbackTargetLabel.setClickable(false);
        FrameLayout.LayoutParams targetParams = new FrameLayout.LayoutParams(-2, dp(26),
                Gravity.CENTER_HORIZONTAL | Gravity.CENTER_VERTICAL);
        targetParams.topMargin = dp(56);
        overlay.addView(fallbackTargetLabel, targetParams);

        // Compact left rail: live health, hunger and XP, without a backing strip.
        LinearLayout vitals = new LinearLayout(this);
        vitals.setOrientation(LinearLayout.VERTICAL);
        vitals.setGravity(Gravity.CENTER_VERTICAL);
        vitals.setPadding(0, 0, 0, 0);
        vitals.setBackgroundColor(Color.TRANSPARENT);
        vitals.setClickable(false);

        LinearLayout healthRow = new LinearLayout(this);
        healthRow.setOrientation(LinearLayout.HORIZONTAL);
        healthRow.setGravity(Gravity.CENTER_VERTICAL);
        TextView heart = statusText("♥", 12, 0xffe53935, true);
        healthRow.addView(heart, new LinearLayout.LayoutParams(dp(14), dp(16)));
        fallbackHealthBar = fallbackProgressBar(0xffe53935);
        healthRow.addView(fallbackHealthBar, new LinearLayout.LayoutParams(dp(56), dp(8)));
        vitals.addView(healthRow, new LinearLayout.LayoutParams(dp(72), dp(12)));

        LinearLayout hungerRow = new LinearLayout(this);
        hungerRow.setOrientation(LinearLayout.HORIZONTAL);
        hungerRow.setGravity(Gravity.CENTER_VERTICAL);
        TextView food = statusText("◆", 11, 0xffffbd62, true);
        hungerRow.addView(food, new LinearLayout.LayoutParams(dp(14), dp(16)));
        fallbackHungerBar = fallbackProgressBar(0xffe0b35c);
        hungerRow.addView(fallbackHungerBar, new LinearLayout.LayoutParams(dp(56), dp(8)));
        LinearLayout.LayoutParams hungerRowParams = new LinearLayout.LayoutParams(dp(72), dp(12));
        hungerRowParams.topMargin = dp(3);
        vitals.addView(hungerRow, hungerRowParams);

        LinearLayout statsRow = new LinearLayout(this);
        statsRow.setOrientation(LinearLayout.HORIZONTAL);
        statsRow.setGravity(Gravity.CENTER);
        fallbackArmorLabel = statusText("A0", 8, 0xffe6d4b8, true);
        statsRow.addView(fallbackArmorLabel, new LinearLayout.LayoutParams(-2, dp(13)));
        fallbackLevelLabel = statusText("NV 1", 8, 0xffffd18a, true);
        LinearLayout.LayoutParams levelParams = new LinearLayout.LayoutParams(-2, dp(13));
        levelParams.leftMargin = dp(4);
        statsRow.addView(fallbackLevelLabel, levelParams);
        LinearLayout.LayoutParams statsParams = new LinearLayout.LayoutParams(dp(72), dp(13));
        statsParams.topMargin = dp(2);
        vitals.addView(statsRow, statsParams);

        fallbackXpBar = fallbackProgressBar(0xff43a047);
        LinearLayout.LayoutParams xpParams = new LinearLayout.LayoutParams(dp(72), dp(6));
        xpParams.topMargin = dp(2);
        vitals.addView(fallbackXpBar, xpParams);

        fallbackVitalsContainer = vitals;
        FrameLayout.LayoutParams vitalsParams = new FrameLayout.LayoutParams(dp(76), -2,
                Gravity.TOP | Gravity.LEFT);
        overlay.addView(vitals, vitalsParams);

        // Four-way D-pad; all touches are routed by the parent so multiple fingers
        // can hold movement and turn the camera at the same time.
        FrameLayout pad = new FrameLayout(this);
        fallbackPad = pad;
        FrameLayout.LayoutParams padParams = new FrameLayout.LayoutParams(dp(132), dp(132),
                Gravity.TOP | Gravity.LEFT);
        overlay.addView(pad, padParams);
        TextView up = statusButton("↑", false);
        TextView down = statusButton("↓", false);
        TextView left = statusButton("←", false);
        TextView right = statusButton("→", false);
        TextView crouch = statusButton("⌄", true);
        for (TextView button : new TextView[]{up, down, left, right, crouch}) {
            button.setTextSize(19);
            button.setPadding(0, 0, 0, 0);
            button.setClickable(false);
            button.setFocusable(false);
        }
        up.setTag(6); down.setTag(7); left.setTag(8); right.setTag(9); crouch.setTag(1);
        fallbackMovementViews[0] = up;
        fallbackMovementViews[1] = down;
        fallbackMovementViews[2] = left;
        fallbackMovementViews[3] = right;
        fallbackCrouchView = crouch;
        pad.addView(up, new FrameLayout.LayoutParams(dp(44), dp(44), Gravity.TOP | Gravity.CENTER_HORIZONTAL));
        pad.addView(down, new FrameLayout.LayoutParams(dp(44), dp(44), Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL));
        pad.addView(left, new FrameLayout.LayoutParams(dp(44), dp(44), Gravity.LEFT | Gravity.CENTER_VERTICAL));
        pad.addView(right, new FrameLayout.LayoutParams(dp(44), dp(44), Gravity.RIGHT | Gravity.CENTER_VERTICAL));
        pad.addView(crouch, new FrameLayout.LayoutParams(dp(42), dp(42), Gravity.CENTER));
        up.setContentDescription("Adelante"); down.setContentDescription("Atrás");
        left.setContentDescription("Mover a la izquierda"); right.setContentDescription("Mover a la derecha");
        crouch.setContentDescription("Agacharse");

        TextView jump = statusButton("↑", true);
        jump.setTextSize(18);
        jump.setTag(0);
        jump.setClickable(false);
        jump.setContentDescription("Saltar");
        fallbackJumpView = jump;
        FrameLayout.LayoutParams jumpParams = new FrameLayout.LayoutParams(dp(48), dp(48),
                Gravity.TOP | Gravity.LEFT);
        overlay.addView(jump, jumpParams);

        LinearLayout quickbar = new LinearLayout(this);
        quickbar.setOrientation(LinearLayout.HORIZONTAL);
        quickbar.setGravity(Gravity.CENTER);
        quickbar.setPadding(0, 0, 0, 0);
        quickbar.setBackgroundColor(Color.TRANSPARENT);
        quickbar.setClickable(false);
        final float density = getResources().getDisplayMetrics().density;
        final int screenWidthDp = Math.max(240, Math.round(getResources().getDisplayMetrics().widthPixels / density));
        final int quickbarRailStartDp = 94;
        final int quickbarAvailableDp = Math.max(0, screenWidthDp - quickbarRailStartDp - 16);
        final int quickbarFixedDp = 8 * 2;
        final int slotWidthDp = Math.max(16, Math.min(32,
                (quickbarAvailableDp - quickbarFixedDp) / 9));
        final int quickbarWidthDp = slotWidthDp * 9 + quickbarFixedDp;
        final int preferredQuickbarLeftDp = quickbarRailStartDp +
                Math.max(0, (quickbarAvailableDp - quickbarWidthDp) / 2);
        final int maxQuickbarLeftDp = Math.max(8, screenWidthDp - 8 - quickbarWidthDp);
        final int quickbarLeftDp = Math.min(preferredQuickbarLeftDp, maxQuickbarLeftDp);
        fallbackQuickbarContainer = quickbar;
        FrameLayout.LayoutParams quickbarParams = new FrameLayout.LayoutParams(-2, dp(44),
                Gravity.TOP | Gravity.LEFT);
        overlay.addView(quickbar, quickbarParams);
        for (int i = 0; i < 9; ++i) {
            TextView item = statusButton("", false);
            item.setTextSize(7);
            item.setGravity(Gravity.CENTER);
            item.setMaxLines(2);
            item.setIncludeFontPadding(false);
            item.setElevation(0f);
            item.setClickable(false);
            item.setFocusable(false);
            item.setTag(FALLBACK_TAG_QUICKBAR_BASE - i);
            item.setContentDescription("Seleccionar espacio " + (i + 1));
            LinearLayout.LayoutParams itemParams = new LinearLayout.LayoutParams(dp(slotWidthDp), dp(36));
            if (i > 0) itemParams.leftMargin = dp(2);
            quickbar.addView(item, itemParams);
            fallbackQuickbarSlots[i] = item;
            fallbackQuickbarViews[i] = item;
        }

        LinearLayout topButtons = new LinearLayout(this);
        topButtons.setOrientation(LinearLayout.HORIZONTAL);
        topButtons.setGravity(Gravity.CENTER_VERTICAL);
        topButtons.setClickable(false);
        fallbackTopbar = topButtons;
        FrameLayout.LayoutParams topParams = new FrameLayout.LayoutParams(-2, dp(36),
                Gravity.TOP | Gravity.LEFT);
        overlay.addView(topButtons, topParams);
        // FPS belongs to the top action group, matching the primary RmlUi HUD.
        if (fallbackStatsLabel != null) {
            fallbackTelemetry.removeView(fallbackStatsLabel);
            topButtons.addView(fallbackStatsLabel, 0,
                    new LinearLayout.LayoutParams(dp(52), dp(32)));
        }
        TextView chat = statusButton("▱", false);
        chat.setTextSize(8);
        chat.setTag(FALLBACK_TAG_CHAT);
        chat.setClickable(false);
        chat.setContentDescription("Abrir chat y comandos");
        topButtons.addView(chat, new LinearLayout.LayoutParams(dp(38), dp(32)));

        TextView map = statusButton("◎", false);
        map.setTextSize(8);
        map.setTag(FALLBACK_TAG_MINIMAP);
        map.setClickable(false);
        map.setContentDescription("Abrir mapa del mundo");
        LinearLayout.LayoutParams mapParams = new LinearLayout.LayoutParams(dp(38), dp(32));
        mapParams.leftMargin = dp(4);
        topButtons.addView(map, mapParams);

        TextView inventory = statusButton("▦", false);
        inventory.setTextSize(9);
        inventory.setTag(FALLBACK_TAG_INVENTORY);
        inventory.setClickable(false);
        inventory.setContentDescription("Inventario");
        fallbackInventoryView = inventory;
        LinearLayout.LayoutParams inventoryParams = new LinearLayout.LayoutParams(dp(34), dp(32));
        inventoryParams.leftMargin = dp(4);
        topButtons.addView(inventory, inventoryParams);

        TextView perspective = statusButton("◉", false);
        perspective.setTextSize(10);
        perspective.setTag(FALLBACK_TAG_PERSPECTIVE);
        perspective.setClickable(false);
        perspective.setContentDescription("Cambiar perspectiva");
        fallbackPerspectiveView = perspective;
        LinearLayout.LayoutParams perspectiveParams = new LinearLayout.LayoutParams(dp(34), dp(32));
        perspectiveParams.leftMargin = dp(4);
        topButtons.addView(perspective, perspectiveParams);

        TextView pause = statusButton("II", false);
        pause.setTextSize(12);
        pause.setTag(FALLBACK_TAG_PAUSE);
        pause.setClickable(false);
        pause.setContentDescription("Pausar");
        fallbackPauseView = pause;
        LinearLayout.LayoutParams pauseParams = new LinearLayout.LayoutParams(dp(34), dp(32));
        pauseParams.leftMargin = dp(4);
        topButtons.addView(pause, pauseParams);

        // One parent dispatcher owns the full gesture stream; Android child touch
        // listeners previously swallowed secondary fingers and blocked camera look.
        setFallbackChildrenPassive(overlay);
        overlay.setOnTouchListener((view, event) -> dispatchFallbackOverlayTouch(event, overlay));
        fallbackOverlay = overlay;
        gameContainer.addView(overlay, 1, new FrameLayout.LayoutParams(-1, -1));
        overlay.addOnLayoutChangeListener((view, newLeft, newTop, newRight, newBottom,
                                          oldLeft, oldTop, oldRight, oldBottom) -> {
            if (newRight - newLeft != oldRight - oldLeft ||
                    newBottom - newTop != oldBottom - oldTop)
                applyFallbackHudLayout(HudControlLayout.load(MainActivity.this, leftHanded));
        });
        applyFallbackHudLayout(HudControlLayout.load(this, leftHanded));
        mainHandler.removeCallbacks(fallbackQuickbarRefresh);
        mainHandler.removeCallbacks(fallbackHudRefresh);
        mainHandler.post(fallbackQuickbarRefresh);
        mainHandler.post(fallbackHudRefresh);
    }

    /** Apply the shared six-group layout to the Android recovery HUD. */
    private void applyFallbackHudLayout(float[] requested) {
        final FrameLayout overlay = fallbackOverlay;
        if (overlay == null) return;
        final float[] layout = HudControlLayout.sanitize(requested);
        Runnable apply = () -> {
            if (fallbackOverlay != overlay || overlay.getWidth() <= 0 || overlay.getHeight() <= 0)
                return;
            applyFallbackGroup(overlay, fallbackPad, layout, HudControlLayout.MOVEMENT, 132, 132);
            applyFallbackGroup(overlay, fallbackJumpView, layout, HudControlLayout.JUMP, 48, 48);
            applyFallbackQuickbarGroup(overlay, fallbackQuickbarContainer, layout);
            applyFallbackGroup(overlay, fallbackTopbar, layout, HudControlLayout.TOPBAR, 250, 36);
            applyFallbackGroup(overlay, fallbackMinimapContainer, layout,
                    HudControlLayout.MINIMAP, 92, 142);
            applyFallbackGroup(overlay, fallbackVitalsContainer, layout, HudControlLayout.VITALS, 76, 58);
        };
        if (overlay.getWidth() <= 0 || overlay.getHeight() <= 0) overlay.post(apply);
        else apply.run();
    }

    private void applyFallbackQuickbarGroup(FrameLayout overlay, View view, float[] layout) {
        if (view == null || view.getParent() != overlay) return;
        FrameLayout.LayoutParams params = (FrameLayout.LayoutParams) view.getLayoutParams();
        int width = view.getWidth() > 0 ? view.getWidth() : dp(300);
        int height = view.getHeight() > 0 ? view.getHeight() : dp(44);
        int railStart = dp(94);
        int rightSafeArea = dp(10);
        int range = Math.max(0, overlay.getWidth() - railStart - rightSafeArea - width);
        float horizontal = Math.max(0.0f, Math.min(1.0f,
                layout[HudControlLayout.QUICKBAR * 2]));
        params.gravity = Gravity.TOP | Gravity.LEFT;
        params.leftMargin = railStart + Math.round(horizontal * range);
        params.topMargin = HudControlLayout.topPx(layout, HudControlLayout.QUICKBAR,
                overlay.getHeight(), height);
        params.rightMargin = 0;
        params.bottomMargin = 0;
        view.setLayoutParams(params);
    }

    private void applyFallbackGroup(FrameLayout overlay, View view, float[] layout,
                                    int group, int fallbackWidthDp, int fallbackHeightDp) {
        if (view == null || view.getParent() != overlay) return;
        FrameLayout.LayoutParams params = (FrameLayout.LayoutParams) view.getLayoutParams();
        int width = view.getWidth() > 0 ? view.getWidth() : dp(fallbackWidthDp);
        int height = view.getHeight() > 0 ? view.getHeight() : dp(fallbackHeightDp);
        params.gravity = Gravity.TOP | Gravity.LEFT;
        params.leftMargin = HudControlLayout.leftPx(layout, group, overlay.getWidth(), width);
        params.topMargin = HudControlLayout.topPx(layout, group, overlay.getHeight(), height);
        params.rightMargin = 0;
        params.bottomMargin = 0;
        view.setLayoutParams(params);
    }

    private void showHudLayoutEditor() {
        if (gameContainer == null || surfaceView == null || hudLayoutEditor != null) return;
        final boolean leftHanded = getSharedPreferences("minefade_ui", MODE_PRIVATE)
                .getBoolean("left_handed_controls", false);
        final float[] current = HudControlLayout.load(this, leftHanded);
        hudLayoutEditor = new HudControlLayoutEditor(this, current, leftHanded,
                new HudControlLayoutEditor.Listener() {
                    @Override public void onSave(float[] layout) {
                        HudControlLayout.save(MainActivity.this, layout);
                        if (surfaceView != null) surfaceView.setHudControlLayout(layout);
                        applyFallbackHudLayout(layout);
                        closeHudLayoutEditor();
                        if (surfaceView != null && engineReady)
                            surfaceView.dispatchFallbackAction(4, true);
                        Toast.makeText(MainActivity.this,
                                "Posiciones de controles guardadas.", Toast.LENGTH_SHORT).show();
                    }

                    @Override public void onClose() {
                        closeHudLayoutEditor();
                        if (surfaceView != null && engineReady)
                            surfaceView.dispatchFallbackAction(4, true);
                    }
                });
        gameContainer.addView(hudLayoutEditor,
                new FrameLayout.LayoutParams(-1, -1));
        hudLayoutEditor.bringToFront();
        hudLayoutEditor.requestFocus();
    }

    private void closeHudLayoutEditor() {
        if (hudLayoutEditor == null) return;
        View old = hudLayoutEditor;
        hudLayoutEditor = null;
        if (old.getParent() instanceof android.view.ViewGroup)
            ((android.view.ViewGroup) old.getParent()).removeView(old);
    }

    private void clearFallbackPointerStates() {
        if (surfaceView != null) {
            for (java.util.Map.Entry<Integer, FallbackPointerState> entry :
                    new java.util.ArrayList<>(fallbackPointers.entrySet())) {
                FallbackPointerState state = entry.getValue();
                if (state.holdAction >= 0) surfaceView.dispatchFallbackAction(state.holdAction, false);
                if (state.camera) surfaceView.dispatchFallbackTouch(3, entry.getKey(),
                        state.lastX, state.lastY);
            }
        }
        fallbackPointers.clear();
    }

    private ProgressBar fallbackProgressBar(int tint) {
        ProgressBar bar = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        bar.setIndeterminate(false);
        bar.setMax(100);
        bar.setProgress(100);
        bar.setProgressTintList(ColorStateList.valueOf(tint));
        bar.setProgressBackgroundTintList(ColorStateList.valueOf(0xff473629));
        bar.setClickable(false);
        bar.setFocusable(false);
        return bar;
    }

    private void setFallbackChildrenPassive(View view) {
        if (view instanceof android.view.ViewGroup) {
            android.view.ViewGroup group = (android.view.ViewGroup) view;
            for (int i = 0; i < group.getChildCount(); ++i)
                setFallbackChildrenPassive(group.getChildAt(i));
        }
        if (view.getParent() != null) {
            view.setOnClickListener(null);
            view.setOnTouchListener(null);
            view.setClickable(false);
            view.setLongClickable(false);
            view.setFocusable(false);
        }
    }

    private View findFallbackTarget(View overlay, float x, float y) {
        int[] origin = new int[2];
        overlay.getLocationOnScreen(origin);
        return findFallbackTargetRecursive((android.view.ViewGroup) overlay,
                origin[0] + x, origin[1] + y);
    }

    private View findFallbackTargetRecursive(android.view.ViewGroup group, float screenX, float screenY) {
        for (int i = group.getChildCount() - 1; i >= 0; --i) {
            View child = group.getChildAt(i);
            if (child.getVisibility() != View.VISIBLE) continue;
            int[] location = new int[2];
            child.getLocationOnScreen(location);
            float right = location[0] + child.getWidth();
            float bottom = location[1] + child.getHeight();
            if (screenX < location[0] || screenX >= right ||
                    screenY < location[1] || screenY >= bottom) continue;
            if (child instanceof android.view.ViewGroup) {
                View nested = findFallbackTargetRecursive(
                        (android.view.ViewGroup) child, screenX, screenY);
                if (nested != null) return nested;
            }
            if (child.getTag() instanceof Integer) return child;
        }
        return null;
    }

    private boolean dispatchFallbackOverlayTouch(MotionEvent event, View overlay) {
        if (surfaceView == null || !engineReady) return true;
        final int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_CANCEL) {
            for (java.util.Map.Entry<Integer, FallbackPointerState> entry :
                    new java.util.ArrayList<>(fallbackPointers.entrySet())) {
                FallbackPointerState state = entry.getValue();
                if (state.holdAction >= 0) surfaceView.dispatchFallbackAction(state.holdAction, false);
                if (state.camera) surfaceView.dispatchFallbackTouch(3, entry.getKey(),
                        state.lastX, state.lastY);
            }
            fallbackPointers.clear();
            return true;
        }
        if (action == MotionEvent.ACTION_MOVE) {
            for (int i = 0; i < event.getPointerCount(); ++i) {
                int pointerId = event.getPointerId(i);
                FallbackPointerState state = fallbackPointers.get(pointerId);
                if (state == null) continue;
                state.lastX = event.getX(i);
                state.lastY = event.getY(i);
                if (state.camera)
                    surfaceView.dispatchFallbackTouch(2, pointerId, state.lastX, state.lastY);
            }
            return true;
        }
        if (action == MotionEvent.ACTION_DOWN || action == MotionEvent.ACTION_POINTER_DOWN) {
            int index = event.getActionIndex();
            int pointerId = event.getPointerId(index);
            float x = event.getX(index);
            float y = event.getY(index);
            FallbackPointerState state = new FallbackPointerState();
            state.lastX = x;
            state.lastY = y;
            state.target = findFallbackTarget(overlay, x, y);
            if (state.target != null && state.target.getTag() instanceof Integer) {
                int tag = (Integer) state.target.getTag();
                if (tag >= 0) {
                    state.holdAction = tag;
                    surfaceView.dispatchFallbackAction(tag, true);
                } else {
                    state.clickTag = tag;
                }
            } else {
                state.camera = true;
                surfaceView.dispatchFallbackTouch(0, pointerId, x, y);
            }
            fallbackPointers.put(pointerId, state);
            return true;
        }
        if (action == MotionEvent.ACTION_UP || action == MotionEvent.ACTION_POINTER_UP) {
            int index = event.getActionIndex();
            int pointerId = event.getPointerId(index);
            float x = event.getX(index);
            float y = event.getY(index);
            FallbackPointerState state = fallbackPointers.remove(pointerId);
            if (state == null) return true;
            if (state.holdAction >= 0) {
                surfaceView.dispatchFallbackAction(state.holdAction, false);
            } else if (state.camera) {
                surfaceView.dispatchFallbackTouch(1, pointerId, x, y);
            } else if (state.clickTag != 0 &&
                    findFallbackTarget(overlay, x, y) == state.target) {
                performFallbackClick(state.clickTag);
            }
            return true;
        }
        return true;
    }

    private void performFallbackClick(int tag) {
        if (surfaceView == null || !engineReady) return;
        if (tag == FALLBACK_TAG_MINIMAP) surfaceView.dispatchFallbackAction(11, true);
        else if (tag == FALLBACK_TAG_CHAT) showCommandDialog();
        else if (tag == FALLBACK_TAG_INVENTORY) showFallbackInventoryDialog();
        else if (tag == FALLBACK_TAG_PAUSE) showFallbackPauseDialog();
        else if (tag == FALLBACK_TAG_PERSPECTIVE)
            surfaceView.dispatchFallbackAction(2, true);
        else if (tag <= FALLBACK_TAG_QUICKBAR_BASE &&
                tag > FALLBACK_TAG_QUICKBAR_BASE - 9) {
            int slot = FALLBACK_TAG_QUICKBAR_BASE - tag;
            surfaceView.dispatchFallbackAction(20 + slot, true);
            surfaceView.requestQuickbarSnapshot(MainActivity.this::updateFallbackQuickbar);
        }
    }

    private void updateProgressionPreferences(String snapshot) {
        if (snapshot == null || snapshot.isEmpty()) return;
        String[] values = snapshot.split(java.util.regex.Pattern.quote("|"), -1);
        if (values.length != 7 || !"v1".equals(values[0])) return;
        try {
            int mined = Math.max(0, Integer.parseInt(values[1]));
            int placed = Math.max(0, Integer.parseInt(values[2]));
            int collected = Math.max(0, Integer.parseInt(values[3]));
            int jumps = Math.max(0, Integer.parseInt(values[4]));
            boolean entered = "1".equals(values[5]);
            int xp = Math.max(0, Integer.parseInt(values[6]));
            getSharedPreferences("minefade_ui", MODE_PRIVATE).edit()
                    .putInt("achievement_blocks_mined", mined)
                    .putInt("achievement_blocks_placed", placed)
                    .putInt("achievement_items_collected", collected)
                    .putInt("achievement_jumps", jumps)
                    .putBoolean("achievement_world_entered", entered)
                    .putInt("achievement_xp", xp)
                    .apply();
        } catch (NumberFormatException ignored) {
            android.util.Log.w("Minefade", "Ignored malformed progression snapshot");
        }
    }

    private void updateFallbackHudSnapshot(String snapshot) {
        if (snapshot == null || snapshot.isEmpty() || fallbackOverlay == null) return;
        String[] values = snapshot.split("\\|", 12);
        boolean versionOne = values.length >= 8 && "v1".equals(values[0]);
        boolean versionTwo = values.length >= 12 && "v2".equals(values[0]);
        if (!versionOne && !versionTwo) return;
        try {
            int health = Math.max(0, Math.min(100, Integer.parseInt(values[1])));
            int hunger = Math.max(0, Math.min(100, Integer.parseInt(values[2])));
            int armor = Math.max(0, Integer.parseInt(values[3]));
            int level = Math.max(1, Integer.parseInt(values[4]));
            int xp = Math.max(0, Math.min(100, Integer.parseInt(values[5])));
            int targetProgress = Math.max(0, Math.min(100, Integer.parseInt(values[6])));
            String target = values[7] == null ? "" : values[7].trim();
            if (fallbackHealthBar != null) fallbackHealthBar.setProgress(health);
            if (fallbackHungerBar != null) fallbackHungerBar.setProgress(hunger);
            if (fallbackXpBar != null) fallbackXpBar.setProgress(xp);
            if (fallbackLevelLabel != null) fallbackLevelLabel.setText("NV " + level);
            if (fallbackArmorLabel != null) fallbackArmorLabel.setText("A" + armor);
            if (versionTwo) {
                int fps = Math.max(0, Math.min(1000, Integer.parseInt(values[8])));
                int mapX = Integer.parseInt(values[9]);
                int mapZ = Integer.parseInt(values[10]);
                if (fallbackStatsLabel != null) fallbackStatsLabel.setText("FPS " + fps);
                updateFallbackMinimap(values[11], mapX, mapZ);
            }
            if (fallbackTargetLabel != null) {
                if (target.isEmpty()) {
                    fallbackTargetLabel.setText("");
                    fallbackTargetLabel.setVisibility(View.GONE);
                } else {
                    fallbackTargetLabel.setText(target +
                            (targetProgress > 0 ? " · " + targetProgress + "%" : ""));
                    fallbackTargetLabel.setVisibility(View.VISIBLE);
                }
            }
        } catch (NumberFormatException error) {
            android.util.Log.w("Minefade", "Ignored malformed fallback HUD snapshot", error);
        }
    }

    private void updateFallbackMinimap(String mapData, int centerX, int centerZ) {
        if (fallbackMinimapLabel == null || mapData == null || mapData.length() != 49) return;
        SpannableStringBuilder grid = new SpannableStringBuilder();
        for (int i = 0; i < mapData.length(); ++i) {
            char tile = mapData.charAt(i);
            int color = tile == '@' ? 0xffffd36a : tile == '~' ? 0xff69bce8 :
                    tile == '^' ? 0xffd2d4ce : tile == ',' ? 0xffb29b70 : 0xff91c77d;
            int start = grid.length();
            grid.append(tile);
            grid.setSpan(new ForegroundColorSpan(color), start, start + 1,
                    Spanned.SPAN_EXCLUSIVE_EXCLUSIVE);
            if (i % 7 == 6 && i < 48) grid.append('\n');
        }
        fallbackMinimapLabel.setText(grid);
        if (fallbackMinimapCoords != null)
            fallbackMinimapCoords.setText("X " + centerX + " · Z " + centerZ);
    }

    private String fallbackItemGlyph(String name) {
        String key = name == null ? "" : name.toLowerCase(java.util.Locale.ROOT);
        if (key.contains("espada")) return "⚔";
        if (key.contains("pico")) return "⛏";
        if (key.contains("hacha")) return "🪓";
        if (key.contains("pala") || key.contains("azada")) return "⚒";
        if (key.contains("armadura") || key.contains("casco") || key.contains("botas")) return "◆";
        if (key.contains("semilla") || key.contains("planta")) return "🌱";
        if (key.contains("zanahoria")) return "🥕";
        if (key.contains("patata")) return "🥔";
        if (key.contains("manzana") || key.contains("carne") || key.contains("pan")) return "●";
        if (key.contains("antorcha")) return "✦";
        if (key.contains("palo")) return "╱";
        if (key.contains("madera") || key.contains("tablón")) return "▤";
        if (key.contains("piedra") || key.contains("adoquín")) return "▦";
        return key.isEmpty() ? "—" : "◆";
    }

    private void updateFallbackQuickbar(String snapshot) {
        if (snapshot == null || snapshot.isEmpty()) return;
        String[] tokens = snapshot.split(";", -1);
        if (tokens.length < 10) return;
        int selected = 0;
        try { selected = Integer.parseInt(tokens[0]); } catch (NumberFormatException ignored) { }
        for (int i = 0; i < 9; i++) {
            TextView slot = fallbackQuickbarSlots[i];
            if (slot == null) continue;
            String[] item = tokens[i + 1].split("\\|", 4);
            String id = item.length >= 1 ? item[0] : "0";
            String amount = item.length >= 2 ? item[1] : "0";
            int tile = -1;
            try { if (item.length >= 3) tile = Integer.parseInt(item[2]); }
            catch (NumberFormatException ignored) { }
            String label = item.length >= 4 ? item[3] : "";
            Bitmap bitmap = !"0".equals(id) && surfaceView != null
                    ? surfaceView.createBlockIcon(tile) : null;
            if (bitmap != null) {
                BitmapDrawable drawable = new BitmapDrawable(getResources(), bitmap);
                int iconSize = Math.max(dp(10), Math.min(dp(24), slot.getWidth() - dp(4)));
                drawable.setBounds(0, 0, iconSize, iconSize);
                slot.setCompoundDrawables(null, drawable, null, null);
                slot.setCompoundDrawablePadding(0);
                slot.setText(("0".equals(amount) || "1".equals(amount)) ? "" : amount);
            } else {
                slot.setCompoundDrawables(null, null, null, null);
                slot.setText("0".equals(amount) ? "" : fallbackItemGlyph(label) + "\n" + amount);
            }
            slot.setContentDescription("Espacio " + (i + 1) + ": " +
                    ("0".equals(amount) ? "vacío" : label + ", " + amount));
            int stroke = i == selected ? 0xffffdf8a : 0x88b69a75;
            int[] colors = i == selected ? new int[]{0xff73552e, 0xff4d3821}
                    : new int[]{0xff49372a, 0xff30251e};
            GradientDrawable bg = new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM, colors);
            bg.setCornerRadius(dp(6));
            bg.setStroke(dp(i == selected ? 2 : 1), stroke);
            slot.setBackground(bg);
        }
    }

    private void showFallbackInventoryDialog() {
        if (surfaceView == null || !engineReady) return;
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(10), dp(10), dp(10), dp(8));
        TextView summary = statusText("36 espacios · toca un objeto para equiparlo o moverlo",
                10, 0xfff0dfc5, false);
        panel.addView(summary, new LinearLayout.LayoutParams(-1, dp(34)));
        LinearLayout grid = new LinearLayout(this);
        grid.setOrientation(LinearLayout.VERTICAL);
        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(false);
        scroll.addView(grid, new ScrollView.LayoutParams(-1, -2));
        panel.addView(scroll, new LinearLayout.LayoutParams(-1, 0, 1f));
        AlertDialog dialog = new AlertDialog.Builder(this)
                .setTitle("Inventario")
                .setView(panel)
                .setNegativeButton("Cerrar", null)
                .create();
        dialog.setOnDismissListener(shown -> {
            if (surfaceView != null && engineReady) surfaceView.dispatchFallbackAction(4, true);
        });
        dialog.show();
        surfaceView.dispatchFallbackAction(3, true);
        surfaceView.requestInventorySnapshot(snapshot ->
                renderFallbackInventoryGrid(grid, summary, snapshot));
    }

    private void renderFallbackInventoryGrid(LinearLayout grid, TextView summary, String snapshot) {
        if (grid == null || snapshot == null || snapshot.isEmpty()) {
            if (summary != null) summary.setText("No se pudo leer el inventario del motor.");
            return;
        }
        String[] tokens = snapshot.split(";", -1);
        if (tokens.length < 37 || !tokens[0].startsWith("v1|")) {
            summary.setText("El motor devolvió un inventario incompleto.");
            return;
        }
        int selected = 0;
        try { selected = Integer.parseInt(tokens[0].substring(3)); }
        catch (NumberFormatException ignored) { }
        grid.removeAllViews();
        summary.setText("36 espacios · seleccionado " + (selected + 1) +
                " · toca para equipar, mover o seleccionar");
        for (int rowIndex = 0; rowIndex < 9; rowIndex++) {
            LinearLayout row = new LinearLayout(this);
            row.setOrientation(LinearLayout.HORIZONTAL);
            LinearLayout.LayoutParams rowParams = new LinearLayout.LayoutParams(-1, dp(72));
            rowParams.bottomMargin = dp(3);
            grid.addView(row, rowParams);
            for (int column = 0; column < 4; column++) {
                final int slotIndex = rowIndex * 4 + column;
                String[] value = tokens[slotIndex + 1].split("\\|", 7);
                if (value.length < 7) continue;
                int itemId = parseIntOr(value[1], 0);
                int amount = parseIntOr(value[2], 0);
                int durability = parseIntOr(value[3], 0);
                int maxDurability = parseIntOr(value[4], 0);
                int tile = parseIntOr(value[5], -1);
                String name = value[6];
                TextView cell = statusButton("", false);
                cell.setGravity(Gravity.CENTER);
                cell.setTextSize(8);
                cell.setMaxLines(3);
                cell.setIncludeFontPadding(false);
                cell.setPadding(dp(2), dp(2), dp(2), dp(2));
                cell.setClickable(true);
                cell.setFocusable(true);
                if (itemId > 0 && amount > 0) {
                    Bitmap bitmap = surfaceView == null ? null : surfaceView.createBlockIcon(tile);
                    if (bitmap != null) {
                        BitmapDrawable drawable = new BitmapDrawable(getResources(), bitmap);
                        drawable.setBounds(0, 0, dp(29), dp(29));
                        cell.setCompoundDrawables(null, drawable, null, null);
                        cell.setText(name + "\n×" + amount);
                    } else {
                        cell.setText(fallbackItemGlyph(name) + "\n" + name + "\n×" + amount);
                    }
                    if (maxDurability > 0)
                        cell.setContentDescription(name + ", " + amount + ", durabilidad " +
                                durability + " de " + maxDurability);
                    else cell.setContentDescription(name + ", " + amount);
                } else {
                    cell.setText("—\nVacío");
                    cell.setContentDescription("Espacio vacío " + (slotIndex + 1));
                }
                GradientDrawable background = new GradientDrawable(
                        GradientDrawable.Orientation.TOP_BOTTOM,
                        slotIndex == selected
                                ? new int[]{0xff70502b, 0xff49321d}
                                : new int[]{0xff4a382a, 0xff30251e});
                background.setCornerRadius(dp(6));
                background.setStroke(dp(slotIndex == selected ? 2 : 1),
                        slotIndex == selected ? 0xffffc66e : 0x88b69a75);
                cell.setBackground(background);
                LinearLayout.LayoutParams cellParams =
                        new LinearLayout.LayoutParams(0, -1, 1f);
                if (column > 0) cellParams.leftMargin = dp(3);
                row.addView(cell, cellParams);
                cell.setOnClickListener(v -> {
                    if (surfaceView == null || !engineReady) return;
                    surfaceView.selectInventorySlot(slotIndex);
                    surfaceView.requestInventorySnapshot(next ->
                            renderFallbackInventoryGrid(grid, summary, next));
                    surfaceView.requestQuickbarSnapshot(MainActivity.this::updateFallbackQuickbar);
                });
            }
        }
    }

    private int parseIntOr(String value, int fallback) {
        try { return Integer.parseInt(value); }
        catch (NumberFormatException ignored) { return fallback; }
    }

    private void showFallbackCraftingDialog() {
        final String[] recipeIds = {
                "planks","sticks","table","torch","chest","furnace","glass","stone",
                "wooden_door","spruce_door","birch_door","jungle_door","acacia_door","dark_oak_door",
                "trapdoor","ladder","fence","fence_gate","wooden_slab","stone_slab",
                "oak_stairs","spruce_stairs","birch_stairs","jungle_stairs","stone_stairs",
                "stonebrick","stone_brick_stairs","sandstone","sandstone_stairs","cobblestone_wall",
                "iron_bars","glass_pane","iron_block","gold_block","copper_block","diamond_block",
                "emerald_block","redstone_block","coal_block","hopper","anvil","stonecutter",
                "dropper","piston","redstone_torch","redstone_lamp","wooden_pickaxe","stone_pickaxe",
                "iron_pickaxe","copper_pickaxe","diamond_pickaxe","wooden_axe","stone_axe","iron_axe",
                "wooden_sword","stone_sword","iron_sword","iron_ingot","gold_ingot","copper_ingot",
                "golden_rail","detector_rail","activator_rail"
        };
        final String[] labels = {
                "Tablones","Palos","Mesa de trabajo","Antorchas","Cofre","Horno","Cristal (horno)","Piedra (horno)",
                "Puerta","Puerta de abeto","Puerta de abedul","Puerta de jungla","Puerta de acacia","Puerta de roble oscuro",
                "Trampilla","Escalera de mano","Valla","Puerta de valla","Losa de madera","Losa de piedra (cortapiedras)",
                "Escaleras de roble","Escaleras de abeto","Escaleras de abedul","Escaleras de jungla","Escaleras de piedra",
                "Ladrillos de piedra","Escaleras de ladrillo de piedra","Arenisca","Escaleras de arenisca","Muro de adoquín",
                "Rejas de hierro","Paneles de cristal","Bloque de hierro","Bloque de oro","Bloque de cobre","Bloque de diamante",
                "Bloque de esmeralda","Bloque de redstone","Bloque de carbón","Tolva","Yunque","Cortapiedras",
                "Soltador","Pistón","Antorcha de redstone","Lámpara de redstone","Pico de madera","Pico de piedra",
                "Pico de hierro","Pico de cobre","Pico de diamante","Hacha de madera","Hacha de piedra","Hacha de hierro",
                "Espada de madera","Espada de piedra","Espada de hierro","Lingote de hierro (horno)","Lingote de oro (horno)",
                "Lingote de cobre (horno)","Raíl propulsor","Raíl detector","Raíl activador"
        };
        AlertDialog dialog = new AlertDialog.Builder(this).setTitle("Libro de fabricación")
                .setItems(labels, (shown, which) -> {
                    if (surfaceView == null) return;
                    String result = surfaceView.executeCommand("/fabricar " + recipeIds[which]);
                    Toast.makeText(this, result, Toast.LENGTH_LONG).show();
                    mainHandler.post(fallbackQuickbarRefresh);
                }).setNegativeButton("Cerrar", null).create();
        dialog.setOnDismissListener(shown -> {
            if (surfaceView != null && engineReady) surfaceView.dispatchFallbackAction(4, true);
        });
        if (surfaceView != null) surfaceView.dispatchFallbackAction(3, true);
        dialog.show();
    }

    private void appendChatMessage(String sender, String message) {
        if (Looper.myLooper() != Looper.getMainLooper()) {
            mainHandler.post(() -> appendChatMessage(sender, message));
            return;
        }
        String line = sender + ": " + message;
        chatMessages.add(line);
        while (chatMessages.size() > 80) chatMessages.remove(0);
        if (activeChatHistory != null) {
            activeChatHistory.setText(String.join("\n", chatMessages));
            if (activeChatScroll != null) activeChatScroll.post(
                    () -> activeChatScroll.fullScroll(View.FOCUS_DOWN));
        }
    }

    private boolean dispatchFallbackWorldTouch(MotionEvent event) {
        if (surfaceView == null || !engineReady) return true;
        final int action = event.getActionMasked();
        if (action == MotionEvent.ACTION_MOVE || action == MotionEvent.ACTION_CANCEL) {
            final int pointerAction = action == MotionEvent.ACTION_CANCEL ? 3 : 2;
            for (int i = 0; i < event.getPointerCount(); i++) {
                surfaceView.dispatchFallbackTouch(pointerAction, event.getPointerId(i), event.getX(i), event.getY(i));
            }
            return true;
        }
        final int mapped;
        switch (action) {
            case MotionEvent.ACTION_DOWN:
            case MotionEvent.ACTION_POINTER_DOWN: mapped = 0; break;
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_POINTER_UP: mapped = 1; break;
            case MotionEvent.ACTION_CANCEL: mapped = 3; break;
            default: return true;
        }
        final int index = event.getActionIndex();
        surfaceView.dispatchFallbackTouch(mapped, event.getPointerId(index),
                event.getX(index), event.getY(index));
        return true;
    }

    private void showFallbackPauseDialog() {
        if (surfaceView == null || !engineReady) return;
        surfaceView.dispatchFallbackAction(3, true);
        final boolean[] handled = {false};
        AlertDialog dialog = new AlertDialog.Builder(this)
                .setTitle("Minefade · Pausa")
                .setItems(new CharSequence[]{"Reanudar", "Personalizar controles", "Guardar y salir"}, (shown, which) -> {
                    handled[0] = true;
                    if (which == 0) {
                        surfaceView.dispatchFallbackAction(4, true);
                    } else if (which == 1) {
                        showHudLayoutEditor();
                    } else {
                        surfaceView.dispatchFallbackAction(5, true);
                    }
                })
                .setOnCancelListener(shown -> {
                    if (!handled[0] && surfaceView != null)
                        surfaceView.dispatchFallbackAction(4, true);
                })
                .create();
        dialog.show();
    }

    void showCommandDialog() {
        if (surfaceView == null || !engineReady) {
            Toast.makeText(this, "El mundo todavía se está preparando.", Toast.LENGTH_SHORT).show();
            return;
        }
        LinearLayout panel = new LinearLayout(this);
        panel.setOrientation(LinearLayout.VERTICAL);
        panel.setPadding(dp(12), dp(10), dp(12), dp(8));
        panel.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{0xff34281f, 0xff241c17}));
        ScrollView historyScroll = new ScrollView(this);
        historyScroll.setFillViewport(false);
        historyScroll.setVerticalScrollBarEnabled(true);
        TextView history = statusText(chatMessages.isEmpty()
                ? "Chat local y multijugador\nEscribe un mensaje o /ayuda para los comandos."
                : String.join("\n", chatMessages), 10, 0xfff0dfc5, false);
        history.setGravity(Gravity.TOP | Gravity.LEFT);
        history.setPadding(dp(8), dp(8), dp(8), dp(8));
        history.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{0xff0b1724, 0xff33271e}));
        historyScroll.addView(history, new ScrollView.LayoutParams(-1, -2));
        panel.addView(historyScroll, new LinearLayout.LayoutParams(-1, dp(220)));
        activeChatHistory = history;
        activeChatScroll = historyScroll;

        LinearLayout sendRow = new LinearLayout(this);
        sendRow.setOrientation(LinearLayout.HORIZONTAL);
        sendRow.setGravity(Gravity.CENTER_VERTICAL);
        LinearLayout.LayoutParams sendRowParams = new LinearLayout.LayoutParams(-1, dp(46));
        sendRowParams.topMargin = dp(8);
        panel.addView(sendRow, sendRowParams);
        EditText messageInput = new EditText(this);
        messageInput.setSingleLine(true);
        messageInput.setTextColor(Color.WHITE);
        messageInput.setHintTextColor(0xffbfa98f);
        messageInput.setHint("Mensaje o /comando");
        messageInput.setTextSize(12);
        messageInput.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
        messageInput.setPadding(dp(10), 0, dp(10), 0);
        messageInput.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{0xff3d2e23, 0xff33271e}));
        sendRow.addView(messageInput, new LinearLayout.LayoutParams(0, -1, 1f));
        Button send = new Button(this);
        send.setText("ENVIAR");
        send.setTextSize(10);
        send.setTextColor(0xfff7f1e7);
        send.setAllCaps(false);
        LinearLayout.LayoutParams sendParams = new LinearLayout.LayoutParams(dp(88), dp(42));
        sendParams.leftMargin = dp(7);
        sendRow.addView(send, sendParams);

        AlertDialog dialog = new AlertDialog.Builder(this)
                .setTitle("Chat de Minefade")
                .setView(panel)
                .setNegativeButton("Cerrar", null)
                .create();
        final Runnable[] submit = new Runnable[1];
        submit[0] = () -> {
            String typed = messageInput.getText().toString().trim();
            if (typed.isEmpty()) return;
            if (typed.startsWith("/")) {
                String result = surfaceView.executeCommand(typed);
                appendChatMessage("Comando", "> " + typed + " · " + result);
            } else {
                appendChatMessage("Tú", typed);
                if (lanMultiplayer != null && lanMultiplayer.isConnected()) {
                    lanMultiplayer.sendChat(typed);
                } else {
                    Toast.makeText(this, "Mensaje guardado en el chat local.", Toast.LENGTH_SHORT).show();
                }
            }
            messageInput.setText("");
        };
        send.setOnClickListener(v -> submit[0].run());
        messageInput.setOnEditorActionListener((view, actionId, event) -> {
            submit[0].run();
            return true;
        });
        dialog.setOnDismissListener(d -> {
            activeChatHistory = null;
            activeChatScroll = null;
        });
        dialog.show();
        messageInput.requestFocus();
    }

    private void pickModFile() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, 7401);
    }

    private void beginWorldExport(WorldManager.WorldInfo world) {
        if (world == null) return;
        pendingWorldExport = world;
        Intent intent = new Intent(Intent.ACTION_CREATE_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("application/zip");
        String safeName = world.name.replaceAll("[^A-Za-z0-9._-]", "_");
        if (safeName.isEmpty()) safeName = "Minefade_World";
        intent.putExtra(Intent.EXTRA_TITLE, safeName + ".minefade.zip");
        startActivityForResult(intent, 7403);
    }

    private void pickShaderFile() {
        Intent intent = new Intent(Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType("*/*");
        startActivityForResult(intent, 7402);
    }

    @Override
    protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if (resultCode != RESULT_OK || data == null || data.getData() == null) return;
        if (requestCode == 7403) {
            WorldManager.WorldInfo exporting = pendingWorldExport;
            pendingWorldExport = null;
            boolean exported = exporting != null && worldManager.exportWorld(exporting, data.getData());
            Toast.makeText(this, exported ? "Mundo exportado correctamente." :
                    "No se pudo exportar el mundo. Comprueba el espacio y el destino.",
                    Toast.LENGTH_LONG).show();
        } else if (requestCode == 7401) {
            ModManager manager = new ModManager(this);
            ModManager.ModInfo imported = manager.importMod(data.getData());
            if (imported == null) {
                Toast.makeText(this, "No se pudo importar. Usa un paquete .mfmod válido.", Toast.LENGTH_LONG).show();
            } else {
                Toast.makeText(this, "Mod importado: " + imported.name, Toast.LENGTH_LONG).show();
                if (homeScreen != null) homeScreen.refreshMods();
            }
        } else if (requestCode == 7402) {
            ShaderPackManager manager = new ShaderPackManager(this);
            ShaderPackManager.PackInfo imported = manager.importShader(data.getData());
            if (imported == null) {
                Toast.makeText(this, "No se pudo importar. Usa un perfil .mfshader v1 compatible.", Toast.LENGTH_LONG).show();
            } else {
                manager.activate(imported, getSharedPreferences("minefade_ui", MODE_PRIVATE));
                Toast.makeText(this, "Perfil shader activado: " + imported.name, Toast.LENGTH_LONG).show();
                if (homeScreen != null) homeScreen.refreshShaders();
            }
        }
    }

    private LanMultiplayerService.Listener createLanListener(boolean host) {
        return createLanListener(host, null);
    }

    private LanMultiplayerService.Listener createLanListener(boolean host, WorldManager.WorldInfo hostedWorld) {
        return new LanMultiplayerService.Listener() {
            @Override public void onStatus(String status) {
                if (homeScreen != null) homeScreen.setMultiplayerStatus(status);
            }
            @Override public void onGamesChanged(java.util.List<LanMultiplayerService.GameInfo> games) {
                if (homeScreen != null) homeScreen.setNearbyGames(games);
            }
            @Override public void onConnected(int localPlayerId) {
                if (host || localPlayerId > 0) startGame(true, localPlayerId, hostedWorld);
            }
            @Override public void onDisconnected(String reason) {
                if (homeScreen != null) homeScreen.setMultiplayerStatus(reason);
            }
            @Override public void onChatMessage(String player, String message) {
                appendChatMessage(player, message);
            }
        };
    }

    private void startLanHost() {
        startLanHost(null);
    }

    private void startLanHost(WorldManager.WorldInfo world) {
        if (lanMultiplayer == null) return;
        lanMultiplayer.setContentFingerprint(new ModManager(this).enabledModsFingerprint());
        long seed = world == null ? 0x4D464445L : world.seed;
        int mode = world == null ? WorldManager.SURVIVAL : world.gameMode;
        boolean cheats = world != null && world.allowCheats;
        boolean chest = world != null && world.starterChest;
        boolean flat = world != null && world.flatWorld;
        int difficulty = world == null ? 2 : world.difficulty;
        boolean structures = world == null || world.generateStructures;
        lanMultiplayer.startHost("Jugador", seed, mode, cheats, chest, flat,
                difficulty, structures, createLanListener(true, world));
        if (homeScreen != null) homeScreen.setMultiplayerStatus(world == null
                ? "Creando partida y publicándola en la red local…"
                : "Abriendo «" + world.name + "» en la red local…");
    }

    private void searchLanGames() {
        if (lanMultiplayer == null) return;
        lanMultiplayer.setContentFingerprint(new ModManager(this).enabledModsFingerprint());
        lanMultiplayer.discover(createLanListener(false));
        if (homeScreen != null) homeScreen.setNearbyGames(java.util.Collections.emptyList());
    }

    private void joinLanGame(LanMultiplayerService.GameInfo game) {
        if (lanMultiplayer == null || game == null) return;
        lanMultiplayer.setContentFingerprint(new ModManager(this).enabledModsFingerprint());
        WorldManager.WorldInfo localWorld = worldManager.createWorld(
                game.name + " (LAN)", game.worldSeed, game.gameMode, game.allowCheats,
                game.starterChest, game.flatWorld, game.difficulty, game.generateStructures, false);
        if (localWorld == null) {
            Toast.makeText(this, "No se pudo preparar el mundo compartido. Comprueba el espacio disponible.",
                    Toast.LENGTH_LONG).show();
            return;
        }
        lanMultiplayer.join(game, "Jugador", createLanListener(false, localWorld));
        if (homeScreen != null) homeScreen.setMultiplayerStatus("Conectando a " + game.name + "…");
    }

    private void showLoading(String title, String detail) {
        FrameLayout overlay = new FrameLayout(this);
        overlay.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{0xf2211a16, 0xf23a2b20, 0xf2211a16}));
        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setGravity(Gravity.CENTER);
        card.setPadding(dp(24), dp(22), dp(24), dp(22));
        GradientDrawable cardBg = new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{0xff423126, 0xff33271e});
        cardBg.setCornerRadius(dp(20));
        cardBg.setStroke(dp(1), 0x77658da1);
        card.setBackground(cardBg);
        card.setElevation(dp(8));

        loadingProgress = new ProgressBar(this, null, android.R.attr.progressBarStyleHorizontal);
        loadingProgress.setIndeterminate(false);
        loadingProgress.setMax(3);
        loadingProgress.setProgress(0);
        LinearLayout.LayoutParams progressParams = new LinearLayout.LayoutParams(-1, dp(7));
        progressParams.bottomMargin = dp(12);
        card.addView(loadingProgress, progressParams);

        TextView titleView = statusText(title, 14, 0xffffffff, true);
        titleView.setGravity(Gravity.CENTER);
        card.addView(titleView);
        TextView detailView = statusText(detail, 10, 0xffd2c0a7, false);
        detailView.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams detailParams = new LinearLayout.LayoutParams(-1, -2);
        detailParams.topMargin = dp(7);
        card.addView(detailView, detailParams);
        loadingProgressLabel = detailView;

        FrameLayout.LayoutParams cardParams = new FrameLayout.LayoutParams(
                Math.min(getResources().getDisplayMetrics().widthPixels - dp(40), dp(420)),
                -2, Gravity.CENTER);
        overlay.addView(card, cardParams);
        loadingOverlay = overlay;
        root.addView(overlay, new FrameLayout.LayoutParams(-1, -1));
        root.bringChildToFront(overlay);
    }

    private void updateLoadingProgress(String stage, int completed, int total) {
        if (loadingOverlay == null || loadingProgress == null || loadingProgressLabel == null) return;
        final int safeTotal = Math.max(1, total);
        final int safeCompleted = Math.max(0, Math.min(safeTotal, completed));
        loadingProgress.setMax(safeTotal);
        loadingProgress.setProgress(safeCompleted);
        loadingProgressLabel.setText(stage + " · " + safeCompleted + "/" + safeTotal);
    }

    private void showEngineError(String title, String detail) {
        mainHandler.removeCallbacks(engineTimeout);
        if (loadingOverlay == null) showLoading(title, detail);
        loadingOverlay.removeAllViews();
        loadingOverlay.setBackground(new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{0xf2211a16, 0xf23a2b20, 0xf2211a16}));

        LinearLayout card = new LinearLayout(this);
        card.setOrientation(LinearLayout.VERTICAL);
        card.setGravity(Gravity.CENTER);
        card.setPadding(dp(22), dp(20), dp(22), dp(18));
        GradientDrawable bg = new GradientDrawable(GradientDrawable.Orientation.TL_BR,
                new int[]{0xff463428, 0xff33271e});
        bg.setCornerRadius(dp(19));
        bg.setStroke(dp(1), 0xffa56e65);
        card.setBackground(bg);
        card.setElevation(dp(8));

        TextView symbol = statusText("!", 29, 0xffffb19a, true);
        symbol.setGravity(Gravity.CENTER);
        card.addView(symbol);
        TextView heading = statusText(title, 15, Color.WHITE, true);
        heading.setGravity(Gravity.CENTER);
        LinearLayout.LayoutParams hp = new LinearLayout.LayoutParams(-1, -2);
        hp.topMargin = dp(7);
        card.addView(heading, hp);
        TextView message = statusText(detail, 10, 0xffc4d1d9, false);
        message.setGravity(Gravity.CENTER);
        message.setTextIsSelectable(true);
        message.setMovementMethod(new android.text.method.ScrollingMovementMethod());
        ScrollView diagnosticScroll = new ScrollView(this);
        diagnosticScroll.setFillViewport(false);
        diagnosticScroll.setVerticalScrollBarEnabled(true);
        diagnosticScroll.setOverScrollMode(View.OVER_SCROLL_IF_CONTENT_SCROLLS);
        diagnosticScroll.addView(message, new ScrollView.LayoutParams(-1, -2));
        LinearLayout.LayoutParams mp = new LinearLayout.LayoutParams(-1, dp(112));
        mp.topMargin = dp(8);
        card.addView(diagnosticScroll, mp);

        TextView copyDiagnostics = statusButton("COPIAR DIAGNÓSTICO", false);
        LinearLayout.LayoutParams copyParams = new LinearLayout.LayoutParams(-1, dp(34));
        copyParams.topMargin = dp(9);
        card.addView(copyDiagnostics, copyParams);
        copyDiagnostics.setOnClickListener(v -> {
            ClipboardManager clipboard = (ClipboardManager) getSystemService(CLIPBOARD_SERVICE);
            if (clipboard != null) {
                clipboard.setPrimaryClip(ClipData.newPlainText("Minefade - diagnóstico de arranque", detail));
                Toast.makeText(this, "Diagnóstico copiado", Toast.LENGTH_SHORT).show();
            }
        });

        LinearLayout actions = new LinearLayout(this);
        actions.setGravity(Gravity.CENTER);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        LinearLayout.LayoutParams ap = new LinearLayout.LayoutParams(-1, dp(42));
        ap.topMargin = dp(16);
        card.addView(actions, ap);
        TextView retry = statusButton("REINTENTAR", false);
        retry.setOnClickListener(v -> startGame(requestedMultiplayer, requestedPlayerSlot, requestedWorld));
        actions.addView(retry, new LinearLayout.LayoutParams(0, -1, 1f));
        TextView safe = statusButton("MODO SEGURO", true);
        safe.setOnClickListener(v -> {
            getSharedPreferences("minefade_ui", MODE_PRIVATE).edit()
                    .putInt("graphics_quality", 0)
                    .putInt("render_distance", 0)
                    .putBoolean("water_waves", false)
                    .putBoolean("contact_shadows", false)
                    .putBoolean("lod_enabled", false)
                    .apply();
            startGame(requestedMultiplayer, requestedPlayerSlot, requestedWorld);
        });
        LinearLayout.LayoutParams safeParams = new LinearLayout.LayoutParams(0, -1, 1f);
        safeParams.leftMargin = dp(6);
        actions.addView(safe, safeParams);
        TextView back = statusButton("VOLVER", false);
        back.setOnClickListener(v -> showHome());
        LinearLayout.LayoutParams backParams = new LinearLayout.LayoutParams(0, -1, 1f);
        backParams.leftMargin = dp(6);
        actions.addView(back, backParams);

        FrameLayout.LayoutParams cardParams = new FrameLayout.LayoutParams(
                Math.min(getResources().getDisplayMetrics().widthPixels - dp(36), dp(440)),
                -2, Gravity.CENTER);
        loadingOverlay.addView(card, cardParams);
        root.bringChildToFront(loadingOverlay);
    }

    private TextView statusText(String value, int size, int color, boolean bold) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(size);
        view.setTextColor(color);
        view.setTypeface(android.graphics.Typeface.create("sans-serif",
                bold ? android.graphics.Typeface.BOLD : android.graphics.Typeface.NORMAL));
        view.setIncludeFontPadding(false);
        return view;
    }

    private TextView statusButton(String value, boolean primary) {
        TextView view = statusText(value, 10, primary ? 0xff112219 : 0xffedf4f7, true);
        view.setGravity(Gravity.CENTER);
        GradientDrawable bg = new GradientDrawable(GradientDrawable.Orientation.TOP_BOTTOM,
                primary ? new int[]{0xffb8f27b, 0xff81d15b}
                        : new int[]{0xff49372a, 0xff403126});
        bg.setCornerRadius(dp(10));
        bg.setStroke(dp(1), primary ? 0xffffdca5 : 0xffb69a75);
        view.setBackground(bg);
        return view;
    }

    private void hideLoadingOverlay() {
        if (loadingOverlay == null) return;
        FrameLayout old = loadingOverlay;
        loadingOverlay = null;
        old.animate().alpha(0f).setDuration(220L).withEndAction(() -> {
            if (old.getParent() == root) root.removeView(old);
        }).start();
    }

    private int dp(float value) {
        return Math.round(value * getResources().getDisplayMetrics().density);
    }

    @Override
    public void onBackPressed() {
        if (hudLayoutEditor != null) {
            closeHudLayoutEditor();
            if (surfaceView != null && engineReady)
                surfaceView.dispatchFallbackAction(4, true);
        } else if (surfaceView != null) {
            showHome();
        } else {
            super.onBackPressed();
        }
    }

    @Override
    protected void onPause() {
        activityResumed = false;
        mainHandler.removeCallbacks(exitPoll);
        mainHandler.removeCallbacks(engineTimeout);
        mainHandler.removeCallbacks(progressionRefresh);
        mainHandler.removeCallbacks(fallbackQuickbarRefresh);
        mainHandler.removeCallbacks(fallbackHudRefresh);
        clearFallbackPointerStates();
        if (surfaceView != null) {
            saveCurrentWorldPreview();
            if (engineReady && !surfaceView.pauseNativeEngine()) {
                // Android may suspend the process immediately after onPause.
                // Remember the failed save and report it when the activity returns.
                saveFailurePending = true;
                android.util.Log.e("Minefade", "World save was not confirmed during Activity.onPause");
            } else if (!engineReady) {
                surfaceView.pauseNativeEngine();
            }
            surfaceView.onPause();
        }
        super.onPause();
    }

    @Override
    protected void onResume() {
        super.onResume();
        activityResumed = true;
        applyImmersiveMode();
        if (saveFailurePending) {
            saveFailurePending = false;
            Toast.makeText(this,
                    "No se pudo confirmar el último guardado. Comprueba el mundo antes de continuar.",
                    Toast.LENGTH_LONG).show();
        }
        if (surfaceView != null) {
            surfaceView.onResume();
            surfaceView.resumeNativeEngine();
            if (engineReady) {
                mainHandler.post(exitPoll);
                mainHandler.post(progressionRefresh);
                if (fallbackOverlay != null) {
                    mainHandler.post(fallbackQuickbarRefresh);
                    mainHandler.post(fallbackHudRefresh);
                }
            }
        }
    }

    @Override
    protected void onDestroy() {
        mainHandler.removeCallbacks(exitPoll);
        mainHandler.removeCallbacks(engineTimeout);
        mainHandler.removeCallbacks(progressionRefresh);
        if (lanMultiplayer != null) lanMultiplayer.close();
        if (soundEffects != null) soundEffects.release();
        super.onDestroy();
    }
}
