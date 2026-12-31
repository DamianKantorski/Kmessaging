package io.github.damiankantorski.kmessaging;

import android.app.RemoteInput;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.os.Bundle;

/** An answer written in a notification, handed to the app's core; started for it when there is none. */
public final class ReplyReceiver extends BroadcastReceiver {
    @Override
    public void onReceive(Context c, Intent i) {
        final Bundle in = RemoteInput.getResultsFromIntent(i);
        final String chat = i.getStringExtra("chat");
        final CharSequence text = in == null ? null : in.getCharSequence("text");
        if (chat == null) return;
        if (text != null && text.length() > 0) {
            Native.tell(chat, text.toString());
            KmService.begin(c);
        }
        Notes.close(c, chat);
    }
}
