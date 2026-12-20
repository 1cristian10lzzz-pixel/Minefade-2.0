package com.minefade.nativeengine;

import android.content.Context;
import android.graphics.Color;
import android.graphics.drawable.GradientDrawable;
import android.view.Gravity;
import android.view.MotionEvent;
import android.view.View;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;

/** In-game drag editor for the six shared HUD layout groups:
 * movement, jump, quickbar, topbar, minimap and vitals. */
public final class HudControlLayoutEditor extends FrameLayout {
    public interface Listener {
        void onSave(float[] layout);
        void onClose();
    }

    private final Listener listener;
    private final boolean leftHanded;
    private final float density;
    private final float[] values;
    private final TextView[] handles = new TextView[HudControlLayout.GROUP_COUNT];
    private final float[] downX = new float[HudControlLayout.GROUP_COUNT];
    private final float[] downY = new float[HudControlLayout.GROUP_COUNT];
    private final int[] startLeft = new int[HudControlLayout.GROUP_COUNT];
    private final int[] startTop = new int[HudControlLayout.GROUP_COUNT];

    public HudControlLayoutEditor(Context context, float[] initialLayout,
                                   boolean leftHanded, Listener listener) {
        super(context);
        this.listener = listener;
        this.leftHanded = leftHanded;
        density = context.getResources().getDisplayMetrics().density;
        values = HudControlLayout.sanitize(initialLayout);

        setClickable(true);
        setFocusable(true);
        setBackgroundColor(0xc910151b);
        setClipChildren(false);
        setClipToPadding(false);

        TextView title = text("PERSONALIZAR CONTROLES", 14, Color.WHITE, true);
        title.setGravity(Gravity.CENTER);
        title.setPadding(dp(10), dp(8), dp(10), dp(8));
        title.setBackground(background(0xdd30271f, 0xffe0bd86, 10));
        FrameLayout.LayoutParams titleParams = new FrameLayout.LayoutParams(-2, dp(42),
                Gravity.TOP | Gravity.CENTER_HORIZONTAL);
        titleParams.topMargin = dp(8);
        addView(title, titleParams);

        for (int group = 0; group < HudControlLayout.GROUP_COUNT; ++group) {
            final int index = group;
            TextView handle = text(HudControlLayout.groupName(group), 9,
                    Color.WHITE, true);
            handle.setGravity(Gravity.CENTER);
            handle.setPadding(dp(4), dp(3), dp(4), dp(3));
            handle.setBackground(background(0xd945382b, 0xffffd18a, 8));
            handle.setContentDescription("Arrastrar " + HudControlLayout.groupName(group));
            handle.setOnTouchListener((view, event) -> drag(index, view, event));
            handles[group] = handle;
            addView(handle, new FrameLayout.LayoutParams(
                    dp(HudControlLayout.widthDp(group)),
                    dp(HudControlLayout.heightDp(group)),
                    Gravity.TOP | Gravity.LEFT));
        }

        LinearLayout actions = new LinearLayout(context);
        actions.setOrientation(LinearLayout.HORIZONTAL);
        actions.setGravity(Gravity.CENTER);
        actions.setPadding(dp(6), dp(5), dp(6), dp(5));
        actions.setBackground(background(0xee211b16, 0xffc9a36f, 9));
        addAction(actions, "GUARDAR", true, () -> {
            if (this.listener != null) this.listener.onSave(values.clone());
        });
        addAction(actions, "CANCELAR", false, () -> {
            if (this.listener != null) this.listener.onClose();
        });
        addAction(actions, "RESTABLECER", false, () -> {
            float[] defaults = HudControlLayout.defaults(this.leftHanded);
            System.arraycopy(defaults, 0, values, 0, values.length);
            placeHandles();
        });
        FrameLayout.LayoutParams actionParams = new FrameLayout.LayoutParams(-2, dp(48),
                Gravity.BOTTOM | Gravity.CENTER_HORIZONTAL);
        actionParams.bottomMargin = dp(10);
        addView(actions, actionParams);

        addOnLayoutChangeListener((view, left, top, right, bottom,
                                   oldLeft, oldTop, oldRight, oldBottom) -> {
            if (right - left != oldRight - oldLeft || bottom - top != oldBottom - oldTop)
                placeHandles();
        });
        post(this::placeHandles);
    }

    public float[] getLayoutValues() {
        return values.clone();
    }

    private boolean drag(int group, View view, MotionEvent event) {
        FrameLayout.LayoutParams params = (FrameLayout.LayoutParams) view.getLayoutParams();
        switch (event.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                downX[group] = event.getRawX();
                downY[group] = event.getRawY();
                startLeft[group] = params.leftMargin;
                startTop[group] = params.topMargin;
                view.bringToFront();
                return true;
            case MotionEvent.ACTION_MOVE: {
                int maxLeft = Math.max(0, getWidth() - view.getWidth());
                int maxTop = Math.max(0, getHeight() - view.getHeight());
                params.leftMargin = Math.max(0, Math.min(maxLeft,
                        startLeft[group] + Math.round(event.getRawX() - downX[group])));
                params.topMargin = Math.max(0, Math.min(maxTop,
                        startTop[group] + Math.round(event.getRawY() - downY[group])));
                view.setLayoutParams(params);
                updateNormalized(group, params.leftMargin, params.topMargin, maxLeft, maxTop);
                return true;
            }
            case MotionEvent.ACTION_UP:
            case MotionEvent.ACTION_CANCEL:
                updateNormalized(group, params.leftMargin, params.topMargin,
                        Math.max(0, getWidth() - view.getWidth()),
                        Math.max(0, getHeight() - view.getHeight()));
                view.performClick();
                return true;
            default:
                return true;
        }
    }

    private void updateNormalized(int group, int left, int top, int maxLeft, int maxTop) {
        if (group == HudControlLayout.QUICKBAR) {
            float widthDp = getWidth() / density;
            float available = Math.max(0.0f, widthDp - 2.0f * 10.0f - 76.0f - 8.0f);
            float slot = Math.max(16.0f, Math.min(30.0f,
                    (available - (8.0f * 3.0f + 2.0f * 4.0f + 2.0f)) / 9.0f));
            float barWidth = 9.0f * slot + (8.0f * 3.0f + 2.0f * 4.0f + 2.0f);
            float range = Math.max(0.0f, available - barWidth);
            values[group * 2] = range == 0.0f ? 0.0f : Math.max(0f, Math.min(1f,
                    (left / density - 94.0f) / range));
        } else {
            values[group * 2] = maxLeft == 0 ? 0.0f : Math.max(0f, Math.min(1f, left / (float) maxLeft));
        }
        values[group * 2 + 1] = maxTop == 0 ? 0.0f : Math.max(0f, Math.min(1f, top / (float) maxTop));
    }

    private void placeHandles() {
        if (getWidth() <= 0 || getHeight() <= 0) return;
        for (int group = 0; group < handles.length; ++group) {
            TextView view = handles[group];
            if (view == null) continue;
            int width = dp(HudControlLayout.widthDp(group));
            int height = dp(HudControlLayout.heightDp(group));
            int left;
            int top;
            if (group == HudControlLayout.QUICKBAR) {
                float widthDp = getWidth() / density;
                float available = Math.max(0.0f, widthDp - 2.0f * 10.0f - 76.0f - 8.0f);
                float slot = Math.max(16.0f, Math.min(30.0f,
                        (available - (8.0f * 3.0f + 2.0f * 4.0f + 2.0f)) / 9.0f));
                float barWidth = 9.0f * slot + (8.0f * 3.0f + 2.0f * 4.0f + 2.0f);
                width = Math.round(barWidth * density);
                float range = Math.max(0.0f, available - barWidth);
                left = dp(94.0f + values[group * 2] * range);
                top = HudControlLayout.topPx(values, group, getHeight(), height);
            } else {
                left = HudControlLayout.leftPx(values, group, getWidth(), width);
                top = HudControlLayout.topPx(values, group, getHeight(), height);
            }
            FrameLayout.LayoutParams params = (FrameLayout.LayoutParams) view.getLayoutParams();
            params.width = width;
            params.height = height;
            params.gravity = Gravity.TOP | Gravity.LEFT;
            params.leftMargin = left;
            params.topMargin = top;
            view.setLayoutParams(params);
        }
    }

    private void addAction(LinearLayout row, String label, boolean primary, Runnable action) {
        TextView button = text(label, 9, Color.WHITE, true);
        button.setGravity(Gravity.CENTER);
        button.setPadding(dp(8), 0, dp(8), 0);
        button.setBackground(background(primary ? 0xff795a39 : 0xff443528,
                primary ? 0xffffdca5 : 0xffb69a75, 7));
        button.setOnClickListener(view -> action.run());
        LinearLayout.LayoutParams params = new LinearLayout.LayoutParams(-2, dp(36));
        if (row.getChildCount() > 0) params.leftMargin = dp(5);
        row.addView(button, params);
    }

    private TextView text(String label, int size, int color, boolean bold) {
        TextView view = new TextView(getContext());
        view.setText(label);
        view.setTextSize(size);
        view.setTextColor(color);
        view.setTypeface(android.graphics.Typeface.create("sans-serif",
                bold ? android.graphics.Typeface.BOLD : android.graphics.Typeface.NORMAL));
        view.setIncludeFontPadding(false);
        return view;
    }

    private GradientDrawable background(int fill, int stroke, int radiusDp) {
        GradientDrawable drawable = new GradientDrawable();
        drawable.setColor(fill);
        drawable.setCornerRadius(dp(radiusDp));
        drawable.setStroke(dp(1), stroke);
        return drawable;
    }

    private int dp(float value) {
        return Math.round(value * density);
    }
}
