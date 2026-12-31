package io.github.damiankantorski.kmessaging.trial;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Intent;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.Debug;
import android.os.IBinder;
import android.os.PowerManager;
import android.os.SystemClock;
import java.io.File;
import java.io.IOException;
import java.util.concurrent.Executors;
import java.util.concurrent.ScheduledExecutorService;
import java.util.concurrent.TimeUnit;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/** Holds the bridge, and so the connections, while the app is not on the screen. */
public final class BridgeService extends Service {
    private static final String KEPT = "kept", NEWS = "news";
    private static final int BEAT_S = 60;

    private final ScheduledExecutorService clock = Executors.newSingleThreadScheduledExecutor();
    private long lastBeat, longestGap;
    private int came;
    // the made-up network (push-server.py): lines with the time they were sent
    private volatile boolean ended;
    private Thread pushing;
    private int pushed;
    private long slowest;

    @Override
    public void onCreate() {
        super.onCreate();
        Log.open(getFilesDir());
        final NotificationManager m = getSystemService(NotificationManager.class);
        m.createNotificationChannel(new NotificationChannel(KEPT, "Connection", NotificationManager.IMPORTANCE_MIN));
        m.createNotificationChannel(new NotificationChannel(NEWS, "Messages", NotificationManager.IMPORTANCE_HIGH));
        final Notification n = note(KEPT, "Kmessaging", "Connected to the networks").setOngoing(true).build();
        if (Build.VERSION.SDK_INT >= 34) startForeground(1, n, ServiceInfo.FOREGROUND_SERVICE_TYPE_SPECIAL_USE);
        else startForeground(1, n);

        final long t = SystemClock.elapsedRealtime();
        final File data = new File(getFilesDir(), "bridge");
        long handle = -1;
        try {
            handle = Bridge.open(new JSONObject().put("data_dir", data.getPath()).put("version", "trial").put("demo", true)
                    .put("crash_file", new File(getFilesDir(), "bridge.crash").getPath()), this::update);
        } catch (JSONException e) {
            Log.line(e.toString());
        }
        Log.line("service started, bridge " + handle + " in " + (SystemClock.elapsedRealtime() - t) + " ms, Android "
                + Build.VERSION.RELEASE + " " + Build.SUPPORTED_ABIS[0]);
        lastBeat = SystemClock.elapsedRealtime();
        clock.scheduleWithFixedDelay(this::beat, BEAT_S, BEAT_S, TimeUnit.SECONDS);
    }

    /** Once a minute: whether we were let run in between, and what it costs. */
    private void beat() {
        final long now = SystemClock.elapsedRealtime(), gap = (now - lastBeat) / 1000;
        lastBeat = now;
        longestGap = Math.max(longestGap, gap);
        final Debug.MemoryInfo mem = new Debug.MemoryInfo();
        Debug.getMemoryInfo(mem);
        final PowerManager p = getSystemService(PowerManager.class);
        Log.line("beat after " + gap + " s (longest " + longestGap + "), " + mem.getTotalPss() / 1024 + " MB, cpu "
                + android.os.Process.getElapsedCpuTime() / 1000 + " s, messages " + came + ", pushed " + pushed + " (slowest " + slowest + " ms)" + (p.isDeviceIdleMode() ? ", idle" : "")
                + (p.isInteractive() ? "" : ", screen off"));
    }

    private void update(JSONObject u) throws JSONException {
        final String kind = u.getString("update");
        if (kind.equals("ready")) {
            Log.line("bridge ready");
            Bridge.ask("hello", new JSONObject(), this::hello);
        } else if (kind.equals("event")) {
            final JSONObject e = u.getJSONObject("event");
            // (its history comes as events too, and those are old)
            if (e.optBoolean("from_me") || e.optLong("ts") < System.currentTimeMillis() - 60_000) return;
            ++came;
            Log.line("message " + came + " after " + (System.currentTimeMillis() - e.optLong("ts")) + " ms");
            getSystemService(NotificationManager.class).notify(2, note(NEWS, "New message", came + " so far").build());
        }
    }

    private void hello(JSONObject answer) throws JSONException {
        final JSONArray nets = answer.getJSONObject("result").getJSONArray("networks");
        final StringBuilder s = new StringBuilder("networks:");
        for (int i = 0; i < nets.length(); ++i) {
            final JSONObject n = nets.getJSONObject(i);
            final int logins = n.getJSONArray("logins").length();
            s.append(' ').append(n.getString("name")).append('(').append(n.has("failed") ? "FAILED " + n.getString("failed") : "" + logins)
                    .append(')');
            if (n.getString("name").equals("demo") && logins == 0) loginDemo();
        }
        Log.line(s.toString());
    }

    /** The made-up network: any name, no PIN. */
    private void loginDemo() throws JSONException {
        Bridge.ask("login_start", new JSONObject().put("network", "demo").put("flow", "name"), a -> {
            final Object process = a.getJSONObject("result").get("process");
            Bridge.ask("login_submit", new JSONObject().put("process", process)
                    .put("input", new JSONObject().put("name", "Alex").put("style", "Classic")), b ->
                Bridge.ask("login_submit", new JSONObject().put("process", process).put("input", new JSONObject().put("pin", "")),
                    c -> Log.line("demo login: " + (c.has("error") ? c.getJSONObject("error") : "ok"))));
        });
    }

    /** A connection left open, as the networks' are: what comes is counted, and how late. */
    private void listen(String to) {
        final String[] at = to.split(":");
        while (!ended) {
            try (java.net.Socket s = new java.net.Socket(at[0], Integer.parseInt(at[1]))) {
                s.setKeepAlive(true);
                Log.line("push connected");
                final java.io.BufferedReader in = new java.io.BufferedReader(new java.io.InputStreamReader(s.getInputStream()));
                for (String line; !ended && (line = in.readLine()) != null; ) {
                    final long late = System.currentTimeMillis() - Long.parseLong(line);
                    ++pushed;
                    slowest = Math.max(slowest, late);
                    if (late > 2000) Log.line("push " + pushed + " came " + late + " ms late");
                }
                Log.line("push closed");
            } catch (IOException | RuntimeException e) {
                Log.line("push: " + e);
            }
            SystemClock.sleep(5000);
        }
    }

    /** As far as a network goes without an account: its QR code asked for, and dropped. */
    private void probe(String network) {
        final long t = SystemClock.elapsedRealtime();
        try {
            Bridge.ask("login_start", new JSONObject().put("network", network).put("flow", "qr"), a -> {
                final JSONObject r = a.optJSONObject("result");
                Log.line("probe " + network + " after " + (SystemClock.elapsedRealtime() - t) + " ms: "
                        + (r == null ? a.toString() : "step " + r.optJSONObject("step").optString("type")));
                if (r != null) Bridge.ask("login_cancel", new JSONObject().put("process", r.get("process")), b -> {});
            });
        } catch (JSONException e) {
            Log.line(e.toString());
        }
    }

    private Notification.Builder note(String channel, String title, String text) {
        return new Notification.Builder(this, channel).setSmallIcon(android.R.drawable.stat_notify_chat).setContentTitle(title)
                .setContentText(text).setAutoCancel(true)
                .setContentIntent(PendingIntent.getActivity(this, 0, new Intent(this, MainActivity.class), PendingIntent.FLAG_IMMUTABLE));
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int id) {
        if (intent == null) Log.line("started again by the system");
        final android.content.SharedPreferences kept = getSharedPreferences("trial", MODE_PRIVATE);
        final String push = intent == null ? null : intent.getStringExtra("push");
        if (push != null) kept.edit().putString("push", push).apply();
        final String to = kept.getString("push", "");
        if (!to.isEmpty() && (pushing == null || !pushing.isAlive())) (pushing = new Thread(() -> listen(to), "push")).start();
        if (intent != null && intent.hasExtra("probe")) probe(intent.getStringExtra("probe"));
        return START_STICKY;
    }

    @Override
    public void onTimeout(int id, int type) {
        Log.line("TIMEOUT from the system, type " + type);
    }

    @Override
    public void onDestroy() {
        ended = true;
        clock.shutdownNow();
        final long t = SystemClock.elapsedRealtime();
        final int r = Bridge.close();
        Log.line("service ended, bridge " + r + " in " + (SystemClock.elapsedRealtime() - t) + " ms");
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
