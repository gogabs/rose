package io.github.gogabs.rose;

import android.app.Activity;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageInstaller;
import android.net.Uri;
import android.os.Build;

import org.json.JSONArray;
import org.json.JSONObject;

import java.io.ByteArrayOutputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;
import java.net.HttpURLConnection;
import java.net.URL;

/**
 * Atualização pelas releases do GitHub: compara a versão da última release
 * com a instalada, baixa o APK direto numa sessão do PackageInstaller e o
 * Android pede a confirmação do usuário (InstallReceiver).
 */
final class Updater {
    private static final String LATEST = "https://api.github.com/repos/gogabs/rose/releases/latest";

    static final class Release {
        String version, apkUrl;
        long size;
    }

    interface CheckListener { void onResult(Release newer, Exception err); }
    interface InstallListener { void onDone(Exception err); }

    private Updater() { }

    static String installedVersion(Context c) {
        try {
            return c.getPackageManager().getPackageInfo(c.getPackageName(), 0).versionName;
        } catch (Exception e) {
            return "0";
        }
    }

    /** "0.10.2" > "0.9.9"; partes que faltam valem 0. */
    static int compare(String a, String b) {
        String[] x = a.split("[.-]"), y = b.split("[.-]");
        for (int i = 0; i < Math.max(x.length, y.length); i++) {
            int p = i < x.length ? num(x[i]) : 0, q = i < y.length ? num(y[i]) : 0;
            if (p != q) return p < q ? -1 : 1;
        }
        return 0;
    }

    private static int num(String s) {
        try { return Integer.parseInt(s.replaceAll("\\D", "")); } catch (Exception e) { return 0; }
    }

    private static HttpURLConnection open(String url) throws IOException {
        HttpURLConnection c = (HttpURLConnection) new URL(url).openConnection();
        c.setConnectTimeout(15000);
        c.setReadTimeout(30000);
        c.setRequestProperty("User-Agent", "Rose-Android");
        c.setInstanceFollowRedirects(true);
        return c;
    }

    /** Release mais nova que a instalada, ou null. Bloqueia: chame fora da thread principal. */
    static Release fetchNewer(Context ctx) throws Exception {
        HttpURLConnection c = open(LATEST);
        c.setRequestProperty("Accept", "application/vnd.github+json");
        try {
            int code = c.getResponseCode();
            if (code == 404) return null;   // ainda não há release
            if (code != 200) throw new IOException("GitHub respondeu " + code);
            ByteArrayOutputStream b = new ByteArrayOutputStream();
            try (InputStream in = c.getInputStream()) {
                byte[] buf = new byte[8192];
                int n;
                while ((n = in.read(buf)) > 0) b.write(buf, 0, n);
            }
            JSONObject j = new JSONObject(b.toString("UTF-8"));
            String ver = j.optString("tag_name", "").replaceFirst("^[vV]", "");
            if (ver.isEmpty() || compare(ver, installedVersion(ctx)) <= 0) return null;
            JSONArray assets = j.optJSONArray("assets");
            for (int i = 0; assets != null && i < assets.length(); i++) {
                JSONObject a = assets.getJSONObject(i);
                if (a.optString("name").endsWith(".apk")) {
                    Release r = new Release();
                    r.version = ver;
                    r.apkUrl = a.getString("browser_download_url");
                    r.size = a.optLong("size", -1);
                    return r;
                }
            }
            return null;
        } finally {
            c.disconnect();
        }
    }

    static void checkAsync(final Activity a, final CheckListener l) {
        new Thread(new Runnable() {
            @Override
            public void run() {
                Release r = null;
                Exception err = null;
                try { r = fetchNewer(a); } catch (Exception e) { err = e; }
                final Release fr = r;
                final Exception fe = err;
                a.runOnUiThread(new Runnable() {
                    @Override public void run() { l.onResult(fr, fe); }
                });
            }
        }).start();
    }

    static boolean canInstall(Context c) {
        return Build.VERSION.SDK_INT < 26 || c.getPackageManager().canRequestPackageInstalls();
    }

    static void openInstallPermission(Activity a) {
        if (Build.VERSION.SDK_INT >= 26)
            a.startActivity(new Intent(android.provider.Settings.ACTION_MANAGE_UNKNOWN_APP_SOURCES,
                    Uri.parse("package:" + a.getPackageName())));
    }

    static void downloadAndInstallAsync(final Activity a, final Release r, final InstallListener l) {
        new Thread(new Runnable() {
            @Override
            public void run() {
                Exception err = null;
                try { install(a.getApplicationContext(), r); } catch (Exception e) { err = e; }
                final Exception fe = err;
                a.runOnUiThread(new Runnable() {
                    @Override public void run() { l.onDone(fe); }
                });
            }
        }).start();
    }

    private static void install(Context ctx, Release r) throws Exception {
        PackageInstaller pi = ctx.getPackageManager().getPackageInstaller();
        PackageInstaller.SessionParams p = new PackageInstaller.SessionParams(
                PackageInstaller.SessionParams.MODE_FULL_INSTALL);
        p.setAppPackageName(ctx.getPackageName());
        int id = pi.createSession(p);
        PackageInstaller.Session s = pi.openSession(id);
        try {
            HttpURLConnection c = open(r.apkUrl);
            try {
                if (c.getResponseCode() != 200) throw new IOException("download respondeu " + c.getResponseCode());
                try (InputStream in = c.getInputStream();
                     OutputStream out = s.openWrite("rose.apk", 0, r.size > 0 ? r.size : -1)) {
                    byte[] buf = new byte[65536];
                    int n;
                    while ((n = in.read(buf)) > 0) out.write(buf, 0, n);
                    s.fsync(out);
                }
            } finally {
                c.disconnect();
            }
            int flags = PendingIntent.FLAG_UPDATE_CURRENT;
            if (Build.VERSION.SDK_INT >= 31) flags |= PendingIntent.FLAG_MUTABLE;  // o sistema preenche o status
            PendingIntent done = PendingIntent.getBroadcast(ctx, id, new Intent(ctx, InstallReceiver.class), flags);
            s.commit(done.getIntentSender());
        } catch (Exception e) {
            s.abandon();
            throw e;
        } finally {
            s.close();
        }
    }
}
