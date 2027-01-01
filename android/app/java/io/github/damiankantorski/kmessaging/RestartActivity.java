package io.github.damiankantorski.kmessaging;

import android.app.Activity;
import android.content.Intent;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.system.ErrnoException;
import android.system.Os;
import android.view.Gravity;
import android.view.Window;
import android.widget.FrameLayout;
import android.widget.ImageView;

/** In a process of its own: waits for the app's to end, its databases closed, and opens the app again. */
public final class RestartActivity extends Activity {
    private final Handler clock = new Handler(Looper.getMainLooper());
    private int pid, tries;

    /** The app opened as `a` was, in a new process once this one's core has ended. */
    static void anew(Activity a) {
        final Intent i = a.getIntent();
        a.startActivity(new Intent(a, RestartActivity.class).putExtra("pid", android.os.Process.myPid()).putExtra("chat", i.getStringExtra("chat"))
                .putExtra("extraenvvars", i.getStringExtra("extraenvvars")).addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_NO_ANIMATION));
        KmService.rest(a);
        Native.end();
    }

    /** What is seen meanwhile: the app's icon, as when it starts. */
    static void face(Activity a) {
        final ImageView icon = new ImageView(a);
        icon.setImageDrawable(a.getApplicationInfo().loadIcon(a.getPackageManager()));
        final int side = Math.round(108 * a.getResources().getDisplayMetrics().density);
        final FrameLayout all = new FrameLayout(a);
        all.addView(icon, new FrameLayout.LayoutParams(side, side, Gravity.CENTER));
        a.requestWindowFeature(Window.FEATURE_NO_TITLE);
        a.setContentView(all);
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        face(this);
        pid = getIntent().getIntExtra("pid", 0);
        look();
    }

    /** (not by /proc: in a package that is not debuggable the system hides one process of an app from another) */
    private static boolean lives(int pid) {
        try {
            Os.kill(pid, 0);
            return true;
        } catch (ErrnoException e) {
            return false;
        }
    }

    private void look() {
        final boolean there = pid > 0 && lives(pid);
        if (there && ++tries < 40) {
            clock.postDelayed(this::look, 100);
            return;
        }
        if (there && tries < 60) {
            android.os.Process.killProcess(pid);
            clock.postDelayed(this::look, 100);
            return;
        }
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
