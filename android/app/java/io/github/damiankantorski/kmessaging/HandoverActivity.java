package io.github.damiankantorski.kmessaging;

import android.app.Activity;
import android.os.Bundle;

/** In the place of KmActivity (Parts), never by a name of its own: ends the core without a window, its databases closed, and has the app opened. */
public final class HandoverActivity extends Activity {
    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        RestartActivity.face(this);
        RestartActivity.anew(this);
    }
}
