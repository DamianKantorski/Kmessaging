package io.github.damiankantorski.kmessaging;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.RemoteInput;
import android.content.Context;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.drawable.Icon;
import android.os.Build;

/** Notifications of messages: one per chat, tapped to open it, or answered. */
final class Notes {
    static final String KEPT = "kept", NEWS = "news", QUIET = "news-own-sound";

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
        final Notification.Builder b = new Notification.Builder(c, sound ? NEWS : QUIET).setSmallIcon(R.drawable.ic_message).setContentTitle(title)
                .setContentText(body).setStyle(new Notification.BigTextStyle().bigText(body)).setCategory(Notification.CATEGORY_MESSAGE)
                .setAutoCancel(true).setContentIntent(open).setVisibility(Notification.VISIBILITY_PRIVATE);
        final Bitmap face = small(avatar);
        if (face != null) b.setLargeIcon(face);
        // answered where the app is there to send it
        if (KmService.appHasBridge()) {
            final PendingIntent answer = PendingIntent.getBroadcast(c, id, new Intent(c, ReplyReceiver.class).putExtra("chat", chat),
                    PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 31 ? PendingIntent.FLAG_MUTABLE : 0));
            b.addAction(new Notification.Action.Builder((Icon) null, c.getString(R.string.reply), answer)
                    .addRemoteInput(new RemoteInput.Builder("text").setLabel(c.getString(R.string.reply)).build()).build());
        }
        c.getSystemService(NotificationManager.class).notify(chat, 2, b.build());
    }

    static void close(Context c, String chat) {
        c.getSystemService(NotificationManager.class).cancel(chat, 2);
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
