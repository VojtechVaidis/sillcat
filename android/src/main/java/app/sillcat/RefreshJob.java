package app.sillcat;

import android.annotation.SuppressLint;
import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.content.ComponentName;
import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.os.Handler;
import android.os.Looper;
import android.util.Base64;
import android.webkit.JavascriptInterface;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebView;
import android.webkit.WebViewClient;

/** Lets the /widget page draw the current screen, shows it in the widgets and looks for a new app version. */
public class RefreshJob extends JobService {
    private static final long RETRY_MS = 15 * 60_000;
    private static final long TIMEOUT_MS = 30_000;
    private static final long SOON_MS = 30_000;

    private final Handler main = new Handler(Looper.getMainLooper());
    private WebView web;
    private JobParameters running;

    static void schedule(Context context, long delayMs) {
        JobInfo.Builder job = new JobInfo.Builder(1, new ComponentName(context, RefreshJob.class));
        if (delayMs > 0) job.setMinimumLatency(delayMs);
        else job.setExpedited(true);
        context.getSystemService(JobScheduler.class).schedule(job.build());
    }

    @Override
    @SuppressLint({"SetJavaScriptEnabled", "AddJavascriptInterface"})
    public boolean onStartJob(JobParameters params) {
        running = params;
        if (WidgetProvider.ids(this).length == 0) {
            finish(0);
            return true;
        }
        web = new WebView(this);
        web.getSettings().setJavaScriptEnabled(true);
        web.addJavascriptInterface(new Bridge(), "Widget");
        web.setWebViewClient(new WebViewClient() {
            @Override
            public void onReceivedError(WebView view, WebResourceRequest request, WebResourceError error) {
                failed();
            }

            @Override
            public void onReceivedHttpError(WebView view, WebResourceRequest request, WebResourceResponse response) {
                if (request.isForMainFrame()) failed();
            }
        });
        load();
        return true;
    }

    private void load() {
        main.postDelayed(this::failed, TIMEOUT_MS);
        web.loadUrl(BuildConfig.SERVER + "/widget");
    }

    private class Bridge {
        @JavascriptInterface
        public void done(String png, String clockColor, String note, double nextMs) {
            byte[] data = Base64.decode(png, Base64.DEFAULT);
            Bitmap picture = BitmapFactory.decodeByteArray(data, 0, data.length);
            main.post(() -> {
                if (web == null) return;
                WidgetProvider.show(RefreshJob.this, picture, clockColor, note);
                if (nextMs <= SOON_MS) {  // the system would delay such a short wait
                    main.removeCallbacksAndMessages(null);
                    main.postDelayed(RefreshJob.this::load, (long) nextMs);
                } else {
                    finish((long) nextMs);
                }
            });
        }

        @JavascriptInterface
        public void failed() {
            main.post(RefreshJob.this::failed);
        }
    }

    private void failed() {
        if (web == null) return;
        WidgetProvider.showNoConnection(this);
        finish(RETRY_MS);
    }

    /** Zero means no widget needs the next refresh. */
    private void finish(long nextMs) {
        closeWeb();
        JobParameters params = running;
        new Thread(() -> {
            Updater.check(this);
            main.post(() -> {
                if (running != params) return;  // stopped or replaced meanwhile
                running = null;
                jobFinished(params, false);
                if (nextMs > 0) schedule(this, nextMs);
            });
        }).start();
    }

    private void closeWeb() {
        main.removeCallbacksAndMessages(null);
        if (web != null) web.destroy();
        web = null;
    }

    @Override
    public boolean onStopJob(JobParameters params) {
        running = null;
        closeWeb();
        return true;
    }
}
