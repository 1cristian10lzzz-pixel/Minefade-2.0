package com.minefade.nativeengine;

import android.content.Context;
import android.content.SharedPreferences;

/**
 * The single saved layout contract shared by the RmlUi HUD and Android recovery HUD.
 * Coordinates are normalized against the available area after the control's own size
 * has been subtracted, so a saved layout survives density and orientation changes.
 */
public final class HudControlLayout {
    public static final int GROUP_COUNT = 6;
    public static final int VALUE_COUNT = GROUP_COUNT * 2;

    public static final int MOVEMENT = 0;
    public static final int JUMP = 1;
    public static final int QUICKBAR = 2;
    public static final int TOPBAR = 3;
    public static final int MINIMAP = 4;
    public static final int VITALS = 5;

    private static final String PREFERENCES = "minefade_ui";
    private static final String LAYOUT_KEY = "hud_control_layout_v1";

    private static final String[] GROUP_NAMES = {
            "MOVIMIENTO", "SALTO", "BARRA RÁPIDA",
            "CHAT · MAPA · INV · 3D · PAUSA", "MINIMAPA", "VIDA · HAMBRE · XP"
    };

    // Approximate logical group bounds used by the draggable editor (dp).
    private static final int[] WIDTH_DP = {132, 48, 320, 340, 102, 82};
    private static final int[] HEIGHT_DP = {132, 48, 44, 38, 128, 58};

    private HudControlLayout() { }

    public static float[] defaults(boolean leftHanded) {
        return new float[] {
                leftHanded ? 0.82f : 0.02f, 0.60f,   // four-way pad + crouch
                leftHanded ? 0.02f : 0.91f, 0.73f,   // jump
                0.34f, 0.90f,                        // nine-slot quickbar
                0.98f, 0.02f,                        // fps + top action row at the right edge
                0.98f, 0.20f,                        // live minimap below the top action row
                0.02f, 0.86f                         // health, hunger, xp
        };
    }

    public static float[] load(Context context, boolean leftHanded) {
        float[] fallback = defaults(leftHanded);
        if (context == null) return fallback;
        String encoded = context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE)
                .getString(LAYOUT_KEY, "");
        if (encoded == null || encoded.isEmpty()) return fallback;
        String[] values = encoded.split(",", -1);
        if (values.length != VALUE_COUNT) return fallback;
        float[] parsed = new float[VALUE_COUNT];
        try {
            for (int i = 0; i < VALUE_COUNT; ++i) {
                parsed[i] = Float.parseFloat(values[i]);
                if (Float.isNaN(parsed[i]) || Float.isInfinite(parsed[i])) return fallback;
            }
        } catch (NumberFormatException error) {
            return fallback;
        }
        return sanitize(parsed);
    }

    public static void save(Context context, float[] values) {
        if (context == null) return;
        float[] safe = sanitize(values);
        StringBuilder encoded = new StringBuilder(128);
        for (int i = 0; i < safe.length; ++i) {
            if (i != 0) encoded.append(',');
            encoded.append(Float.toString(safe[i]));
        }
        context.getSharedPreferences(PREFERENCES, Context.MODE_PRIVATE)
                .edit().putString(LAYOUT_KEY, encoded.toString()).apply();
    }

    public static float[] sanitize(float[] values) {
        float[] safe = values == null || values.length != VALUE_COUNT
                ? defaults(false) : values.clone();
        for (int i = 0; i < safe.length; ++i) {
            float value = safe[i];
            if (Float.isNaN(value) || Float.isInfinite(value)) value = 0.0f;
            safe[i] = Math.max(0.0f, Math.min(1.0f, value));
        }
        return safe;
    }

    public static int leftPx(float[] values, int group, int parentWidth, int controlWidth) {
        float[] safe = sanitize(values);
        int index = group * 2;
        return Math.round(safe[index] * Math.max(0, parentWidth - controlWidth));
    }

    public static int topPx(float[] values, int group, int parentHeight, int controlHeight) {
        float[] safe = sanitize(values);
        int index = group * 2 + 1;
        return Math.round(safe[index] * Math.max(0, parentHeight - controlHeight));
    }

    public static float[] move(float[] values, int group, float x, float y) {
        if (group < 0 || group >= GROUP_COUNT) return sanitize(values);
        float[] safe = sanitize(values);
        safe[group * 2] = Math.max(0.0f, Math.min(1.0f, x));
        safe[group * 2 + 1] = Math.max(0.0f, Math.min(1.0f, y));
        return safe;
    }

    public static int widthDp(int group) {
        return group >= 0 && group < GROUP_COUNT ? WIDTH_DP[group] : 64;
    }

    public static int heightDp(int group) {
        return group >= 0 && group < GROUP_COUNT ? HEIGHT_DP[group] : 48;
    }

    public static String groupName(int group) {
        return group >= 0 && group < GROUP_COUNT ? GROUP_NAMES[group] : "CONTROL";
    }
}
