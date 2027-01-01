package io.github.damiankantorski.kmessaging;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.Person;
import android.app.RemoteInput;
import android.content.Context;
import android.content.Intent;
import android.content.pm.ShortcutInfo;
import android.content.pm.ShortcutManager;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.graphics.drawable.Icon;
import android.os.Build;
import java.util.ArrayDeque;
import java.util.concurrent.ConcurrentHashMap;

/** Notifications of messages: one per chat, tapped to open it, or answered. */
final class Notes {
    static final String KEPT = "kept", NEWS = "news", QUIET = "news-own-sound";

    private static final ConcurrentHashMap<String, ArrayDeque<Notification.MessagingStyle.Message>> said = new ConcurrentHashMap<>();

    private Notes() {}

    static void channels(Context c) {
        final NotificationManager m = c.getSystemService(NotificationManager.class);
        final NotificationChannel kept = new NotificationChannel(KEPT, c.getString(R.string.channel_kept), NotificationManager.IMPORTANCE_MIN);
        kept.setShowBadge(false);
        m.createNotificationChannel(kept);
        m.createNotificationChannel(new NotificationChannel(NEWS, c.getString(R.string.channel_news), NotificationManager.IMPORTANCE_HIGH));
        // (the sound is the app's own, as chosen in its settings)
        final NotificationChannel quiet = new NotificationChannel(QUIET, c.getString(R.string.channel_quiet), NotificationManager.IMPORTANCE_HIGH);
        quiet.setSound(null, null);
        m.createNotificationChannel(quiet);
    }

    static void show(Context c, String chat, String title, String body, String avatar, boolean sound) {
        channels(c);
        final int id = chat.hashCode();
        final PendingIntent open = PendingIntent.getActivity(c, id, new Intent(c, KmActivity.class).putExtra("chat", chat)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP), PendingIntent.FLAG_IMMUTABLE | PendingIntent.FLAG_UPDATE_CURRENT);
        if (title == null || title.isEmpty()) title = "Kmessaging";
        Bitmap face = small(avatar);
        if (face == null) face = letter(title);
        final Person.Builder who = new Person.Builder().setName(title).setKey(chat);
        who.setIcon(Icon.createWithBitmap(face));
        final Person from = who.build();
        // what came in this chat since it was last looked at
        final ArrayDeque<Notification.MessagingStyle.Message> lines = said.computeIfAbsent(chat, k -> new ArrayDeque<>());
        lines.add(new Notification.MessagingStyle.Message(body, System.currentTimeMillis(), from));
        while (lines.size() > 6) lines.remove();
        final Notification.MessagingStyle talk = new Notification.MessagingStyle(new Person.Builder().setName(c.getString(R.string.me)).build());
        for (Notification.MessagingStyle.Message m : lines) talk.addMessage(m);
        final Notification.Builder b = new Notification.Builder(c, sound ? NEWS : QUIET).setSmallIcon(R.drawable.ic_message).setContentTitle(title)
                .setContentText(body).setStyle(talk).setCategory(Notification.CATEGORY_MESSAGE)
                .setAutoCancel(true).setContentIntent(open).setVisibility(Notification.VISIBILITY_PRIVATE);
        b.setLargeIcon(face);
        if (Build.VERSION.SDK_INT >= 30) {
            // a conversation to the system: in its own part of the list, with its own settings
            final ShortcutInfo.Builder s = new ShortcutInfo.Builder(c, chat).setLongLived(true).setShortLabel(title).setPerson(from)
                    .setIntent(new Intent(c, KmActivity.class).setAction(Intent.ACTION_VIEW).putExtra("chat", chat));
            s.setIcon(Icon.createWithBitmap(face));
            try {
                c.getSystemService(ShortcutManager.class).pushDynamicShortcut(s.build());
                b.setShortcutId(chat);
            } catch (RuntimeException e) {
                android.util.Log.w("kmessaging", "no shortcut", e);
            }
        }
        final PendingIntent answer = PendingIntent.getBroadcast(c, id, new Intent(c, ReplyReceiver.class).putExtra("chat", chat),
                PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0));
        b.addAction(new Notification.Action.Builder((Icon) null, c.getString(R.string.reply), answer)
                .addRemoteInput(new RemoteInput.Builder("text").setLabel(c.getString(R.string.reply)).build()).build());
        c.getSystemService(NotificationManager.class).notify(chat, 2, b.build());
    }

    /** The new version is in: the system ended the old one and opens nothing by itself. */
    static void updated(Context c) {
        channels(c);
        String version = "";
        try {
            version = c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
        } catch (android.content.pm.PackageManager.NameNotFoundException e) {
            android.util.Log.w("kmessaging", e);
        }
        c.getSystemService(NotificationManager.class).notify("updated", 4, new Notification.Builder(c, NEWS).setSmallIcon(R.drawable.ic_message)
                .setContentTitle(c.getString(R.string.updated, version)).setContentText(c.getString(R.string.updated_open)).setAutoCancel(true)
                .setContentIntent(PendingIntent.getActivity(c, 4, new Intent(c, KmActivity.class), PendingIntent.FLAG_IMMUTABLE)).build());
    }

    /** A code to type in another app on this phone: seen there too, and a new one in place of the old. */
    static void code(Context c, String title, String body) {
        final NotificationManager m = c.getSystemService(NotificationManager.class);
        if (title.isEmpty()) {
            m.cancel("login-code", 3);
            return;
        }
        channels(c);
        m.notify("login-code", 3, new Notification.Builder(c, NEWS).setSmallIcon(R.drawable.ic_message).setContentTitle(title).setContentText(body)
                .setStyle(new Notification.BigTextStyle().bigText(body)).setVisibility(Notification.VISIBILITY_PRIVATE)
                .setContentIntent(PendingIntent.getActivity(c, 3, new Intent(c, KmActivity.class), PendingIntent.FLAG_IMMUTABLE)).build());
    }

    static void close(Context c, String chat) {
        said.remove(chat);
        c.getSystemService(NotificationManager.class).cancel(chat, 2);
    }

    /** Whoever has no picture: the first letter on a colour of their own, as in the app (Avatar.qml). */
    private static Bitmap letter(String name) {
        int h = 0;
        for (int i = 0; i < name.length(); ++i) h = h * 31 + name.charAt(i);
        final Bitmap b = Bitmap.createBitmap(128, 128, Bitmap.Config.ARGB_8888);
        final Canvas on = new Canvas(b);
        final Paint p = new Paint(Paint.ANTI_ALIAS_FLAG);
        p.setColor(Color.HSVToColor(new float[] {Math.abs((long) h) % 360, 0.55f, 0.75f}));
        on.drawCircle(64, 64, 64, p);
        p.setColor(Color.WHITE);
        p.setTextSize(64);
        p.setTextAlign(Paint.Align.CENTER);
        on.drawText(new String(Character.toChars(name.codePointAt(0))).toUpperCase(java.util.Locale.getDefault()), 64, 64 - (p.ascent() + p.descent()) / 2, p);
        return b;
    }

    private static Bitmap small(String path) {
        if (path == null || path.isEmpty()) return null;
        final BitmapFactory.Options o = new BitmapFactory.Options();
        o.inJustDecodeBounds = true;
        BitmapFactory.decodeFile(path, o);
        o.inSampleSize = Math.max(1, Math.max(o.outWidth, o.outHeight) / 192);
        o.inJustDecodeBounds = false;
        return BitmapFactory.decodeFile(path, o);
    }
}
