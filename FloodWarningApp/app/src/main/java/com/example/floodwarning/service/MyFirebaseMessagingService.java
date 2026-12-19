package com.example.floodwarning.service;

import android.util.Log;

import androidx.annotation.NonNull;

import com.example.floodwarning.notification.NotificationHelper;
import com.google.firebase.messaging.FirebaseMessaging;
import com.google.firebase.messaging.FirebaseMessagingService;
import com.google.firebase.messaging.RemoteMessage;

import java.util.Map;

public class MyFirebaseMessagingService extends FirebaseMessagingService {

    private static final String TAG = "FCM_Service";

    public static void subscribeToDangerTopic() {
        FirebaseMessaging.getInstance().subscribeToTopic("flood_danger")
                .addOnFailureListener(error -> Log.w(TAG, "Không đăng ký được topic cảnh báo", error));
    }

    @Override
    public void onNewToken(@NonNull String token) {
        subscribeToDangerTopic();
    }

    @Override
    public void onMessageReceived(@NonNull RemoteMessage remoteMessage) {
        Map<String, String> data = remoteMessage.getData();
        String level = data.get("level");
        if ("NGUY_HIEM".equals(level)) {
            Double risk = parseRisk(data.get("risk"));
            String timestamp = data.get("updatedAt");
            if (timestamp == null) {
                // Older combined FCM messages do not carry the RTDB transition timestamp.
                NotificationHelper.checkAndNotifyDangerTransition(this, level, risk, remoteMessage.getSentTime());
                return;
            }
            try {
                NotificationHelper.notifyPushDangerTransition(this, risk, Long.parseLong(timestamp));
            } catch (NumberFormatException ignored) {
                // An invalid timestamp cannot identify the alert episode.
            }
        } else if (level == null && remoteMessage.getNotification() != null) {
            RemoteMessage.Notification notification = remoteMessage.getNotification();
            NotificationHelper.showNotification(this, notification.getTitle(), notification.getBody());
        }
    }

    private static Double parseRisk(String value) {
        if (value == null) return null;
        try {
            double risk = Double.parseDouble(value);
            return Double.isFinite(risk) && risk >= 0 && risk <= 100 ? risk : null;
        } catch (NumberFormatException ignored) {
            return null;
        }
    }
}
