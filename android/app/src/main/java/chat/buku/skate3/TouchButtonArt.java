package chat.buku.skate3;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.drawable.Drawable;
import java.util.HashMap;
import java.util.Map;

/** Transparent vector traces of button artwork by u/antideodorant on Reddit. */
final class TouchButtonArt {
    private final Map<String, Drawable> icons = new HashMap<>();

    TouchButtonArt(Context context) {
        add(context, "A", R.drawable.touch_art_a);
        add(context, "B", R.drawable.touch_art_b);
        add(context, "X", R.drawable.touch_art_x);
        add(context, "Y", R.drawable.touch_art_y);
        add(context, "BACK", R.drawable.touch_art_back);
        add(context, "START", R.drawable.touch_art_start);
        add(context, "LB", R.drawable.touch_art_lb);
        add(context, "LT", R.drawable.touch_art_lt);
        add(context, "RT", R.drawable.touch_art_rt);
        add(context, "LT+RT", R.drawable.touch_art_both_triggers);
    }

    private void add(Context context, String name, int resource) {
        Drawable icon = context.getDrawable(resource);
        if (icon != null) icons.put(name, icon.mutate());
    }

    boolean draw(Canvas canvas, String name, float left, float top,
                 float right, float bottom, boolean pressed) {
        Drawable icon = icons.get(name);
        if (icon == null || right <= left || bottom <= top) return false;
        float scale = Math.min((right - left) / icon.getIntrinsicWidth(),
                               (bottom - top) / icon.getIntrinsicHeight());
        float width = icon.getIntrinsicWidth() * scale;
        float height = icon.getIntrinsicHeight() * scale;
        float x = (left + right - width) / 2;
        float y = (top + bottom - height) / 2;
        icon.setBounds(Math.round(x), Math.round(y), Math.round(x + width), Math.round(y + height));
        icon.setAlpha(pressed ? 255 : 220);
        icon.draw(canvas);
        return true;
    }
}
