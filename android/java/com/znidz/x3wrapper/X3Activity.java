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

/** The only Java of the app: the file picker, which way up the screen is, and full screen. Everything else is in C (src). */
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
