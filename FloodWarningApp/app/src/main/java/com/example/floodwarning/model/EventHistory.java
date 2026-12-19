package com.example.floodwarning.model;

import com.google.firebase.database.DataSnapshot;

/** Một bản ghi sự kiện từ /history/events trên Firebase. */
public class EventHistory {
    public String id;
    public long timestamp;
    public String eventType;
    public String message;
    public Double risk;
    public String level;

    public static EventHistory fromSnapshot(DataSnapshot snapshot) {
        if (!snapshot.hasChildren()) return null;

        EventHistory event = new EventHistory();
        event.id = snapshot.getKey();
        event.timestamp = timestamp(snapshot.child("timestamp").getValue());
        if (event.timestamp == 0) {
            event.timestamp = timestamp(snapshot.child("createdAt").getValue());
        }

        event.eventType = stringValue(snapshot.child("eventType"));
        if (event.eventType == null && "SNAPSHOT".equals(stringValue(snapshot.child("kind")))) {
            event.eventType = "PERIODIC";
        }
        event.message = stringValue(snapshot.child("message"));

        Object risk = snapshot.child("risk").getValue();
        if (risk instanceof Number && Double.isFinite(((Number) risk).doubleValue())) {
            event.risk = ((Number) risk).doubleValue();
        }

        event.level = stringValue(snapshot.child("level"));
        if (event.level == null) {
            event.level = stringValue(snapshot.child("status"));
        }
        return event;
    }

    private static long timestamp(Object value) {
        if (!(value instanceof Number)) return 0;
        Number number = (Number) value;
        return Double.isFinite(number.doubleValue()) ? Math.max(0, number.longValue()) : 0;
    }

    private static String stringValue(DataSnapshot snapshot) {
        Object value = snapshot.getValue();
        return value instanceof String && !((String) value).trim().isEmpty()
                ? ((String) value).trim() : null;
    }
}
