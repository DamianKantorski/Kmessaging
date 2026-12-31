package io.github.damiankantorski.kmessaging;

import android.content.Intent;
import android.os.Binder;
import android.os.IBinder;
import android.system.ErrnoException;
import android.system.Os;
import org.qtproject.qt.android.bindings.QtService;

/**
 * The app's core (src/main.cpp, --hidden) without a window: every network, and the notifications. It is Qt's only start in
 * this process: for a window the process ends and begins anew (Parts, HandoverActivity).
 */
public final class CoreService extends QtService {
    private static boolean here;

    static boolean isHere() {
        return here;
    }

    @Override
    public void onCreate() {
        here = true;
        try {
            if (KmService.demo(this)) Os.setenv("KMESSAGING_BRIDGED_DEMO", "1", true);
        } catch (ErrnoException e) {
            android.util.Log.w("kmessaging", e);
        }
        super.onCreate();
    }

    @Override
    public IBinder onBind(Intent intent) {
        // (Qt's own waits for a service object of its kind)
        return new Binder();
    }
}
