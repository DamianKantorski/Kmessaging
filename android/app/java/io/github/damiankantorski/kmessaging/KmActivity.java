package io.github.damiankantorski.kmessaging;

import android.content.Intent;
import android.content.res.Configuration;
import android.os.Build;
import android.os.Bundle;
import org.qtproject.qt.android.bindings.QtActivity;

/**
 * Qt's activity, which also hears which notification it was opened from. Closed from the list of recent apps, or taken away by
 * the system to save memory, it leaves the app's core at work, kept by KmService; Qt can't give that core a window again, so
 * when the user comes back it is ended and the app started anew (Parts, HandoverActivity).
 */
public final class KmActivity extends QtActivity {
    private static boolean begun;

    /** Qt has had its window in this process. */
    static boolean hasBegun() {
        return begun;
    }

    @Override
    public void onCreate(Bundle state) {
        begun = true;
        KmService.appOpens();
        // (at once, not when the core is up: closed before that, the process would go with the window)
        KmService.begin(this);
        super.onCreate(state);
        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != android.content.pm.PackageManager.PERMISSION_GRANTED)
            requestPermissions(new String[] {android.Manifest.permission.POST_NOTIFICATIONS}, 7);
        else KmService.askOnce(this);
        open(getIntent());
    }

    @Override
    public void onRequestPermissionsResult(int request, String[] what, int[] answers) {
        super.onRequestPermissionsResult(request, what, answers);
        if (request == 7) KmService.askOnce(this);
    }

    @Override
    protected void onDestroy() {
        // Qt would end the process here, waiting on this thread for everything to be closed: nothing opened meanwhile would
        // answer, and the system takes it for a crash, after which the service comes back ever later. Told that the window is
        // only being made again, it leaves the core alone
        onRetainNonConfigurationInstance();
        super.onDestroy();
    }

    @Override
    protected void onActivityResult(int request, int result, Intent data) {
        super.onActivityResult(request, result, data);
        Camera.done(this, request, result, data);
    }

    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        open(i);
    }

    @Override
    public void onConfigurationChanged(Configuration c) {
        super.onConfigurationChanged(c);
        try {
            Native.textSize();
        } catch (UnsatisfiedLinkError e) {
            // (the app is only starting: it will ask by itself)
        }
    }

    private static void open(Intent i) {
        final String chat = i.getStringExtra("chat");
        if (chat != null) Native.tell(chat, "");
    }
}
