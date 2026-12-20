package com.minefade.nativeengine;

import android.content.Context;
import android.content.SharedPreferences;
import android.os.Build;
import android.util.Log;

/**
 * Small persistent breadcrumb trail for diagnosing process deaths that bypass
 * Java exception handlers (for example SIGSEGV in a native render thread).
 * Writes only when a major engine stage changes, never once per frame.
 */
public final class CrashDiagnostics {
    private static final String TAG = "MinefadeCrashStage";
    private static final String PREFS = "minefade_crash_diagnostics";
    private static final String KEY_TRAIL = "trail";
    private static final int MAX_TRAIL_CHARS = 12000;

    private CrashDiagnostics() {}

    public static synchronized void mark(Context context, String stage, String detail) {
        if (context == null || stage == null) return;
        try {
            SharedPreferences preferences = context.getApplicationContext()
                    .getSharedPreferences(PREFS, Context.MODE_PRIVATE);
            String safeDetail = detail == null ? "" : detail.replace('\n', ' ').replace('\r', ' ');
            if (safeDetail.length() > 600) safeDetail = safeDetail.substring(0, 600);
            String entry = System.currentTimeMillis()
                    + " | " + stage
                    + " | thread=" + Thread.currentThread().getName()
                    + " | " + safeDetail;
            String previous = preferences.getString(KEY_TRAIL, "");
            String combined = previous.isEmpty() ? entry : previous + "\n" + entry;
            if (combined.length() > MAX_TRAIL_CHARS) {
                combined = combined.substring(combined.length() - MAX_TRAIL_CHARS);
                int firstLine = combined.indexOf('\n');
                if (firstLine >= 0) combined = combined.substring(firstLine + 1);
            }
            // commit() is intentional: the last stage must survive SIGSEGV/SIGABRT.
            preferences.edit()
                    .putString(KEY_TRAIL, combined)
                    .putString("last_stage", stage)
                    .putLong("last_stage_time_ms", System.currentTimeMillis())
                    .commit();
            Log.i(TAG, entry);
        } catch (RuntimeException error) {
            Log.w(TAG, "Could not persist engine stage " + stage, error);
        }
    }

    public static String report(Context context) {
        if (context == null) return "No hay contexto para leer las etapas guardadas.";
        try {
            SharedPreferences preferences = context.getApplicationContext()
                    .getSharedPreferences(PREFS, Context.MODE_PRIVATE);
            String trail = preferences.getString(KEY_TRAIL, "");
            if (trail.isEmpty()) return "No hay etapas internas guardadas antes del cierre.";
            return "Última etapa: " + preferences.getString("last_stage", "desconocida")
                    + "\nVersión Android: " + Build.VERSION.RELEASE
                    + " (API " + Build.VERSION.SDK_INT + ")"
                    + "\nFabricante/modelo: " + Build.MANUFACTURER + " / " + Build.MODEL
                    + "\nHistorial de etapas (más reciente al final):\n" + trail;
        } catch (RuntimeException error) {
            return "No se pudo leer el historial de etapas: " + error.getClass().getSimpleName();
        }
    }
}
