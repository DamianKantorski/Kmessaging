package io.github.damiankantorski.kmessaging;

import android.app.Notification;
import android.app.PendingIntent;
import android.app.Service;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.ServiceInfo;
import android.os.Build;
import android.os.Handler;
import android.os.IBinder;
import android.os.Looper;
import java.util.HashMap;
import java.util.Map;
import org.json.JSONArray;
import org.json.JSONException;
import org.json.JSONObject;

/**
 * Keeps the process, and with it the connections, while the app is not on the screen. The bridge is the app's as long as
 * there is one (it runs in this process). Closed from the list of recent apps, the app takes the process with it; the system
 * then starts this service again, alone, and it holds the bridge itself until the app is back.
 */
public final class KmService extends Service {
    private static final Object lock = new Object();
    private static boolean app, alone;
    private static final Map<String, String> prefixes = Map.of("whatsapp", "wa", "messenger", "fb", "instagram", "ig", "signal", "sig", "demo", "demo");

    private final Map<String, JSONObject> rooms = new HashMap<>();

    static boolean appHasBridge() {
        synchronized (lock) {
            return app;
        }
    }

    /** The app is about to open the bridge: back once this one's is closed and its databases with it. */
    static void appTakes(Context c, String data) {
        synchronized (lock) {
            app = true;
            if (alone) Bridge.close();
            alone = false;
        }
        c.getSharedPreferences("service", MODE_PRIVATE).edit().putString("data", data)
                .putBoolean("demo", "1".equals(System.getenv("KMESSAGING_BRIDGED_DEMO"))).apply();
        c.startForegroundService(new Intent(c, KmService.class));
        new Handler(Looper.getMainLooper()).post(KmActivity::ready);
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
        new Handler(Looper.getMainLooper()).postDelayed(this::holdAlone, 4000);
    }

    private void holdAlone() {
        final SharedPreferences kept = getSharedPreferences("service", MODE_PRIVATE);
        final String data = kept.getString("data", "");
        if (data.isEmpty()) return;
        synchronized (lock) {
            if (app || alone) return;
            try {
                alone = Bridge.open(new JSONObject().put("data_dir", data).put("version", "service")
                        .put("demo", kept.getBoolean("demo", false)), this::update) > 0;
            } catch (JSONException e) {
                android.util.Log.w("kmessaging", e);
            }
            android.util.Log.i("kmessaging", "the service holds the bridge: " + alone);
        }
    }

    private void update(JSONObject u) throws JSONException {
        switch (u.getString("update")) {
            case "ready":
                for (String n : prefixes.keySet())
                    Bridge.ask("chats", new JSONObject().put("network", n), a -> {
                        final JSONObject r = a.optJSONObject("result");
                        final JSONArray all = r == null ? null : r.optJSONArray("chats");
                        for (int i = 0; all != null && i < all.length(); ++i) keep(n, all.getJSONObject(i));
                    });
                break;
            case "room":
                final String network = u.getString("network");
                final JSONObject room = u.getJSONObject("room"), before = keep(network, room);
                if (before != null && room.optInt("unread") > before.optInt("unread") && room.optLong("muted_until") < System.currentTimeMillis())
                    Notes.show(this, prefixes.getOrDefault(network, network) + ":" + room.getString("id"), room.optString("name"), text(room), room.optString("avatar_path"), true);
                break;
            default:
        }
    }

    private synchronized JSONObject keep(String network, JSONObject room) throws JSONException {
        return rooms.put(network + room.getString("id"), room);
    }

    /** What came, or only that something did: kinds without words are codes here ("m.image"). */
    private String text(JSONObject room) {
        final String p = room.optString("preview"), who = room.optString("preview_from");
        if (p.isEmpty() || p.startsWith("m.") || p.startsWith("call:") || p.equals("sticker") || p.equals("🚫")) return getString(R.string.new_message);
        return who.isEmpty() ? p : who + ": " + p;
    }

    @Override
    public int onStartCommand(Intent intent, int flags, int id) {
        return START_STICKY;
    }

    @Override
    public void onDestroy() {
        synchronized (lock) {
            if (alone) Bridge.close();
            alone = false;
        }
        super.onDestroy();
    }

    @Override
    public IBinder onBind(Intent intent) {
        return null;
    }
}
