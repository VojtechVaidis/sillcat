package app.sillcat;

import android.annotation.SuppressLint;
import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Insets;
import android.net.Uri;
import android.os.Bundle;
import android.provider.Settings;
import android.view.View;
import android.view.WindowInsets;
import android.view.WindowInsetsController;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.content.res.Configuration;
import android.view.Gravity;

/** Shows the /sillcat page, so changes on the server appear without a new app. */
public class MainActivity extends Activity {
    static volatile boolean visible;

    private WebView web;
    private View offline;
    private boolean failed;

    @Override
    @SuppressLint("SetJavaScriptEnabled")
    protected void onCreate(Bundle saved) {
        super.onCreate(saved);
        web = new WebView(this);
        web.setBackgroundColor(getColor(R.color.background));
        web.getSettings().setJavaScriptEnabled(true);
        web.setWebChromeClient(new WebChromeClient());  // confirm() dialogs
        web.setWebViewClient(new WebViewClient() {
            @Override
            public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
                return !request.getUrl().toString().startsWith(BuildConfig.SERVER + "/");
            }

            @Override
            public void onReceivedError(WebView view, WebResourceRequest request, WebResourceError error) {
                if (request.isForMainFrame()) failed = true;
            }

            @Override
            public void onPageFinished(WebView view, String url) {
                offline.setVisibility(failed ? View.VISIBLE : View.GONE);
                web.setVisibility(failed ? View.INVISIBLE : View.VISIBLE);
            }
        });

        FrameLayout root = new FrameLayout(this);
        root.addView(web);
        offline = offlineView();
        root.addView(offline);
        root.setOnApplyWindowInsetsListener((view, insets) -> {
            Insets bars = insets.getInsets(WindowInsets.Type.systemBars() | WindowInsets.Type.displayCutout()
                    | WindowInsets.Type.ime());
            view.setPadding(bars.left, bars.top, bars.right, bars.bottom);
            return WindowInsets.CONSUMED;
        });
        setContentView(root);
        boolean night = (getResources().getConfiguration().uiMode & Configuration.UI_MODE_NIGHT_MASK)
                == Configuration.UI_MODE_NIGHT_YES;
        int light = WindowInsetsController.APPEARANCE_LIGHT_STATUS_BARS
                | WindowInsetsController.APPEARANCE_LIGHT_NAVIGATION_BARS;
        getWindow().getInsetsController().setSystemBarsAppearance(night ? 0 : light, light);
        load();
        askForUpdates();
    }

    private void load() {
        failed = false;
        web.loadUrl(BuildConfig.SERVER + "/sillcat");
    }

    private View offlineView() {
        LinearLayout box = new LinearLayout(this);
        box.setOrientation(LinearLayout.VERTICAL);
        box.setGravity(Gravity.CENTER);
        TextView text = new TextView(this);
        text.setText("The server is not available.\nTurn on Tailscale and try again.");
        text.setTextSize(18);
        text.setGravity(Gravity.CENTER);
        Button retry = new Button(this);
        retry.setText("Zkusit znovu");
        retry.setOnClickListener(v -> load());
        box.addView(text);
        box.addView(retry, new LinearLayout.LayoutParams(LinearLayout.LayoutParams.WRAP_CONTENT,
                LinearLayout.LayoutParams.WRAP_CONTENT));
        box.setVisibility(View.GONE);
        return box;
    }

    /** Asks once; without the permission only the page updates itself, not the app. */
    private void askForUpdates() {
        if (getPackageManager().canRequestPackageInstalls() || getPreferences(MODE_PRIVATE).getBoolean("asked", false)) {
            return;
        }
        getPreferences(MODE_PRIVATE).edit().putBoolean("asked", true).apply();
        new AlertDialog.Builder(this)
                .setTitle("Automatic updates")
                .setMessage("Allow Sillcat to install apps, so that it can update itself from your server.")
                .setPositiveButton("Povolit", (d, w) -> startActivity(new Intent(
                        Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES, Uri.parse("package:" + getPackageName()))))
                .setNegativeButton("Not now", null)
                .show();
    }

    @Override
    protected void onStart() {
        super.onStart();
        visible = true;
        web.onResume();
        if (failed) load();
        Intent confirm = Updater.confirmation;
        Updater.confirmation = null;
        if (confirm != null) startActivity(confirm);
    }

    @Override
    protected void onStop() {
        super.onStop();
        visible = false;
        web.onPause();
        RefreshJob.schedule(this, 0);
    }

    @Override
    protected void onDestroy() {
        web.destroy();
        super.onDestroy();
    }
}
