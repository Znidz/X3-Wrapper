package com.znidz.x3wrapper;

import android.app.Activity;
import android.content.ClipData;
import android.content.Intent;
import android.content.pm.ActivityInfo;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.view.View;
import android.view.WindowManager;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.zip.ZipEntry;
import java.util.zip.ZipInputStream;
import org.libsdl.app.SDLActivity;

/** The only Java of the app: the file picker, the leaderboard's network, which way up the screen is, full screen, and the motor. Everything else is in C (src). */
public class X3Activity extends SDLActivity {
    private static X3Activity me;
    private static final int PICK = 7301;

    @Override protected String[] getLibraries() { return new String[] { "SDL2", "main" }; }

    @Override protected void onCreate(Bundle b) {
        me = this;
        super.onCreate(b);
        WindowManager.LayoutParams p = getWindow().getAttributes();
        p.preferredRefreshRate = 60f;                                   // the game makes 60 pictures a second
        if (android.os.Build.VERSION.SDK_INT >= 28) p.layoutInDisplayCutoutMode = WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(p);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
    }

    @Override public void onWindowFocusChanged(boolean f) {
        super.onWindowFocusChanged(f);
        if (f) getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY | View.SYSTEM_UI_FLAG_LAYOUT_STABLE | View.SYSTEM_UI_FLAG_LAYOUT_HIDE_NAVIGATION
            | View.SYSTEM_UI_FLAG_LAYOUT_FULLSCREEN | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_FULLSCREEN);
    }

    /* SDL would turn the screen as its window likes; we decide. */
    @Override public void setOrientationBis(int w, int h, boolean resizable, String hint) { }

    /** Called from C. 0 = upright, 1 = on its side, either way round. */
    public static void orient(final int land) {
        if (me != null) me.runOnUiThread(() -> me.setRequestedOrientation(land != 0 ? ActivityInfo.SCREEN_ORIENTATION_SENSOR_LANDSCAPE : ActivityInfo.SCREEN_ORIENTATION_PORTRAIT));
    }

    /** Called from C: how far the screen is turned from the phone's own upright: 0, 1, 2 or 3 quarter turns. */
    public static int rotation() { return me == null ? 0 : me.getWindowManager().getDefaultDisplay().getRotation(); }

    /** Called from C: the height of the camera's cut-out, in pixels. */
    public static int cutout() {
        try {
            if (me != null && android.os.Build.VERSION.SDK_INT >= 28) { android.view.DisplayCutout c = me.getWindow().getDecorView().getRootWindowInsets().getDisplayCutout(); if (c != null) return Math.max(c.getSafeInsetTop(), c.getSafeInsetLeft()); }
        } catch (Exception e) { }
        return 0;
    }

    /** Called from C: millimetres of screen, times a hundred, from top to bottom as it is held upright. */
    public static int heightMm() { android.util.DisplayMetrics d = new android.util.DisplayMetrics(); if (me == null) return 0; me.getWindowManager().getDefaultDisplay().getRealMetrics(d); return (int) (Math.max(d.heightPixels / d.ydpi, d.widthPixels / d.xdpi) * 2540); }

    /* ---- the motor. The order is that of the list in src/main.c. For each: how long (ms) and how hard (0..255), in turns. */
    private static final int[][][] FEEL = {
        { { 9 }, { 90 } },                                              // a lane crossed
        { { 12 }, { 120 } },                                            // something shot
        { { 14 }, { 130 } },                                            // a button on the screen
        { { 22 }, { 170 } },                                            // the end of an open web
        { { 32 }, { 210 } },                                            // landing from a jump
        { { 15, 20, 25 }, { 60, 110, 40 } },                            // a jump
        { { 18, 30, 18 }, { 150, 0, 150 } },                            // something on the rim beside you
        { { 40, 50, 60 }, { 150, 90, 40 } },                            // bullet time
        { { 14, 50, 14, 50, 34 }, { 110, 0, 150, 0, 220 } },            // a power-up
        { { 30, 70, 30, 70, 110 }, { 150, 0, 180, 0, 230 } },           // an extra life
        { { 100, 100, 100, 100, 100, 90 }, { 25, 50, 85, 125, 170, 230 } },      // off down the web to the next level
        { { 60, 50, 60, 60, 70, 80 }, { 255, 200, 150, 105, 65, 30 } },          // the Superzapper
        { { 90, 50, 160, 120, 140 }, { 255, 0, 255, 130, 50 } },                 // a life lost
    };
    private static android.os.Handler motor; private static android.os.Vibrator vib; private static boolean levels, prims;
    private static final android.media.AudioAttributes GAME = new android.media.AudioAttributes.Builder().setUsage(android.media.AudioAttributes.USAGE_GAME).setContentType(android.media.AudioAttributes.CONTENT_TYPE_SONIFICATION).build();

    /** Called from C: what (the low eight bits) and how strong (the next eight). On a thread of its own, so the game never waits for it. */
    public static void haptic(final int code) {
        if (me == null) return;
        if (motor == null) {
            vib = (android.os.Vibrator) me.getSystemService(VIBRATOR_SERVICE); if (vib == null || !vib.hasVibrator()) vib = null;
            levels = vib != null && android.os.Build.VERSION.SDK_INT >= 26 && vib.hasAmplitudeControl();
            prims = vib != null && android.os.Build.VERSION.SDK_INT >= 30 && vib.areAllPrimitivesSupported(android.os.VibrationEffect.Composition.PRIMITIVE_TICK, android.os.VibrationEffect.Composition.PRIMITIVE_CLICK);
            android.util.Log.i("X3", "vibration: motor " + (vib != null) + ", levels " + levels + ", crisp clicks " + prims);
            android.os.HandlerThread t = new android.os.HandlerThread("motor", android.os.Process.THREAD_PRIORITY_URGENT_DISPLAY); t.start(); motor = new android.os.Handler(t.getLooper());
        }
        if (vib != null) motor.post(() -> { try { feel(code & 255, (code >> 8 & 255) / 255f); } catch (Exception e) { } });
    }

    private static void feel(int k, float s) {
        if (k >= FEEL.length) return;
        if (prims && k < 5) {                                           // the short ones: phones with a good motor have them ready made, and crisp
            boolean tick = k < 2; float[] by = { .55f, .8f, .5f, .75f, 1f };
            vib.vibrate(android.os.VibrationEffect.startComposition().addPrimitive(tick ? android.os.VibrationEffect.Composition.PRIMITIVE_TICK : android.os.VibrationEffect.Composition.PRIMITIVE_CLICK, Math.min(1f, by[k] * s)).compose(), GAME);
            return;
        }
        int[] ms = FEEL[k][0], hard = FEEL[k][1]; int n = ms.length;
        if (levels) {
            long[] t = new long[n]; int[] a = new int[n];
            for (int i = 0; i < n; i++) { t[i] = ms[i]; a[i] = hard[i] == 0 ? 0 : Math.max(1, Math.min(255, Math.round(hard[i] * s))); }
            vib.vibrate(android.os.VibrationEffect.createWaveform(t, a, -1), GAME);
        } else {                                                        // a simple motor is only on or off: weaker is shorter. Off, on, off, on...
            long[] t = new long[2 * n]; for (int i = 0; i < n; i++) { long on = hard[i] == 0 ? 0 : Math.max(8, Math.round(ms[i] * Math.min(1f, (.35f + .65f * s) * (.4f + .6f * hard[i] / 255f)))); t[2 * i + 1] = on; t[2 * i] = i == 0 ? 0 : ms[i - 1] - t[2 * i - 1]; if (t[2 * i] < 0) t[2 * i] = 0; }
            if (android.os.Build.VERSION.SDK_INT >= 26) vib.vibrate(android.os.VibrationEffect.createWaveform(t, -1), GAME); else vib.vibrate(t, -1, GAME);
        }
    }

    /* ---- the leaderboard (src/board.h) */
    private static native void nativeNet(int status, byte[] text);
    private static native void nativeNick(String s);

    /** Called from C: ask the leaderboard's server (or GitHub, for the newest version) something: body posted as a form, or a plain get if it is empty. The answer goes to nativeNet; status 0: none came. */
    public static void net(final String url, final String body) {
        new Thread(() -> {
            int status = 0; byte[] text = new byte[0]; java.net.HttpURLConnection c = null;
            try {
                c = (java.net.HttpURLConnection) new java.net.URL(url).openConnection(); c.setConnectTimeout(8000); c.setReadTimeout(8000); c.setUseCaches(false);
                if (!body.isEmpty()) { byte[] b = body.getBytes("UTF-8"); c.setRequestMethod("POST"); c.setDoOutput(true); c.setRequestProperty("Content-Type", "application/x-www-form-urlencoded"); c.setFixedLengthStreamingMode(b.length); c.getOutputStream().write(b); }
                int got = c.getResponseCode(); InputStream in = got >= 400 ? c.getErrorStream() : c.getInputStream(); java.io.ByteArrayOutputStream o = new java.io.ByteArrayOutputStream(); byte[] part = new byte[1024];
                for (int n; in != null && o.size() < 6000 && (n = in.read(part)) > 0;) o.write(part, 0, n);
                text = o.toByteArray(); status = got;
            } catch (Exception e) { status = 0; } finally { if (c != null) c.disconnect(); }
            android.util.Log.i("X3", (url.contains("api.github.com") ? "newest version: " : "leaderboard: ") + status); nativeNet(status, text);
        }).start();
    }

    /** Called from C: the nickname, typed in a box of Android's own. */
    public static void askNick(final String now, final String none) {
        if (me == null) return;
        me.runOnUiThread(() -> {
            try {
                final android.widget.EditText e = new android.widget.EditText(me); e.setSingleLine(true);
                e.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_FLAG_CAP_CHARACTERS | android.text.InputType.TYPE_TEXT_FLAG_NO_SUGGESTIONS);
                e.setImeOptions(android.view.inputmethod.EditorInfo.IME_FLAG_NO_EXTRACT_UI); e.setFilters(new android.text.InputFilter[] { new android.text.InputFilter.LengthFilter(16), new android.text.InputFilter.AllCaps() });
                e.setText(now); e.setSelection(e.getText().length());
                int m = (int) (20 * me.getResources().getDisplayMetrics().density); android.widget.FrameLayout box = new android.widget.FrameLayout(me); box.setPadding(m, 0, m, 0); box.addView(e);
                new android.app.AlertDialog.Builder(me, android.R.style.Theme_DeviceDefault_Dialog_Alert).setTitle("Your nickname")
                    .setMessage("Up to 16 characters. Everyone can see it on the leaderboard.")
                    .setView(box).setPositiveButton("OK", (d, w) -> nativeNick(e.getText().toString())).setNegativeButton("Cancel", null).show();
            } catch (Exception x) { }
        });
    }

    /** Called from C: choose the disc image. The files are copied to files/import, then files/import/DONE appears (or ERROR). */
    public static void pick() {
        if (me == null) return;
        me.runOnUiThread(() -> {
            Intent i = new Intent(Intent.ACTION_OPEN_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE); i.setType("*/*"); i.putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
            try { me.startActivityForResult(i, PICK); } catch (Exception e) { mark("ERROR", "No file picker on this phone"); }
        });
    }

    private static void copy(InputStream in, FileOutputStream o, byte[] b) throws java.io.IOException { int n; while ((n = in.read(b)) > 0) o.write(b, 0, n); }

    private static void mark(String name, String text) {
        File d = new File(me.getFilesDir(), "import"); d.mkdirs();
        try (FileOutputStream o = new FileOutputStream(new File(d, name))) { o.write(text.getBytes("UTF-8")); } catch (Exception e) { }
    }

    private String nameOf(Uri u) {
        try (Cursor c = getContentResolver().query(u, new String[] { OpenableColumns.DISPLAY_NAME }, null, null, null)) { if (c != null && c.moveToFirst() && c.getString(0) != null) return c.getString(0).replaceAll("[/\\\\]", "_"); } catch (Exception e) { }
        String s = u.getLastPathSegment(); return s == null ? "disc.bin" : s.replaceAll(".*[/:]", "");
    }

    @Override protected void onActivityResult(int code, int result, Intent data) {
        super.onActivityResult(code, result, data);
        if (code != PICK) return;
        if (result != Activity.RESULT_OK || data == null) { mark("ERROR", ""); return; }
        final List<Uri> all = new ArrayList<>();
        ClipData cd = data.getClipData();
        if (cd != null) for (int i = 0; i < cd.getItemCount(); i++) all.add(cd.getItemAt(i).getUri()); else if (data.getData() != null) all.add(data.getData());
        new Thread(() -> {
            File d = new File(getFilesDir(), "import"); d.mkdirs();
            File[] old = d.listFiles(); if (old != null) for (File f : old) f.delete();
            try {
                byte[] b = new byte[1 << 20];
                for (Uri u : all) {
                    String name = nameOf(u);
                    if (name.toLowerCase().endsWith(".zip")) {
                        try (ZipInputStream z = new ZipInputStream(getContentResolver().openInputStream(u))) {
                            for (ZipEntry e; (e = z.getNextEntry()) != null;) {
                                String n = e.getName().replaceAll(".*[/\\\\]", "");
                                if (e.isDirectory() || !n.toLowerCase().matches(".*\\.(bin|cue|img|iso|chd|pbp|7z)")) continue;
                                try (FileOutputStream o = new FileOutputStream(new File(d, n))) { copy(z, o, b); }
                            }
                        }
                    } else try (InputStream in = getContentResolver().openInputStream(u); FileOutputStream o = new FileOutputStream(new File(d, name))) { copy(in, o, b); }
                }
                mark("DONE", "");
            } catch (Exception e) { mark("ERROR", "Could not copy the file: is there enough room?"); }
        }).start();
    }
}
