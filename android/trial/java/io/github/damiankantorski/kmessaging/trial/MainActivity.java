package io.github.damiankantorski.kmessaging.trial;

import android.app.Activity;
import android.content.Intent;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.File;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;

/** The log on the screen, and the service on and off. */
public final class MainActivity extends Activity {
    private final Handler handler = new Handler(Looper.getMainLooper());
    private TextView text;

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        Log.open(getFilesDir());
        final LinearLayout all = new LinearLayout(this);
        all.setOrientation(LinearLayout.VERTICAL);
        all.setFitsSystemWindows(true);
        final Button stop = new Button(this);
        stop.setText("Stop / start the service");
        stop.setOnClickListener(v -> {
            if (!stopService(new Intent(this, BridgeService.class))) startForegroundService(new Intent(this, BridgeService.class));
        });
        all.addView(stop);
        text = new TextView(this);
        text.setTextSize(12);
        text.setPadding(24, 8, 24, 8);
        final ScrollView s = new ScrollView(this);
        s.addView(text);
        all.addView(s);
        setContentView(all);
        if (Build.VERSION.SDK_INT >= 33) requestPermissions(new String[] {android.Manifest.permission.POST_NOTIFICATIONS}, 1);
        serve(getIntent());
    }

    /** For the tests: am start ... --es push <host:port> --es probe <network> */
    @Override
    protected void onNewIntent(Intent i) {
        super.onNewIntent(i);
        serve(i);
    }

    private void serve(Intent i) {
        final Intent to = new Intent(this, BridgeService.class);
        if (i.getExtras() != null) to.putExtras(i.getExtras());
        startForegroundService(to);
    }

    @Override
    protected void onResume() {
        super.onResume();
        show();
    }

    @Override
    protected void onPause() {
        handler.removeCallbacksAndMessages(null);
        super.onPause();
    }

    private void show() {
        final File f = Log.file();
        try {
            final String[] lines = new String(Files.readAllBytes(f.toPath()), StandardCharsets.UTF_8).split("\n");
            final StringBuilder b = new StringBuilder();
            for (int i = lines.length - 1; i >= Math.max(0, lines.length - 200); --i) b.append(lines[i]).append('\n');
            text.setText(b);
        } catch (IOException e) {
            text.setText(e.getMessage());
        }
        handler.postDelayed(this::show, 1000);
    }
}
