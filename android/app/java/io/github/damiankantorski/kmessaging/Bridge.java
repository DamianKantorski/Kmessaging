package io.github.damiankantorski.kmessaging;

import java.nio.charset.StandardCharsets;
import java.util.concurrent.ConcurrentHashMap;
import java.util.concurrent.atomic.AtomicInteger;
import org.json.JSONException;
import org.json.JSONObject;

/** The bridge library for the service, while there is no app in the process that holds it. */
final class Bridge {
    interface Reply {
        void done(JSONObject answer) throws JSONException;
    }

    interface Listener {
        void update(JSONObject update) throws JSONException;
    }

    private static final ConcurrentHashMap<Integer, Reply> waiting = new ConcurrentHashMap<>();
    private static final AtomicInteger next = new AtomicInteger();
    private static volatile Listener listener;
    private static volatile long handle;

    static {
        System.loadLibrary("kmbridge");
        System.loadLibrary("kmshim");
    }

    private Bridge() {}

    static long open(JSONObject config, Listener l) {
        listener = l;
        handle = start(config.toString().getBytes(StandardCharsets.UTF_8));
        return handle;
    }

    static int close() {
        final long h = handle;
        handle = 0;
        return h > 0 ? stop(h) : 0;
    }

    static void ask(String method, JSONObject params, Reply reply) {
        final int id = next.incrementAndGet();
        waiting.put(id, reply);
        try {
            send(handle, new JSONObject().put("id", id).put("method", method).put("params", params).toString()
                    .getBytes(StandardCharsets.UTF_8));
        } catch (JSONException e) {
            waiting.remove(id);
        }
    }

    /** From the bridge, on a thread of its own. */
    @SuppressWarnings("unused")
    private static void message(byte[] data) {
        try {
            final JSONObject o = new JSONObject(new String(data, StandardCharsets.UTF_8));
            if (o.has("id")) {
                final Reply r = waiting.remove(o.getInt("id"));
                if (r != null) r.done(o);
            } else if (listener != null) {
                listener.update(o);
            }
        } catch (JSONException e) {
            android.util.Log.w("kmessaging", "bad message from the bridge: " + e.getMessage());
        }
    }

    private static native long start(byte[] config);

    private static native int send(long handle, byte[] data);

    private static native int stop(long handle);
}
