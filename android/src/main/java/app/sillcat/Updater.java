package app.sillcat;

import android.app.PendingIntent;
import android.content.BroadcastReceiver;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.util.Log;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;
import org.json.JSONException;
import org.json.JSONObject;

/** Installs a newer APK from the server. Android accepts it only with the same signature. */
public class Updater extends BroadcastReceiver {
    /** Set when the system wants the user to confirm the update; the activity shows it. */
    static volatile Intent confirmation;

    static void check(Context context) {
        // Installing closes the app, so never do it while it is in use.
        if (MainActivity.visible || confirmation != null) return;
        if (!context.getPackageManager().canRequestPackageInstalls()) return;
        try {
            HttpURLConnection info = open("/sillcat.json");
            int latest;
            try (InputStream in = info.getInputStream()) {
                latest = new JSONObject(new String(in.readAllBytes(), "UTF-8")).getInt("version");
            }
            if (latest > BuildConfig.VERSION_CODE) install(context);
        } catch (IOException | JSONException e) {
            Log.w("Sillcat", "update check failed", e);
        }
    }

    private static void install(Context context) throws IOException {
        PackageInstaller installer = context.getPackageManager().getPackageInstaller();
        PackageInstaller.SessionParams params =
                new PackageInstaller.SessionParams(PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        params.setAppPackageName(context.getPackageName());
        params.setRequireUserAction(PackageInstaller.SessionParams.USER_ACTION_NOT_REQUIRED);
        int id = installer.createSession(params);
        try (PackageInstaller.Session session = installer.openSession(id)) {
            HttpURLConnection apk = open("/sillcat.apk");
            try (InputStream in = apk.getInputStream();
                 OutputStream out = session.openWrite("sillcat.apk", 0, apk.getContentLengthLong())) {
                in.transferTo(out);
                session.fsync(out);
            }
            if (MainActivity.visible) {
                session.abandon();
                return;
            }
            session.commit(PendingIntent.getBroadcast(context, id, new Intent(context, Updater.class),
                    PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_MUTABLE).getIntentSender());
        } catch (IOException e) {
            installer.abandonSession(id);
            throw e;
        }
    }

    private static HttpURLConnection open(String path) throws IOException {
        HttpURLConnection http = (HttpURLConnection) new URL(BuildConfig.SERVER + path).openConnection();
        http.setConnectTimeout(10_000);
        http.setReadTimeout(20_000);
        http.setUseCaches(false);
        if (http.getResponseCode() != 200) throw new IOException(path + ": HTTP " + http.getResponseCode());
        return http;
    }

    @Override
    public void onReceive(Context context, Intent intent) {
        int status = intent.getIntExtra(PackageInstaller.EXTRA_STATUS, PackageInstaller.STATUS_FAILURE);
        if (status == PackageInstaller.STATUS_PENDING_USER_ACTION) {
            confirmation = intent.getParcelableExtra(Intent.EXTRA_INTENT, Intent.class);
        } else if (status != PackageInstaller.STATUS_SUCCESS) {
            Log.w("Sillcat", "update failed: " + intent.getStringExtra(PackageInstaller.EXTRA_STATUS_MESSAGE));
        }
    }
}
