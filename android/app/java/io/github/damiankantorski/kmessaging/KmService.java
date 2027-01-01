package io.github.damiankantorski.kmessaging;

import android.app.Notification;
import android.app.PendingIntent;
import android.app.Service;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.ServiceConnection;
import android.content.SharedPreferences;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;

/**
 * Keeps the process, and with it the connections, while the app is not on the screen or closed. Should the system end the
 * process, it later starts this service again, alone, and that starts the app's core without a window (CoreService), which
 * tells of messages until the app is opened (Parts).
 */
public final class KmService extends Service {
    // (all on the main thread)
    private static boolean app;

    private final Handler clock = new Handler(Looper.getMainLooper());
    private final ServiceConnection core = new ServiceConnection() {
        @Override
        public void onServiceConnected(ComponentName name, IBinder binder) {}

        @Override
        public void onServiceDisconnected(ComponentName name) {}
    };
    private boolean bound;

    /** The app's window is being made in this process: the core is its own. */
    static void appOpens() {
        app = true;
    }

    private static SharedPreferences kept(Context c) {
        return c.getSharedPreferences("service", MODE_PRIVATE);
    }

    /** From the app, once it is up. */
    static void keep(Context c) {
        kept(c).edit().putBoolean("used", true).putBoolean("demo", "1".equals(System.getenv("KMESSAGING_BRIDGED_DEMO"))).apply();
        c.startForegroundService(new Intent(c, KmService.class));
    }

    /** As the app opens, and without it: after the phone was turned on, or for an answer to a notification. Not before the app was ever used. */
    static void begin(Context c) {
        if (!kept(c).getBoolean("used", false)) return;
        try {
            c.startForegroundService(new Intent(c, KmService.class));
        } catch (IllegalStateException e) {
            android.util.Log.w("kmessaging", "the service may not start now", e);
        }
    }

    /** Whether the phone may leave the service alone, once; later it is in the settings. */
    static void askOnce(Context c) {
        if (Native.isLeftAlone(c) || kept(c).getBoolean("asked", false)) return;
        kept(c).edit().putBoolean("asked", true).apply();
        Native.askToBeLeftAlone(c);
    }

    /** Before the process is ended on purpose: the system would count it as a crash, and bring the service back ever later. */
    static void rest(Context c) {
        c.stopService(new Intent(c, KmService.class));
    }

    static boolean demo(Context c) {
        return kept(c).getBoolean("demo", false);
    }

    @Override
    public void onCreate() {
        super.onCreate();
        Notes.channels(this);
        final Notification n = new Notification.Builder(this, Notes.KEPT).setSmallIcon(R.drawable.ic_message).setContentTitle(getString(R.string.connected))
                .setOngoing(true).setContentIntent(PendingIntent.getActivity(this, 0, new Intent(this, KmActivity.class), PendingIntent.FLAG_IMMUTABLE)).build();
        if (Build.VERSION.SDK_INT >= 34) startForeground(1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
        else startForeground(1, n);
        // (an app being opened comes within this)
        clock.postDelayed(this::alone, 3000);
    }

    private void alone() {
        if (app || bound || !kept(this).getBoolean("used", false)) return;
        // (the process's own, not this service's: unbound, Qt would wait on this thread for its end)
        bound = getApplicationContext().bindService(new Intent(this, CoreService.class), core, BIND_AUTO_CREATE);
        android.util.Log.i("kmessaging", "the core without a window: " + bound);
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int id) {
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        clock.removeCallbacksAndMessages(null);
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
