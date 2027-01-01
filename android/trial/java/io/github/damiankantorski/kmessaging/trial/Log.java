package io.github.damiankantorski.kmessaging.trial;

import java.io.File;
import java.io.FileWriter;
import java.io.IOException;
import java.text.SimpleDateFormat;
import java.util.Date;
import java.util.Locale;

/** What happened when, in files/trial.log and logcat. No message is written, only that one came. */
final class Log {
    private static File file;

    private Log() {}

    static synchronized void open(File dir) {
        file = new File(dir, "trial.log");
    }

    static synchronized void line(String text) {
        android.util.Log.i("kmtrial", text);
        if (file == null) return;
        try (FileWriter w = new FileWriter(file, true)) {
            w.write(new SimpleDateFormat("MM-dd HH:mm:ss", Locale.ROOT).format(new Date()) + " " + text + "\n");
        } catch (IOException e) {
            android.util.Log.w("kmtrial", e);
        }
    }

    static synchronized File file() {
        return file;
    }
}
