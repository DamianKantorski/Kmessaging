package io.github.damiankantorski.kmessaging;

import android.app.Activity;
import android.graphics.Bitmap;
import android.graphics.Insets;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.view.WindowInsets;
import android.webkit.CookieManager;
import android.webkit.WebSettings;
import android.webkit.WebStorage;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.FrameLayout;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.List;
import java.util.regex.Pattern;

/**
 * A network's own login page (Messenger, Instagram), as kmessaging-weblogin is on a computer: asked and answered in the lines
 * of src/weblogin/request.h. What is typed goes to the network; only the session's cookies come back. Nothing of it is kept.
 */
public final class LoginActivity extends Activity {
    private static LoginActivity shown;

    private static final class Cookie {
        String name, domain;
        boolean required;
    }

    private final Handler clock = new Handler(Looper.getMainLooper());
    private final List<Cookie> wanted = new ArrayList<>();
    private final List<String> atStart = new ArrayList<>(), whenReady = new ArrayList<>();
    private WebView web;
    private Pattern pattern;
    private boolean told;

    static void close() {
        final LoginActivity a = shown;
        if (a != null) a.runOnUiThread(() -> {
            a.told = true;
            a.finish();
        });
    }

    @Override
    protected void onCreate(Bundle state) {
        super.onCreate(state);
        shown = this;
        final CookieManager cookies = CookieManager.getInstance();
        final String request = getIntent().getStringExtra("request");
        cookies.removeAllCookies(x -> open(request == null ? "" : request));
    }

    private void open(String request) {
        final CookieManager cookies = CookieManager.getInstance();
        String url = "", agent = "";
        for (String line : request.split("\n")) {
            final String[] f = line.split("\t", -1);
            switch (f[0]) {
                case "url": url = f[1]; break;
                case "title": setTitle(f[1]); break;
                case "agent": agent = f[1]; break;
                case "pattern": if (!f[1].isEmpty()) pattern = Pattern.compile(f[1]); break;
                case "cookie":
                    final Cookie c = new Cookie();
                    c.name = f[1];
                    c.domain = f[2].startsWith(".") ? f[2].substring(1) : f[2];
                    c.required = f[3].equals("1");
                    wanted.add(c);
                    break;
                case "set":
                    cookies.setCookie("https://" + (f[3].startsWith(".") ? f[3].substring(1) : f[3]),
                            f[1] + "=" + f[2] + "; Domain=" + f[3] + "; Path=" + (f[4].isEmpty() ? "/" : f[4]) + "; Secure");
                    break;
                case "script": (f[1].equals("start") ? atStart : whenReady).add(unhex(f[2])); break;
                default:
            }
        }
        if (!url.startsWith("https://")) {
            finish();
            return;
        }
        web = new WebView(this);
        final WebSettings s = web.getSettings();
        s.setJavaScriptEnabled(true);
        s.setDomStorageEnabled(true);
        s.setAllowFileAccess(false);
        s.setAllowContentAccess(false);
        if (!agent.isEmpty()) s.setUserAgentString(agent);
        web.setWebViewClient(new WebViewClient() {
            @Override
            public void onPageStarted(WebView v, String u, Bitmap icon) {
                for (String js : atStart) v.evaluateJavascript(js, null);
            }

            @Override
            public void onPageFinished(WebView v, String u) {
                for (String js : whenReady) v.evaluateJavascript(js, null);
                look();
            }
        });
        // clear of the system's bars and the keyboard
        final FrameLayout frame = new FrameLayout(this);
        frame.addView(web);
        if (Build.VERSION.SDK_INT >= 30) {
            frame.setOnApplyWindowInsetsListener((v, i) -> {
                final Insets b = i.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.ime());
                v.setPadding(b.left, v.getTop() > 0 ? 0 : b.top, b.right, b.bottom);
                return WindowInsets.CONSUMED;
            });
        } else {
            frame.setFitsSystemWindows(true);
        }
        setContentView(frame);
        web.loadUrl(url);
        clock.postDelayed(this::again, 1000);
    }

    private void again() {
        look();
        if (!told) clock.postDelayed(this::again, 1000);
    }

    /** The session is there once every cookie it needs is. */
    private void look() {
        if (told || web == null || web.getUrl() == null || pattern != null && !pattern.matcher(web.getUrl()).find()) return;
        final StringBuilder answer = new StringBuilder();
        for (Cookie c : wanted) {
            final String value = value(c);
            if (value == null && c.required) return;
            if (value != null) answer.append("cookie\t").append(c.name).append('\t').append(value).append('\n');
        }
        tell(answer.append("done\n").toString());
        finish();
    }

    private static String value(Cookie c) {
        final String all = CookieManager.getInstance().getCookie("https://" + c.domain + "/");
        if (all == null) return null;
        for (String one : all.split(";\\s*")) if (one.startsWith(c.name + "=") && one.length() > c.name.length() + 1) return one.substring(c.name.length() + 1);
        return null;
    }

    private void tell(String answer) {
        if (told) return;
        told = true;
        Native.loginDone(answer);
    }

    private static String unhex(String h) {
        final byte[] b = new byte[h.length() / 2];
        for (int i = 0; i < b.length; ++i) b[i] = (byte) Integer.parseInt(h.substring(2 * i, 2 * i + 2), 16);
        return new String(b, StandardCharsets.UTF_8);
    }

    @Override
    public void onBackPressed() {
        if (web != null && web.canGoBack()) web.goBack();
        else super.onBackPressed();
    }

    @Override
    protected void onDestroy() {
        clock.removeCallbacksAndMessages(null);
        if (isFinishing()) tell("cancel\n");
        if (web != null) web.destroy();
        CookieManager.getInstance().removeAllCookies(null);
        WebStorage.getInstance().deleteAllData();
        if (shown == this) shown = null;
        super.onDestroy();
    }
}
