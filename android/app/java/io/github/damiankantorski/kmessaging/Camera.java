package io.github.damiankantorski.kmessaging;

import android.app.Activity;
import android.content.ActivityNotFoundException;
import android.content.ClipData;
import android.content.Context;
import android.content.Intent;
import android.net.Uri;
import android.os.Build;
import android.provider.MediaStore;
import java.io.File;
import java.text.SimpleDateFormat;
import java.util.ArrayList;
import java.util.Date;
import java.util.LinkedHashSet;
import java.util.Locale;

/** Pictures and films to send: taken with the phone's own camera app, or picked from its gallery. Neither needs a permission. */
final class Camera {
    private static final int PICK = 0x4b01, SHOOT = 0x4b02, MOST = 30;
    private static File shot;

    private Camera() {}

    static boolean pick(Context c) {
        final Intent i;
        if (Build.VERSION.SDK_INT >= 33) {
            i = new Intent(MediaStore.ACTION_PICK_IMAGES).putExtra(MediaStore.EXTRA_PICK_IMAGES_MAX, Math.min(MOST, MediaStore.getPickImagesMaxLimit()));
        } else {
            i = new Intent(Intent.ACTION_PICK, MediaStore.Images.Media.EXTERNAL_CONTENT_URI).setType("image/* video/*")
                    .putExtra(Intent.EXTRA_MIME_TYPES, new String[] {"image/*", "video/*"}).putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true);
        }
        if (start(c, i, PICK)) return true;
        return start(c, new Intent(Intent.ACTION_GET_CONTENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*")
                .putExtra(Intent.EXTRA_MIME_TYPES, new String[] {"image/*", "video/*"}).putExtra(Intent.EXTRA_ALLOW_MULTIPLE, true), PICK);
    }

    static boolean shoot(Context c, boolean film) {
        final File dir = new File(c.getCacheDir(), "camera");
        if (!dir.isDirectory() && !dir.mkdirs()) return false;
        final String when = new SimpleDateFormat("yyyyMMdd_HHmmss", Locale.ROOT).format(new Date());
        shot = new File(dir, (film ? "VID_" : "IMG_") + when + (film ? ".mp4" : ".jpg"));
        final Uri to = Files.uriToWrite(shot);
        final Intent i = new Intent(film ? MediaStore.ACTION_VIDEO_CAPTURE : MediaStore.ACTION_IMAGE_CAPTURE).putExtra(MediaStore.EXTRA_OUTPUT, to)
                .addFlags(Intent.FLAG_GRANT_WRITE_URI_PERMISSION | Intent.FLAG_GRANT_READ_URI_PERMISSION);
        i.setClipData(ClipData.newRawUri("", to));
        return start(c, i, SHOOT);
    }

    private static boolean start(Context c, Intent i, int request) {
        if (!(c instanceof Activity)) return false;
        try {
            ((Activity) c).startActivityForResult(i, request);
            return true;
        } catch (ActivityNotFoundException | SecurityException e) {
            android.util.Log.w("kmessaging", "nobody to ask", e);
            return false;
        }
    }

    static void done(Context c, int request, int result, Intent data) {
        if (request == SHOOT) {
            final File f = shot;
            shot = null;
            if (f == null) return;
            if (result == Activity.RESULT_OK && f.length() > 0) Native.filesPicked(f.getPath(), true);
            else f.delete();
        } else if (request == PICK && result == Activity.RESULT_OK && data != null) {
            final LinkedHashSet<Uri> chosen = new LinkedHashSet<>();
            final ClipData many = data.getClipData();
            for (int i = 0; many != null && i < many.getItemCount(); ++i) if (many.getItemAt(i).getUri() != null) chosen.add(many.getItemAt(i).getUri());
            if (data.getData() != null) chosen.add(data.getData());
            final Context app = c.getApplicationContext();
            // (films take a while to copy; the right to read them stays with the process)
            new Thread(() -> {
                final ArrayList<String> paths = new ArrayList<>();
                final String dir = new File(app.getCacheDir(), "picked").getPath();
                for (Uri u : chosen) {
                    final String p = Native.copyDocument(c, u.toString(), dir);
                    if (!p.isEmpty()) paths.add(p);
                }
                Native.filesPicked(String.join("\n", paths), false);
            }).start();
        }
    }
}
