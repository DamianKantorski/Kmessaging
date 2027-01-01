package io.github.damiankantorski.kmessaging;

import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;

/** The phone was turned on, or the app updated: messages come again without opening it. */
public final class BootReceiver extends BroadcastReceiver {
    @Override
    public void onReceive(Context c, Intent i) {
        final String what = i.getAction();
        if (Intent.ACTION_MY_PACKAGE_REPLACED.equals(what) && UpdateReceiver.wasAsked(c)) Notes.updated(c);
        if (Intent.ACTION_BOOT_COMPLETED.equals(what) || Intent.ACTION_MY_PACKAGE_REPLACED.equals(what)) KmService.begin(c);
    }
}
