package com.example.floodwarning.notification;

import android.Manifest;
import android.app.NotificationChannel;
import android.app.NotificationManager;
import android.app.PendingIntent;
import android.content.Context;
import android.content.Intent;
import android.content.SharedPreferences;
import android.content.pm.PackageManager;
import android.media.RingtoneManager;
import android.os.Build;

import androidx.core.app.NotificationCompat;
import androidx.core.app.NotificationManagerCompat;
import androidx.core.content.ContextCompat;

import com.example.floodwarning.MainActivity;
import com.example.floodwarning.R;

public class NotificationHelper {

    public static final String CHANNEL_ID = "flood_danger_channel";
    private static final String PREF_NAME = "flood_notify_prefs";
    private static final String KEY_LAST_ALERT_AT = "last_alert_at";
    private static final String KEY_LAST_NORMAL_AT = "last_normal_at";
    private static final int NOTIFICATION_ID = 1001;

    public static void createNotificationChannel(Context context) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            NotificationChannel channel = new NotificationChannel(
                    CHANNEL_ID, context.getString(R.string.notification_channel_name),
                    NotificationManager.IMPORTANCE_HIGH);
            channel.setDescription(context.getString(R.string.notification_channel_desc));
            channel.enableVibration(true);
            channel.setVibrationPattern(new long[]{0, 500, 200, 500});
            channel.enableLights(true);

            NotificationManager manager = context.getSystemService(NotificationManager.class);
            if (manager != null) {
                manager.createNotificationChannel(channel);
            }
        }
    }

    /**
     * Re-arms the local alert only after Firebase reports a valid safe or warning state.
     */
    public static synchronized void checkAndNotifyDangerTransition(
            Context context, String level, Double risk, long updatedAt) {
        if (updatedAt <= 0) return;

        SharedPreferences prefs = context.getSharedPreferences(PREF_NAME, Context.MODE_PRIVATE);
        long lastNormal = prefs.getLong(KEY_LAST_NORMAL_AT, 0);
        if ("AN_TOAN".equals(level) || "CANH_BAO".equals(level)) {
            if (updatedAt > lastNormal) {
                prefs.edit().putLong(KEY_LAST_NORMAL_AT, updatedAt).apply();
            }
        } else if ("NGUY_HIEM".equals(level) && updatedAt >= lastNormal) {
            long lastAlert = prefs.getLong(KEY_LAST_ALERT_AT, 0);
            if (lastAlert != 0 && lastNormal <= lastAlert) return;
            showDangerAndRemember(context, prefs, risk, updatedAt);
        }
    }

    /**
     * A push carries the server timestamp of the actual transition. If RTDB already
     * showed that episode, its snapshot timestamp is at least as recent as the push.
     */
    public static synchronized void notifyPushDangerTransition(
            Context context, Double risk, long transitionAt) {
        SharedPreferences prefs = context.getSharedPreferences(PREF_NAME, Context.MODE_PRIVATE);
        long lastAlert = prefs.getLong(KEY_LAST_ALERT_AT, 0);
        long lastNormal = prefs.getLong(KEY_LAST_NORMAL_AT, 0);
        if (transitionAt > Math.max(lastAlert, lastNormal)) {
            showDangerAndRemember(context, prefs, risk, transitionAt);
        }
    }

    private static void showDangerAndRemember(Context context, SharedPreferences prefs,
                                             Double risk, long updatedAt) {
        String message = risk != null
                ? context.getString(R.string.notification_danger_with_risk, risk)
                : context.getString(R.string.notification_danger_message);
        if (showNotification(context, context.getString(R.string.notification_danger_title), message)) {
            prefs.edit().putLong(KEY_LAST_ALERT_AT, updatedAt).apply();
        }
    }

    public static boolean showNotification(Context context, String title, String message) {
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.TIRAMISU
                && ContextCompat.checkSelfPermission(context, Manifest.permission.POST_NOTIFICATIONS)
                != PackageManager.PERMISSION_GRANTED) {
            return false;
        }
        if (!NotificationManagerCompat.from(context).areNotificationsEnabled()) return false;

        createNotificationChannel(context);
        NotificationManager manager = context.getSystemService(NotificationManager.class);
        if (manager == null) return false;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.O) {
            NotificationChannel channel = manager.getNotificationChannel(CHANNEL_ID);
            if (channel == null || channel.getImportance() == NotificationManager.IMPORTANCE_NONE) {
                return false;
            }
        }

        Intent intent = new Intent(context, MainActivity.class);
        intent.addFlags(Intent.FLAG_ACTIVITY_CLEAR_TOP | Intent.FLAG_ACTIVITY_SINGLE_TOP);
        PendingIntent pendingIntent = PendingIntent.getActivity(
                context, 0, intent, PendingIntent.FLAG_UPDATE_CURRENT | PendingIntent.FLAG_IMMUTABLE);

        NotificationCompat.Builder builder = new NotificationCompat.Builder(context, CHANNEL_ID)
                .setSmallIcon(R.drawable.ic_warning)
                .setContentTitle(title)
                .setContentText(message)
                .setStyle(new NotificationCompat.BigTextStyle().bigText(message))
                .setAutoCancel(true)
                .setSound(RingtoneManager.getDefaultUri(RingtoneManager.TYPE_NOTIFICATION))
                .setVibrate(new long[]{0, 500, 200, 500})
                .setPriority(NotificationCompat.PRIORITY_MAX)
                .setContentIntent(pendingIntent);

        manager.notify(NOTIFICATION_ID, builder.build());
        return true;
    }
}
