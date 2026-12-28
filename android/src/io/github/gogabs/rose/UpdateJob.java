package io.github.gogabs.rose;

import android.app.Notification;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.app.job.JobInfo;
import android.app.job.JobParameters;
import android.app.job.JobScheduler;
import android.app.job.JobService;
import android.content.ComponentName;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.os.Build;

/** Procura atualização uma vez por dia e avisa por notificação (uma vez por versão). */
public class UpdateJob extends JobService {
    private static final int JOB_ID = 4201;
    private static final String CHANNEL = "updates";

    static void schedule(Context c) {
        JobScheduler js = (JobScheduler) c.getSystemService(Context.JOB_SCHEDULER_SERVICE);
        if (js == null) return;
        for (JobInfo j : js.getAllPendingJobs()) if (j.getId() == JOB_ID) return;
        js.schedule(new JobInfo.Builder(JOB_ID, new ComponentName(c, UpdateJob.class))
                .setRequiredNetworkType(JobInfo.NETWORK_TYPE_ANY)
                .setPeriodic(24L * 60 * 60 * 1000)
                .setPersisted(true)
                .build());
    }

    @Override
    public boolean onStartJob(final JobParameters params) {
        new Thread(new Runnable() {
            @Override
            public void run() {
                try {
                    Updater.Release r = Updater.fetchNewer(UpdateJob.this);
                    if (r != null) notifyOnce(r);
                } catch (Exception ignored) {
                    // sem rede ou GitHub fora: tenta no próximo dia
                }
                jobFinished(params, false);
            }
        }).start();
        return true;
    }

    @Override
    public boolean onStopJob(JobParameters params) { return false; }

    private void notifyOnce(Updater.Release r) {
        SharedPreferences p = getSharedPreferences("rose_update", MODE_PRIVATE);
        if (r.version.equals(p.getString("notified", ""))) return;
        NotificationManager nm = (NotificationManager) getSystemService(NOTIFICATION_SERVICE);
        if (nm == null) return;
        Notification.Builder b;
        if (Build.VERSION.SDK_INT >= 26) {
            nm.createNotificationChannel(new NotificationChannel(CHANNEL, getString(R.string.updates),
                    NotificationManager.IMPORTANCE_DEFAULT));
            b = new Notification.Builder(this, CHANNEL);
        } else {
            //noinspection deprecation
            b = new Notification.Builder(this);
        }
        Intent open = new Intent(this, SettingsActivity.class)
                .putExtra(SettingsActivity.EXTRA_INSTALL_UPDATE, true)
                .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        int flags = PendingIntent.FLAG_UPDATE_CURRENT | (Build.VERSION.SDK_INT >= 23 ? PendingIntent.FLAG_IMMUTABLE : 0);
        b.setSmallIcon(R.drawable.ic_launcher)
                .setContentTitle(getString(R.string.update_available, r.version))
                .setContentText(getString(R.string.update_tap))
                .setAutoCancel(true)
                .setContentIntent(PendingIntent.getActivity(this, 0, open, flags));
        nm.notify(1, b.build());
        p.edit().putString("notified", r.version).apply();
    }
}
