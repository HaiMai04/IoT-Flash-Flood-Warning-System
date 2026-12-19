package com.example.floodwarning.model;

/** Giá trị lịch sử và thời gian máy chủ ghi nhận. */
public final class TrendSample {
    public final long timestamp;
    public final float value;

    public TrendSample(long timestamp, float value) {
        this.timestamp = timestamp;
        this.value = value;
    }
}
