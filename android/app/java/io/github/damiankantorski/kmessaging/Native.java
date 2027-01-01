package io.github.damiankantorski.kmessaging;

import android.content.ActivityNotFoundException;
import android.content.ContentResolver;
import android.content.ContentValues;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.graphics.Bitmap;
import android.graphics.ColorSpace;
import android.graphics.ImageDecoder;
import android.net.Uri;
import android.os.Environment;
import android.os.Handler;
import android.os.Looper;
import android.provider.MediaStore;
import android.provider.OpenableColumns;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.ByteBuffer;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.concurrent.CancellationException;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/** What the app's C++ (src/androidplatform.cpp) asks of Android, and tells it. */
public final class Native {
    private static final String KEY = "kmessaging", SECRETS = "secrets", AES = "AES/GCM/NoPadding";

    private Native() {}

    /** The window behind Qt's and the system's bars over it in the app's colour; `light`: their icons are dark. */
    static void colorBars(Context c, int color, boolean light) {
        if (!(c instanceof android.app.Activity)) return;
        final android.view.Window w = ((android.app.Activity) c).getWindow();
        new android.os.Handler(android.os.Looper.getMainLooper()).post(() -> {
            w.getDecorView().setBackgroundColor(color);
            // (before Android 15 the bars have colours of their own)
            w.setStatusBarColor(color);
            w.setNavigationBarColor(color);
            if (android.os.Build.VERSION.SDK_INT >= 30 && w.getInsetsController() != null) {
                final int darkIcons = android.view.WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                        | android.view.WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
                w.getInsetsController().setSystemBarsAppearance(light ? darkIcons : 0, darkIcons);
                return;
            }
            int f = w.getDecorView().getSystemUiVisibility();
            final int dark = android.view.View.SYSTEM_UI_FLAG_LIGHT_STATUS_BAR | android.view.View.SYSTEM_UI_FLAG_LIGHT_NAVIGATION_BAR;
            f = light ? f | dark : f & ~dark;
            w.getDecorView().setSystemUiVisibility(f);
        });
    }

    // --- told to the app
    static native void loginDone(String answer);

    static native void chatFromNotification(String chat, String text);

    /** Ends the app's core, the databases closed, and with it the process. */
    static native void quit();

    /** From UpdateReceiver: what the system says of an update. */
    static native void updateSaid(int what, String why);

    static void installUpdate(Context c, String path) {
        UpdateReceiver.install(c, path);
    }

    /** Over a connection that is paid for by what is used, or may be (a phone's own). */
    static boolean isMetered(Context c) {
        return c.getSystemService(android.net.ConnectivityManager.class).isActiveNetworkMetered();
    }

    /** From Camera: paths, a line each; `shot`: just taken. */
    static native void filesPicked(String paths, boolean shot);

    /** the system's text size may have changed */
    static native void textSize();

    // --- from notifications, kept until the core is there to hear them (all on the main thread)
    private static final ArrayList<String[]> untold = new ArrayList<>();
    private static boolean up, ending;

    /** A notification tapped, or answered with `text`. */
    static void tell(String chat, String text) {
        if (up) chatFromNotification(chat, text);
        else untold.add(new String[] {chat, text});
    }

    private static void isUp() {
        up = true;
        if (ending) quit();
        for (String[] t : untold) chatFromNotification(t[0], t[1]);
        untold.clear();
    }

    /** quit(), or as soon as the core can hear it. */
    static void end() {
        ending = true;
        if (up) quit();
    }

    // --- small secrets, encrypted with a key that never leaves the keystore
    private static SecretKey key() throws Exception {
        final KeyStore store = KeyStore.getInstance("AndroidKeyStore");
        store.load(null);
        final KeyStore.Entry e = store.getEntry(KEY, null);
        if (e != null) return ((KeyStore.SecretKeyEntry) e).getSecretKey();
        final KeyGenerator g = KeyGenerator.getInstance(KeyProperties.KEY_ALGORITHM_AES, "AndroidKeyStore");
        g.init(new KeyGenParameterSpec.Builder(KEY, KeyProperties.PURPOSE_ENCRYPT | KeyProperties.PURPOSE_DECRYPT)
                .setBlockModes(KeyProperties.BLOCK_MODE_GCM).setEncryptionPaddings(KeyProperties.ENCRYPTION_PADDING_NONE).setKeySize(256).build());
        return g.generateKey();
    }

    /** null: it could not be read; "": there is none. */
    static String readSecret(Context c, String name) {
        final String kept = c.getSharedPreferences(SECRETS, Context.MODE_PRIVATE).getString(name, "");
        if (kept.isEmpty()) return "";
        try {
            final byte[] b = Base64.decode(kept, Base64.NO_WRAP);
            final Cipher a = Cipher.getInstance(AES);
            a.init(Cipher.DECRYPT_MODE, key(), new GCMParameterSpec(128, b, 0, 12));
            a.updateAAD(name.getBytes(StandardCharsets.UTF_8));
            return new String(a.doFinal(b, 12, b.length - 12), StandardCharsets.UTF_8);
        } catch (Exception e) {
            android.util.Log.w("kmessaging", "secret not read", e);
            return null;
        }
    }

    static boolean storeSecret(Context c, String name, String value) {
        try {
            final Cipher a = Cipher.getInstance(AES);
            a.init(Cipher.ENCRYPT_MODE, key());
            a.updateAAD(name.getBytes(StandardCharsets.UTF_8));
            final byte[] iv = a.getIV(), body = a.doFinal(value.getBytes(StandardCharsets.UTF_8));
            final byte[] all = Arrays.copyOf(iv, iv.length + body.length);
            System.arraycopy(body, 0, all, iv.length, body.length);
            return iv.length == 12 && c.getSharedPreferences(SECRETS, Context.MODE_PRIVATE).edit()
                    .putString(name, Base64.encodeToString(all, Base64.NO_WRAP)).commit() && value.equals(readSecret(c, name));
        } catch (Exception e) {
            android.util.Log.w("kmessaging", "secret not stored", e);
            return false;
        }
    }

    static void removeSecret(Context c, String name) {
        c.getSharedPreferences(SECRETS, Context.MODE_PRIVATE).edit().remove(name).commit();
    }

    // --- a network's login page
    static void openLogin(Context c, String request) {
        c.startActivity(new Intent(c, LoginActivity.class).putExtra("request", request).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
    }

    static void closeLogin() {
        LoginActivity.close();
    }

    /** The core is up: with a window, from now on the service keeps it; without one, that has already begun. */
    static void coreIsUp(Context c) {
        new Handler(Looper.getMainLooper()).post(() -> {
            if (!CoreService.isHere()) KmService.keep(c);
            isUp();
        });
    }

    // --- work in the background: the phone may put to sleep what it was not told to leave alone
    static boolean isLeftAlone(Context c) {
        return c.getSystemService(android.os.PowerManager.class).isIgnoringBatteryOptimizations(c.getPackageName());
    }

    /** The system's own question to the user. */
    static void askToBeLeftAlone(Context c) {
        try {
            c.startActivity(new Intent(android.provider.Settings.ACTION_REQUEST_IGNORE_BATTERY_OPTIMIZATIONS,
                    Uri.parse("package:" + c.getPackageName())).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
        } catch (ActivityNotFoundException e) {
            android.util.Log.w("kmessaging", "no such question here", e);
        }
    }

    static void openAppDetails(Context c) {
        c.startActivity(new Intent(android.provider.Settings.ACTION_APPLICATION_DETAILS_SETTINGS,
                Uri.parse("package:" + c.getPackageName())).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
    }

    /** The screen stays lit, while a film plays. */
    static void keepLit(Context c, boolean on) {
        if (!(c instanceof android.app.Activity)) return;
        final android.app.Activity a = (android.app.Activity) c;
        a.runOnUiThread(() -> {
            final int flag = android.view.WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON;
            if (on) a.getWindow().addFlags(flag);
            else a.getWindow().clearFlags(flag);
        });
    }

    static boolean pickMedia(Context c) {
        return Camera.pick(c);
    }

    static boolean shoot(Context c, boolean film) {
        return Camera.shoot(c, film);
    }

    // --- notifications
    static void notify(Context c, String chat, String title, String body, String avatar, boolean sound) {
        Notes.show(c, chat, title, body, avatar, sound);
    }

    static void loginCode(Context c, String title, String body) {
        Notes.code(c, title, body);
    }

    /** The app of a network on this phone (the first of these that is there); open: shown. */
    static boolean otherApp(Context c, String packages, boolean open) {
        for (String p : packages.split(" ")) {
            final Intent i = c.getPackageManager().getLaunchIntentForPackage(p);
            if (i == null) continue;
            if (open) c.startActivity(i.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            return true;
        }
        return false;
    }

    static void closeNotification(Context c, String chat) {
        Notes.close(c, chat);
    }

    // --- HEIC pictures, which Qt has no decoder for (src/androidheif.cpp)
    private static ImageDecoder.Source source(byte[] file) {
        return ImageDecoder.createSource(ByteBuffer.wrap(file));
    }

    /** Its width in the upper half, its height in the lower; 0: not one the system reads. */
    static long heifSize(byte[] file) {
        final long[] size = {0};
        try {
            // the only way to the size alone: out of the decoder once it is known
            ImageDecoder.decodeBitmap(source(file), (d, info, s) -> {
                size[0] = (long) info.getSize().getWidth() << 32 | info.getSize().getHeight();
                throw new CancellationException();
            });
        } catch (CancellationException e) {
            return size[0];
        } catch (IOException | RuntimeException e) {
            android.util.Log.w("kmessaging", "HEIC not read", e);
        }
        return 0;
    }

    /** The picture, `width` by `height` unless they are 0; null: it could not be decoded. */
    static Bitmap heif(byte[] file, int width, int height) {
        try {
            final Bitmap b = ImageDecoder.decodeBitmap(source(file), (d, info, s) -> {
                d.setAllocator(ImageDecoder.ALLOCATOR_SOFTWARE);
                d.setTargetColorSpace(ColorSpace.get(ColorSpace.Named.SRGB));
                if (width > 0 && height > 0) d.setTargetSize(width, height);
            });
            // (one of 10 bits a colour may come as such)
            return b.getConfig() == Bitmap.Config.ARGB_8888 ? b : b.copy(Bitmap.Config.ARGB_8888, false);
        } catch (IOException | RuntimeException | OutOfMemoryError e) {
            android.util.Log.w("kmessaging", "HEIC not decoded", e);
            return null;
        }
    }

    // --- files
    /** A chosen document into `dir` under its own name; its path, or "". */
    static String copyDocument(Context c, String document, String dir) {
        final Uri u = Uri.parse(document);
        final ContentResolver r = c.getContentResolver();
        String name = null;
        try (Cursor q = r.query(u, new String[] {OpenableColumns.DISPLAY_NAME}, null, null, null)) {
            if (q != null && q.moveToFirst()) name = q.getString(0);
        } catch (RuntimeException e) {
            android.util.Log.w("kmessaging", "document without a name", e);
        }
        // (the name comes from another app: only a name, never a path)
        name = name == null ? "" : new File(name).getName();
        if (name.isEmpty() || name.equals(".") || name.equals("..")) name = "file";
        final File folder = new File(dir, Long.toHexString(System.nanoTime())), to = new File(folder, name);
        if (!folder.mkdirs()) return "";
        try (InputStream in = r.openInputStream(u); OutputStream out = new FileOutputStream(to)) {
            final byte[] b = new byte[1 << 16];
            for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
            return to.getPath();
        } catch (Exception e) {
            android.util.Log.w("kmessaging", "document not copied", e);
            return "";
        }
    }

    /** A copy among the phone's pictures, films or music, in an album of the app's; anything else among the downloads. */
    static boolean toGallery(Context c, String path, String mime) {
        // (before Android 10 that takes the right to write everywhere)
        if (android.os.Build.VERSION.SDK_INT < 29) return false;
        final File file = new File(path);
        final Uri where;
        final String folder;
        if (mime.startsWith("image/")) {
            where = MediaStore.Images.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY);
            folder = Environment.DIRECTORY_PICTURES;
        } else if (mime.startsWith("video/")) {
            where = MediaStore.Video.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY);
            folder = Environment.DIRECTORY_MOVIES;
        } else if (mime.startsWith("audio/")) {
            where = MediaStore.Audio.Media.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY);
            folder = Environment.DIRECTORY_MUSIC;
        } else {
            where = MediaStore.Downloads.getContentUri(MediaStore.VOLUME_EXTERNAL_PRIMARY);
            folder = Environment.DIRECTORY_DOWNLOADS;
        }
        final ContentValues v = new ContentValues();
        v.put(MediaStore.MediaColumns.DISPLAY_NAME, file.getName());
        v.put(MediaStore.MediaColumns.MIME_TYPE, mime);
        v.put(MediaStore.MediaColumns.RELATIVE_PATH, folder + "/Kmessaging");
        v.put(MediaStore.MediaColumns.IS_PENDING, 1);
        final ContentResolver r = c.getContentResolver();
        Uri made = null;
        try {
            made = r.insert(where, v);
            if (made == null) return false;
            try (InputStream in = new java.io.FileInputStream(file); OutputStream out = r.openOutputStream(made)) {
                final byte[] b = new byte[1 << 16];
                for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
            }
            v.clear();
            v.put(MediaStore.MediaColumns.IS_PENDING, 0);
            r.update(made, v, null, null);
            return true;
        } catch (IOException | RuntimeException e) {
            android.util.Log.w("kmessaging", "not saved", e);
            if (made != null) r.delete(made, null, null);
            return false;
        }
    }

    static void openFile(Context c, String path, String mime) {
        final Uri u = Files.uriOf(new File(path));
        try {
            c.startActivity(new Intent(Intent.ACTION_VIEW).setDataAndType(u, mime)
                    .addFlags(Intent.FLAG_GRANT_READ_URI_PERMISSION | Intent.FLAG_ACTIVITY_NEW_TASK));
        } catch (ActivityNotFoundException e) {
            android.util.Log.w("kmessaging", "no app for " + mime);
        }
    }
}
