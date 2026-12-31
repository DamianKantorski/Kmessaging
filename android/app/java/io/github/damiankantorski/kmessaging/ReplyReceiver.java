package io.github.damiankantorski.kmessaging;

import android.app.RemoteInput;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.os.Bundle;

/** An answer written in a notification, handed to the app. */
public final class ReplyReceiver extends BroadcastReceiver {
    @Override
    public void onReceive(Context c, Intent i) {
        final Bundle in = RemoteInput.getResultsFromIntent(i);
        final String chat = i.getStringExtra("chat");
        final CharSequence text = in == null ? null : in.getCharSequence("text");
        if (chat != null && text != null && text.length() > 0 && KmService.appHasBridge()) Native.chatFromNotification(chat, text.toString());
        if (chat != null) Notes.close(c, chat);
    }
}
