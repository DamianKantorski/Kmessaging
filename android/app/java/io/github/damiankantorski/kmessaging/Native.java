package io.github.damiankantorski.kmessaging;

import android.content.ActivityNotFoundException;
import android.content.ContentResolver;
import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.OpenableColumns;
import android.security.keystore.KeyGenParameterSpec;
import android.security.keystore.KeyProperties;
import android.util.Base64;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.util.Arrays;
import javax.crypto.Cipher;
import javax.crypto.KeyGenerator;
import javax.crypto.SecretKey;
import javax.crypto.spec.GCMParameterSpec;

/** What the app's C++ (src/androidplatform.cpp) asks of Android, and tells it. */
public final class Native {
    private static final String KEY = "kmessaging", SECRETS = "secrets", AES = "AES/GCM/NoPadding";

    private Native() {}

    // --- told to the app
    static native void loginDone(String answer);

    static native void chatFromNotification(String chat, String text);

    /** Ends the app's core, the databases closed, and with it the process. */
    static native void quit();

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

    // --- the bridge: the app's while there is one, else the service's
    static void appTakesBridge(Context c, String data) {
        KmService.appTakes(c, data);
    }

    // --- notifications
    static void notify(Context c, String chat, String title, String body, String avatar, boolean sound) {
        Notes.show(c, chat, title, body, avatar, sound);
    }

    static void closeNotification(Context c, String chat) {
        Notes.close(c, chat);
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
