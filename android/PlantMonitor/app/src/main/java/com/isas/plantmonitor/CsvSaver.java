package com.isas.plantmonitor;

import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.MediaStore;

import java.io.File;
import java.io.FileOutputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;

/** Writes the dashboard's CSV export (WebView cannot download blob: links). */
final class CsvSaver {

    private static final String FOLDER = "PlantMonitor";

    private CsvSaver() {
    }

    /** Returns a short message for the dashboard's notice line. */
    static String save(Context ctx, String name, String text) {
        String safe = name == null ? "readings.csv" : name.replaceAll("[^A-Za-z0-9._-]", "_");
        if (!safe.endsWith(".csv")) safe += ".csv";
        byte[] bytes = text == null ? new byte[0] : text.getBytes(StandardCharsets.UTF_8);
        try {
            if (Build.VERSION.SDK_INT >= 29) {
                // Android 10+: public Downloads/PlantMonitor, no storage permission needed.
                ContentValues v = new ContentValues();
                v.put(MediaStore.MediaColumns.DISPLAY_NAME, safe);
                v.put(MediaStore.MediaColumns.MIME_TYPE, "text/csv");
                v.put(MediaStore.MediaColumns.RELATIVE_PATH, Environment.DIRECTORY_DOWNLOADS + "/" + FOLDER);
                ContentResolver r = ctx.getContentResolver();
                Uri uri = r.insert(MediaStore.Downloads.EXTERNAL_CONTENT_URI, v);
                if (uri == null) return "Export failed: could not create the file in Downloads.";
                try (OutputStream out = r.openOutputStream(uri)) {
                    if (out == null) return "Export failed: could not open the file.";
                    out.write(bytes);
                }
                return "Saved to Downloads/" + FOLDER + "/" + safe;
            }
            // Android 7-9: the app's own folder (no permission needed).
            File base = ctx.getExternalFilesDir(Environment.DIRECTORY_DOWNLOADS);
            if (base == null) return "Export failed: phone storage is not available.";
            File dir = new File(base, FOLDER);
            if (!dir.isDirectory() && !dir.mkdirs()) return "Export failed: could not create the folder.";
            File f = new File(dir, safe);
            try (FileOutputStream out = new FileOutputStream(f)) {
                out.write(bytes);
            }
            return "Saved to " + f.getAbsolutePath();
        } catch (Exception e) {
            return "Export failed: " + e.getMessage();
        }
    }
}
