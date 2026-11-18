package com.cowkillers.darkwatch;

import android.content.Context;

import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

// The touch layout file the native side reads (native/touch.cpp: layout.toml in
// the app's own folder, ExeDir): its preset, opacity, size, skin and stick, and
// one [controls.<id>] table per control with x/y/r/hidden.
//
// The preset tables below are the native side's own kTwoFinger/kThreeFinger/
// kFourFinger, copied from native/touch.cpp — same ids, same order, same
// numbers — so the launcher writes exactly what the host would use. The
// Darkwatch default is the "default" preset with the Black-only controls
// hidden and the fire button bigger (see kDarkwatchOverrides).
//
// The launcher writes this file only when it does not exist yet, so a layout
// the player moved around in the in-game editor is never overwritten. Picking
// another preset in the launcher resets the controls to that preset's places,
// exactly as the in-game preset switch does.
final class TouchLayout {
    // ids in native/touch.cpp kButtons order, then the stick
    private static final String[] IDS = {
        "fire", "fire_left", "aim", "mode", "melee", "use", "grenade", "reload",
        "crouch", "weapon", "health", "map", "pause", "gyro", "back", "suppressor",
        "dpad_up", "dpad_down", "dpad_left", "dpad_right", "panel", "enter", "zoom",
        "stick"};
    // x, y, r per control, in IDS order (centre as shares of the screen, radius
    // in screen heights)
    private static final float[][] DEFAULT = {
        {0.924f, 0.66f, 0.095f}, {0.059f, 0.40f, 0.065f}, {0.969f, 0.40f, 0.065f}, {0.91f, 0.40f, 0.045f},
        {0.843f, 0.56f, 0.05f}, {0.789f, 0.40f, 0.055f}, {0.784f, 0.70f, 0.05f}, {0.838f, 0.84f, 0.055f},
        {0.964f, 0.88f, 0.05f}, {0.50f, 0.90f, 0.05f}, {0.559f, 0.90f, 0.045f}, {0.473f, 0.07f, 0.04f},
        {0.527f, 0.07f, 0.04f}, {0.419f, 0.07f, 0.04f},
        {0.036f, 0.08f, 0.045f}, {0.70f, 0.56f, 0.042f},
        {0.11f, 0.60f, 0.048f}, {0.11f, 0.80f, 0.048f}, {0.064f, 0.70f, 0.048f}, {0.156f, 0.70f, 0.048f},
        {0.581f, 0.07f, 0.04f},
        {0.92f, 0.78f, 0.07f},
        {0.715f, 0.40f, 0.05f},
        {0.108f, 0.70f, 0.12f},
    };
    private static final float[][] THREE = {
        {0.90f, 0.68f, 0.08f}, {0.07f, 0.32f, 0.085f}, {0.955f, 0.42f, 0.06f}, {0.875f, 0.42f, 0.042f},
        {0.80f, 0.60f, 0.045f}, {0.765f, 0.40f, 0.05f}, {0.745f, 0.76f, 0.045f}, {0.84f, 0.87f, 0.05f},
        {0.955f, 0.88f, 0.05f}, {0.50f, 0.90f, 0.05f}, {0.559f, 0.90f, 0.045f}, {0.473f, 0.07f, 0.04f},
        {0.527f, 0.07f, 0.04f}, {0.419f, 0.07f, 0.04f},
        {0.036f, 0.08f, 0.045f}, {0.69f, 0.56f, 0.042f},
        {0.11f, 0.60f, 0.048f}, {0.11f, 0.80f, 0.048f}, {0.064f, 0.70f, 0.048f}, {0.156f, 0.70f, 0.048f},
        {0.581f, 0.07f, 0.04f},
        {0.92f, 0.78f, 0.07f},
        {0.69f, 0.40f, 0.045f},
        {0.13f, 0.72f, 0.12f},
    };
    private static final float[][] FOUR = {
        {0.90f, 0.70f, 0.075f}, {0.07f, 0.32f, 0.085f}, {0.93f, 0.30f, 0.07f}, {0.97f, 0.55f, 0.04f},
        {0.78f, 0.55f, 0.045f}, {0.73f, 0.38f, 0.05f}, {0.72f, 0.75f, 0.045f}, {0.80f, 0.87f, 0.05f},
        {0.83f, 0.24f, 0.05f}, {0.50f, 0.90f, 0.05f}, {0.559f, 0.90f, 0.045f}, {0.473f, 0.07f, 0.04f},
        {0.527f, 0.07f, 0.04f}, {0.419f, 0.07f, 0.04f},
        {0.036f, 0.08f, 0.045f}, {0.655f, 0.55f, 0.042f},
        {0.11f, 0.60f, 0.048f}, {0.11f, 0.80f, 0.048f}, {0.064f, 0.70f, 0.048f}, {0.156f, 0.70f, 0.048f},
        {0.581f, 0.07f, 0.04f},
        {0.92f, 0.78f, 0.07f},
        {0.655f, 0.38f, 0.045f},
        {0.13f, 0.72f, 0.12f},
    };
    // Darkwatch changes on top of the "default" preset:
    // - fire bigger (r 0.095 -> 0.100): the main button under the right thumb
    // - reload bigger (r 0.055 -> 0.060)
    // - fire_left hidden: the stick already owns the left side
    // - mode, suppressor hidden: Black-only (firing mode, silencer), no
    //   Darkwatch mapping yet — the hooks agent owns the button set; a hidden
    //   control can be shown again in the in-game editor
    // The grenade slot stays visible: it is the powers slot until the hooks
    // agent gives Darkwatch its own powers button.
    private static final Map<String, float[]> DARKWATCH_OVERRIDES = new HashMap<>();
    private static final Map<String, Boolean> DARKWATCH_HIDDEN = new HashMap<>();
    static {
        DARKWATCH_OVERRIDES.put("fire", new float[] {0.924f, 0.66f, 0.100f});
        DARKWATCH_OVERRIDES.put("reload", new float[] {0.838f, 0.84f, 0.060f});
        DARKWATCH_HIDDEN.put("fire_left", true);
        DARKWATCH_HIDDEN.put("mode", true);
        DARKWATCH_HIDDEN.put("suppressor", true);
    }

    static final String PRESET_DEFAULT = "default";
    static final String PRESET_THREE = "three";
    static final String PRESET_FOUR = "four";
    private static final float OPACITY_DEFAULT = 0.85f;
    private static final float SCALE_DEFAULT = 1.0f;

    private TouchLayout() {}

    static File file(Context context) {
        File own = context.getExternalFilesDir(null);
        return own == null ? null : new File(own, "layout.toml");
    }

    static float[][] presetPlaces(String preset) {
        if (PRESET_THREE.equals(preset)) return THREE;
        if (PRESET_FOUR.equals(preset)) return FOUR;
        return DEFAULT;
    }

    // the Darkwatch default file, only when there is none yet
    static void ensureDefault(Context context) {
        File f = file(context);
        if (f == null || f.exists()) return;
        writeFile(f, PRESET_DEFAULT, OPACITY_DEFAULT, SCALE_DEFAULT, "xbox", "floating");
    }

    // back to the Darkwatch default: delete the player's layout and write it again
    static void restoreDefault(Context context) {
        File f = file(context);
        if (f == null) return;
        f.delete();
        ensureDefault(context);
    }

    static String currentPreset(Context context) {
        File f = file(context);
        String v = f == null ? null : topLevel(f, "preset");
        return v == null ? PRESET_DEFAULT : v.replace("\"", "").trim();
    }

    static float currentOpacity(Context context) {
        File f = file(context);
        String v = f == null ? null : topLevel(f, "opacity");
        try {
            return v == null ? OPACITY_DEFAULT : Float.parseFloat(v.trim());
        } catch (NumberFormatException e) {
            return OPACITY_DEFAULT;
        }
    }

    static float currentScale(Context context) {
        File f = file(context);
        String v = f == null ? null : topLevel(f, "scale");
        try {
            return v == null ? SCALE_DEFAULT : Float.parseFloat(v.trim());
        } catch (NumberFormatException e) {
            return SCALE_DEFAULT;
        }
    }

    // a new preset: the controls go back to that preset's places (the Darkwatch
    // overrides only apply to "default"), the player's opacity/scale/skin/stick kept
    static void setPreset(Context context, String preset) {
        File f = file(context);
        if (f == null) return;
        String skin = topLevel(f, "skin");
        String stick = topLevel(f, "stick");
        writeFile(f, preset, currentOpacity(context), currentScale(context),
                skin == null ? "xbox" : skin.replace("\"", "").trim(),
                stick == null ? "floating" : stick.replace("\"", "").trim());
    }

    static void setOpacity(Context context, float opacity) {
        File f = file(context);
        if (f == null) return;
        if (!f.exists()) ensureDefault(context);
        setTopLevel(f, "opacity", String.format(Locale.US, "%.2f", opacity));
    }

    static void setScale(Context context, float scale) {
        File f = file(context);
        if (f == null) return;
        if (!f.exists()) ensureDefault(context);
        setTopLevel(f, "scale", String.format(Locale.US, "%.2f", scale));
    }

    private static void writeFile(File f, String preset, float opacity, float scale, String skin, String stick) {
        float[][] places = presetPlaces(preset);
        boolean darkwatch = PRESET_DEFAULT.equals(preset);
        StringBuilder sb = new StringBuilder();
        sb.append("preset = \"").append(preset).append("\"\n");
        sb.append(String.format(Locale.US, "opacity = %.2f\n", opacity));
        sb.append(String.format(Locale.US, "scale = %.2f\n", scale));
        sb.append("skin = \"").append(skin).append("\"\n");
        sb.append("stick = \"").append(stick).append("\"\n");
        sb.append("\n[controls]\n");
        for (int i = 0; i < IDS.length; i++) {
            float[] p = darkwatch ? DARKWATCH_OVERRIDES.getOrDefault(IDS[i], places[i]) : places[i];
            boolean hidden = darkwatch && Boolean.TRUE.equals(DARKWATCH_HIDDEN.get(IDS[i]));
            sb.append("\n[controls.").append(IDS[i]).append("]\n");
            sb.append(String.format(Locale.US, "x = %.3f\n", p[0]));
            sb.append(String.format(Locale.US, "y = %.3f\n", p[1]));
            sb.append(String.format(Locale.US, "r = %.3f\n", p[2]));
            sb.append("hidden = ").append(hidden).append("\n");
        }
        try {
            f.getParentFile().mkdirs();
            Files.write(f.toPath(), sb.toString().getBytes(StandardCharsets.UTF_8));
        } catch (IOException e) {
            // the game falls back to its built-in preset when there is no file
        }
    }

    // a top-level "key = value" line, before any [table] header; null when absent
    private static String topLevel(File f, String key) {
        try {
            for (String line : Files.readAllLines(f.toPath(), StandardCharsets.UTF_8)) {
                String t = line.trim();
                if (t.startsWith("[")) break;
                if (t.startsWith(key + " =") || t.startsWith(key + "=")) {
                    int eq = t.indexOf('=');
                    return t.substring(eq + 1).trim();
                }
            }
        } catch (IOException e) {
            // no file yet: the caller's default applies
        }
        return null;
    }

    // replace the key's line, or insert it above the first [table] header
    // (never appended at the end: the native side's file ends with a [keys]
    // table, and a key after it would belong to that table, not the top level)
    private static void setTopLevel(File f, String key, String value) {
        try {
            List<String> lines = Files.readAllLines(f.toPath(), StandardCharsets.UTF_8);
            int firstSection = lines.size();
            for (int i = 0; i < lines.size(); i++) {
                String t = lines.get(i).trim();
                if (t.startsWith("[")) {
                    firstSection = i;
                    break;
                }
                if (t.startsWith(key + " =") || t.startsWith(key + "=")) {
                    lines.set(i, key + " = " + value);
                    Files.write(f.toPath(), lines, StandardCharsets.UTF_8);
                    return;
                }
            }
            lines.add(firstSection, key + " = " + value);
            Files.write(f.toPath(), lines, StandardCharsets.UTF_8);
        } catch (IOException e) {
            // the file will be written again on the next launch
        }
    }
}
