package io.github.damiankantorski.kmessaging;

import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInfo;
import android.content.pm.PackageInstaller;
import android.content.pm.PackageManager;
import android.os.Build;
import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

/**
 * A new version of the app, downloaded and checked by it (src/updater.cpp), given to the system. The system takes it only from the
 * key this one was signed with, and asks the user, at least the first time. Once it is in, this process is ended.
 */
public final class UpdateReceiver extends BroadcastReceiver {
    static final int ASKED = 1, REFUSED = 2, FAILED = 3;

    static void install(Context c, String path) {
        final Context app = c.getApplicationContext();
        new Thread(() -> {
            final PackageInstaller installer = app.getPackageManager().getPackageInstaller();
            int id = -1;
            try {
                final PackageInfo p = app.getPackageManager().getPackageArchiveInfo(path, 0);
                if (p == null || !app.getPackageName().equals(p.packageName)) throw new IOException("not a package of this app");
                for (PackageInstaller.SessionInfo old : installer.getMySessions()) installer.abandonSession(old.getSessionId());
                final PackageInstaller.SessionParams want = new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
                want.setAppPackageName(app.getPackageName());
                want.setInstallReason(PackageManager.INSTALL_REASON_USER);
                final File f = new File(path);
                want.setSize(f.length());
                // (the button in the app was the question, where the system leaves it at that)
                if (Build.VERSION.SDK_INT >= 31) want.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED);
                id = installer.createSession(want);
                try (PackageInstaller.Session s = installer.openSession(id)) {
                    try (InputStream in = new FileInputStream(f); OutputStream out = s.openWrite("app", 0, f.length())) {
                        final byte[] b = new byte[1 << 18];
                        for (int n; (n = in.read(b)) > 0; ) out.write(b, 0, n);
                        s.fsync(out);
                    }
                    said(app, true);
                    s.commit(PendingIntent.getBroadcast(app, id, new Intent(app, UpdateReceiver.class).setPackage(app.getPackageName()),
                            PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0)).getIntentSender());
                }
            } catch (IOException | RuntimeException e) {
                android.util.Log.w("kmessaging", "the update was not given to the system", e);
                said(app, false);
                try {
                    if (id >= 0) installer.abandonSession(id);
                } catch (RuntimeException gone) {
                    android.util.Log.w("kmessaging", "no such session", gone);
                }
                tell(FAILED, String.valueOf(e.getMessage()));
            }
        }, "update").start();
    }

    /** Asked for by the user just now: the new version then says it is there (the system doesn't open it). */
    private static void said(Context c, boolean on) {
        c.getSharedPreferences("service", Context.MODE_PRIVATE).edit().putBoolean("updating", on).commit();
    }

    static boolean wasAsked(Context c) {
        final boolean asked = c.getSharedPreferences("service", Context.MODE_PRIVATE).getBoolean("updating", false);
        if (asked) said(c, false);
        return asked;
    }

    private static void tell(int what, String why) {
        try {
            Native.updateSaid(what, why);
        } catch (UnsatisfiedLinkError e) {
            android.util.Log.i("kmessaging", "nobody to tell: " + why);
        }
    }

    @Override
    public void onReceive(Context c, Intent i) {
        final int status = i.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
        final String why = i.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE);
        if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
            final Intent question = i.getParcelableExtra(Intent.EXTRA_INTENT);
            if (question != null) c.startActivity(question.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            tell(ASKED, "");
        } else if (status == PackageInstaller.STATUS_SUCCESS) {
            android.util.Log.i("kmessaging", "updated");
        } else {
            android.util.Log.w("kmessaging", "the update did not go in: " + status + " " + why);
            said(c, false);
            tell(status == PackageInstaller.STATUS_FAILURE_ABORTED ? REFUSED : FAILED, why == null ? "" : why);
        }
    }
}
