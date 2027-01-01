package io.github.damiankantorski.kmessaging;

import android.app.Activity;
import android.app.AppComponentFactory;
import android.content.Intent;

/** Qt starts once in a process: while the core runs here without a window, or after one, opening the app gets one that hands over. */
public final class Parts extends AppComponentFactory {
    @Override
    public Activity instantiateActivity(ClassLoader loader, String name, Intent intent)
            throws ClassNotFoundException, IllegalAccessException, InstantiationException {
        if (name.equals(KmActivity.class.getName()) && (CoreService.isHere() || KmActivity.hasBegun())) return new HandoverActivity();
        return super.instantiateActivity(loader, name, intent);
    }
}
