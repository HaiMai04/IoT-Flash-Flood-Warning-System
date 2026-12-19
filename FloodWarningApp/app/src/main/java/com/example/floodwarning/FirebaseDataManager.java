package com.example.floodwarning;

import android.content.Context;
import android.util.Log;

import androidx.annotation.NonNull;

import com.example.floodwarning.model.EventHistory;
import com.example.floodwarning.model.FloodData;
import com.example.floodwarning.model.TrendSample;
import com.example.floodwarning.notification.NotificationHelper;
import com.example.floodwarning.service.MyFirebaseMessagingService;
import com.google.firebase.database.DataSnapshot;
import com.google.firebase.database.DatabaseError;
import com.google.firebase.database.DatabaseReference;
import com.google.firebase.database.FirebaseDatabase;
import com.google.firebase.database.Query;
import com.google.firebase.database.ValueEventListener;

import java.util.ArrayList;
import java.util.Comparator;
import java.util.List;

/**
 * Quản lý kết nối và lắng nghe dữ liệu thời gian thực từ Firebase Realtime Database.
 * Đóng vai trò Data Manager trung gian giữa Firebase SDK và MainActivity.
 */
public class FirebaseDataManager {

    private static final String TAG = "FirebaseDataManager";
    private static final long TREND_HISTORY_WINDOW_MS = 24 * 60 * 60 * 1000L;

    public interface OnLiveUpdateListener {
        void onLiveUpdate(FloodData data);
    }

    public interface OnHistoryUpdateListener {
        void onHistoryUpdate(List<EventHistory> events, boolean failed);
    }

    public interface OnTrendUpdateListener {
        void onTrendUpdate(List<TrendSample> samples, boolean failed);
    }

    public interface OnConnectionChangeListener {
        void onConnectionChange(boolean isConnected);
    }

    private final Context context;
    private final FirebaseDatabase database;
    private DatabaseReference liveRef;
    private Query historyQuery;
    private Query riskTrendQuery;
    private Query rainTrendQuery;
    private DatabaseReference connectedRef;
    private DatabaseReference offsetRef;

    private ValueEventListener liveListener;
    private ValueEventListener historyListener;
    private ValueEventListener riskTrendListener;
    private ValueEventListener rainTrendListener;
    private ValueEventListener connectedListener;
    private ValueEventListener offsetListener;

    private OnLiveUpdateListener liveUpdateListener;
    private OnHistoryUpdateListener historyUpdateListener;
    private OnTrendUpdateListener riskTrendUpdateListener;
    private OnTrendUpdateListener rainTrendUpdateListener;
    private OnConnectionChangeListener connectionChangeListener;

    private long serverTimeOffsetMs = 0;

    public FirebaseDataManager(Context context) {
        this.context = context.getApplicationContext();
        this.database = FirebaseDatabase.getInstance();
        initTimeOffsetListener();
        MyFirebaseMessagingService.subscribeToDangerTopic();
    }

    public void setOnLiveUpdateListener(OnLiveUpdateListener listener) {
        this.liveUpdateListener = listener;
    }

    public void setOnHistoryUpdateListener(OnHistoryUpdateListener listener) {
        this.historyUpdateListener = listener;
    }

    public void setOnRiskTrendUpdateListener(OnTrendUpdateListener listener) {
        this.riskTrendUpdateListener = listener;
    }

    public void setOnRainTrendUpdateListener(OnTrendUpdateListener listener) {
        this.rainTrendUpdateListener = listener;
    }

    public void setOnConnectionChangeListener(OnConnectionChangeListener listener) {
        this.connectionChangeListener = listener;
    }

    /**
     * Bắt đầu lắng nghe các nhánh dữ liệu Firebase.
     */
    public void startListening() {
        // 1. Lắng nghe trạng thái kết nối mạng WebSocket tới Firebase
        connectedRef = database.getReference(".info/connected");
        connectedListener = new ValueEventListener() {
            @Override
            public void onDataChange(@NonNull DataSnapshot snapshot) {
                boolean connected = Boolean.TRUE.equals(snapshot.getValue(Boolean.class));
                if (connectionChangeListener != null) {
                    connectionChangeListener.onConnectionChange(connected);
                }
            }

            @Override
            public void onCancelled(@NonNull DatabaseError error) {
                Log.w(TAG, "Lỗi kết nối .info/connected: " + error.getMessage());
            }
        };
        connectedRef.addValueEventListener(connectedListener);

        // 2. Lắng nghe dữ liệu hiện hành /live
        liveRef = database.getReference("live");
        liveListener = new ValueEventListener() {
            @Override
            public void onDataChange(@NonNull DataSnapshot snapshot) {
                FloodData data = FloodData.fromSnapshot(snapshot);

                notifyForLiveData(data);

                if (liveUpdateListener != null) {
                    liveUpdateListener.onLiveUpdate(data);
                }
            }

            @Override
            public void onCancelled(@NonNull DatabaseError error) {
                Log.e(TAG, "Lỗi đọc /live: " + error.getMessage());
            }
        };
        liveRef.addValueEventListener(liveListener);

        // 3. Lắng nghe lịch sử /history/events (25 bản ghi gần nhất)
        historyQuery = database.getReference("history/events").orderByChild("timestamp").limitToLast(25);
        historyListener = new ValueEventListener() {
            @Override
            public void onDataChange(@NonNull DataSnapshot snapshot) {
                List<EventHistory> list = new ArrayList<>();
                for (DataSnapshot child : snapshot.getChildren()) {
                    EventHistory ev = EventHistory.fromSnapshot(child);
                    if (ev != null) {
                        list.add(ev);
                    }
                }
                list.sort(Comparator.comparingLong((EventHistory event) -> event.timestamp).reversed());

                if (historyUpdateListener != null) {
                    historyUpdateListener.onHistoryUpdate(list, false);
                }
            }

            @Override
            public void onCancelled(@NonNull DatabaseError error) {
                Log.e(TAG, "Lỗi đọc /history/events: " + error.getMessage());
                if (historyUpdateListener != null) {
                    historyUpdateListener.onHistoryUpdate(new ArrayList<>(), true);
                }
            }
        };
        historyQuery.addValueEventListener(historyListener);

        // Xu hướng dùng mẫu trong 24 giờ. Nhật ký chỉ lấy 25 sự kiện gần nhất.
        double start = getEstimatedServerTimeMs() - TREND_HISTORY_WINDOW_MS;
        riskTrendQuery = database.getReference("history/events").orderByChild("timestamp").startAt(start);
        rainTrendQuery = database.getReference("history/rain").orderByChild("timestamp").startAt(start);
        riskTrendListener = listenToTrend(riskTrendQuery, "risk", riskTrendUpdateListener);
        rainTrendListener = listenToTrend(rainTrendQuery, "rainIntensityMmH", rainTrendUpdateListener);
    }

    private ValueEventListener listenToTrend(Query query, String field, OnTrendUpdateListener listener) {
        return query.addValueEventListener(new ValueEventListener() {
            @Override
            public void onDataChange(@NonNull DataSnapshot snapshot) {
                List<TrendSample> samples = new ArrayList<>();
                for (DataSnapshot child : snapshot.getChildren()) {
                    Object timestamp = child.child("timestamp").getValue();
                    Object measurement = child.child(field).getValue();
                    if (!(timestamp instanceof Number) || !(measurement instanceof Number)) continue;

                    long timeMs = ((Number) timestamp).longValue();
                    float value = ((Number) measurement).floatValue();
                    if (timeMs > 0 && Float.isFinite(value)) {
                        samples.add(new TrendSample(timeMs, value));
                    }
                }
                if (listener != null) {
                    listener.onTrendUpdate(samples, false);
                }
            }

            @Override
            public void onCancelled(@NonNull DatabaseError error) {
                Log.e(TAG, "Lỗi đọc xu hướng (" + field + "): " + error.getMessage());
                if (listener != null) {
                    listener.onTrendUpdate(new ArrayList<>(), true);
                }
            }
        });
    }

    /**
     * Hủy đăng ký listener khi Activity dừng để tiết kiệm pin và tài nguyên.
     */
    public void stopListening() {
        if (liveRef != null && liveListener != null) {
            liveRef.removeEventListener(liveListener);
        }
        if (historyQuery != null && historyListener != null) {
            historyQuery.removeEventListener(historyListener);
        }
        if (riskTrendQuery != null && riskTrendListener != null) {
            riskTrendQuery.removeEventListener(riskTrendListener);
        }
        if (rainTrendQuery != null && rainTrendListener != null) {
            rainTrendQuery.removeEventListener(rainTrendListener);
        }
        if (connectedRef != null && connectedListener != null) {
            connectedRef.removeEventListener(connectedListener);
        }
        if (offsetRef != null && offsetListener != null) {
            offsetRef.removeEventListener(offsetListener);
        }
    }

    /**
     * Lấy độ lệch thời gian máy chủ Firebase (.info/serverTimeOffset)
     */
    private void initTimeOffsetListener() {
        offsetRef = database.getReference(".info/serverTimeOffset");
        offsetListener = new ValueEventListener() {
            @Override
            public void onDataChange(@NonNull DataSnapshot snapshot) {
                Long offset = snapshot.getValue(Long.class);
                if (offset != null) {
                    serverTimeOffsetMs = offset;
                }
            }

            @Override
            public void onCancelled(@NonNull DatabaseError error) {}
        };
        offsetRef.addValueEventListener(offsetListener);
    }

    public long getEstimatedServerTimeMs() {
        return System.currentTimeMillis() + serverTimeOffsetMs;
    }

    public void notifyForLiveData(FloodData data) {
        if (data != null && data.hasSufficientData(getEstimatedServerTimeMs())) {
            NotificationHelper.checkAndNotifyDangerTransition(
                    context, data.riskLevel, data.riskScore, data.updatedAt);
        }
    }
}
