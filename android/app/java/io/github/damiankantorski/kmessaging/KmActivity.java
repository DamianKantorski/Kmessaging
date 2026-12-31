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
    private static String pending;

    @Override
    public void onCreate(Bundle state) {
        final boolean again = begun;
        begun = true;
        super.onCreate(state);
        final String chat = getIntent().getStringExtra("chat");
        if (again) {
            startActivity(new Intent(this, RestartActivity.class).putExtra("pid", android.os.Process.myPid()).putExtra("chat", chat)
                    .putExtra("extraenvvars", getIntent().getStringExtra("extraenvvars")).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION));
            Native.quit();
            return;
        }
        if (Build.VERSION.SDK_INT >= 33 && checkSelfPermission(android.Manifest.permission.POST_NOTIFICATIONS) != android.content.pm.PackageManager.PERMISSION_GRANTED)
            requestPermissions(new String[] {android.Manifest.permission.POST_NOTIFICATIONS}, 7);
        pending = chat;
    }

    /** The app's core is up: what was tapped before that. */
    static void ready() {
        final String chat = pending;
        pending = null;
        if (chat != null) Native.chatFromNotification(chat, "");
    }

    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        final String chat = i.getStringExtra("chat");
        if (chat == null) return;
        if (KmService.appHasBridge()) Native.chatFromNotification(chat, "");
        else pending = chat;
    }
}
