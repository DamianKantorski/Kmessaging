package io.github.damiankantorski.kmessaging;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import java.io.File;

/** In a process of its own: waits for the app's to end, its databases closed, and opens the app again. */
public final class RestartActivity extends Activity {
    private final Handler clock = new Handler(Looper.getMainLooper());
    private int pid, tries;

    /** The app opened as `a` was, in a new process once this one's core has ended. */
    static void anew(Activity a) {
        final Intent i = a.getIntent();
        a.startActivity(new Intent(a, RestartActivity.class).putExtra("pid", android.os.Process.myPid()).putExtra("chat", i.getStringExtra("chat"))
                .putExtra("extraenvvars", i.getStringExtra("extraenvvars")).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION));
        Native.end();
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        pid = getIntent().getIntExtra("pid", 0);
        look();
    }

    private void look() {
        final boolean there = pid > 0 && new File("/proc/" + pid).exists();
        if (there && ++tries < 100) {
            clock.postDelayed(this::look, 100);
            return;
        }
        if (there) android.os.Process.killProcess(pid);
        final Intent i = new Intent(this, KmActivity.class).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_CLEAR_TASK);
        final String chat = getIntent().getStringExtra("chat");
        if (chat != null) i.putExtra("chat", chat);
        final String test = getIntent().getStringExtra("extraenvvars");
        if (test != null) i.putExtra("extraenvvars", test);
        startActivity(i);
        finish();
    }

    @Override
    protected void onDestroy() {
        super.onDestroy();
        clock.removeCallbacksAndMessages(null);
    }
}
