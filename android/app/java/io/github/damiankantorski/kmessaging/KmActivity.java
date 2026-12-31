package io.github.damiankantorski.kmessaging;

import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import org.qtproject.qt.android.bindings.QtActivity;

/**
 * Qt's activity, which also hears which notification it was opened from. When the system takes it away to save memory, the
 * app's core stays, kept by KmService; Qt can't give that core a window again, so when the user comes back it is ended and the
 * app started anew (RestartActivity).
 */
public final class KmActivity extends QtActivity {
    private static boolean begun;

    @Override
    public void onCreate(Bundle state) {
        final boolean again = begun;
        begun = true;
        KmService.appOpens();
        super.onCreate(state);
        if (again) {
            RestartActivity.anew(this);
            return;
        }
        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != android.content.pm.PackageManager.PERMISSION_GRANTED)
            requestPermissions(new String[] {android.Manifest.permission.POST_NOTIFICATIONS}, 7);
        open(getIntent());
    }

    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        open(i);
    }

    private static void open(Intent i) {
        final String chat = i.getStringExtra("chat");
        if (chat != null) Native.tell(chat, "");
    }
}
